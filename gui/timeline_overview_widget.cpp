// SPDX-License-Identifier: MIT
#include "timeline_overview_widget.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QPainter>
#include <QPaintEvent>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace {
constexpr int kMaximumBins = 512;
constexpr int kMaximumSegments = 16'384;
constexpr int kMaximumTransitions = 16'384;
constexpr quint64 kMaximumSourceBytes = 4ULL * 1024ULL * 1024ULL * 1024ULL * 1024ULL;

struct ParsedRange {
    long double start = 0.0L;
    long double end = 0.0L;
};

bool exactKeys(const QJsonObject &object, std::initializer_list<const char *> keys) {
    QSet<QString> expected;
    for (const char *key : keys) expected.insert(QString::fromLatin1(key));
    const QStringList actual = object.keys();
    return QSet<QString>(actual.begin(), actual.end()) == expected;
}

bool canonicalHash(const QJsonValue &value, QString *result = nullptr) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("sha256:[0-9a-f]{64}")));
    const QString text = value.toString();
    if (!pattern.match(text).hasMatch()) return false;
    if (result) *result = text;
    return true;
}

bool canonicalId(const QJsonValue &value, QString *result = nullptr) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9._:-]{1,200}")));
    const QString text = value.toString();
    if (!pattern.match(text).hasMatch()) return false;
    if (result) *result = text;
    return true;
}

bool canonicalUnsigned(const QJsonValue &value, quint64 *result,
                       quint64 maximum = std::numeric_limits<quint64>::max()) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("(?:0|[1-9][0-9]*)")));
    const QString text = value.toString();
    if (!pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const quint64 number = text.toULongLong(&ok);
    if (!ok || number > maximum) return false;
    *result = number;
    return true;
}

bool canonicalSigned(const QJsonValue &value, qint64 *result,
                     quint64 maximumMagnitude = 1'000'000'000'000ULL) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("-?(?:0|[1-9][0-9]*)")));
    const QString text = value.toString();
    if (text == QStringLiteral("-0") || !pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const qint64 number = text.toLongLong(&ok);
    if (!ok) return false;
    const quint64 magnitude = number < 0
        ? static_cast<quint64>(-(number + 1)) + 1
        : static_cast<quint64>(number);
    if (magnitude > maximumMagnitude) return false;
    *result = number;
    return true;
}

bool rational(const QJsonValue &value, long double *result) {
    if (!value.isObject()) return false;
    const QJsonObject object = value.toObject();
    qint64 numerator = 0;
    quint64 denominator = 0;
    if (!exactKeys(object, {"num", "den"})
        || !canonicalSigned(object.value(QStringLiteral("num")), &numerator)
        || !canonicalUnsigned(object.value(QStringLiteral("den")), &denominator,
                              1'000'000'000'000ULL)
        || denominator == 0) {
        return false;
    }
    const quint64 magnitude = numerator < 0
        ? static_cast<quint64>(-(numerator + 1)) + 1
        : static_cast<quint64>(numerator);
    if (std::gcd(magnitude, denominator) != 1) return false;
    *result = static_cast<long double>(numerator)
        / static_cast<long double>(denominator);
    return true;
}

bool timeRange(const QJsonValue &value, const QString &domain,
               ParsedRange *result, bool allowEmpty = false) {
    if (!value.isObject()) return false;
    const QJsonObject object = value.toObject();
    long double start = 0.0L;
    long double end = 0.0L;
    if (!exactKeys(object, {"domain", "start", "end"})
        || object.value(QStringLiteral("domain")).toString() != domain
        || !rational(object.value(QStringLiteral("start")), &start)
        || !rational(object.value(QStringLiteral("end")), &end)
        || start < 0.0L || (allowEmpty ? end < start : end <= start)) {
        return false;
    }
    result->start = start;
    result->end = end;
    return true;
}

QByteArray canonicalJson(const QJsonValue &value, bool *ok) {
    if (value.isNull()) return QByteArrayLiteral("null");
    if (value.isBool()) return value.toBool() ? QByteArrayLiteral("true") : QByteArrayLiteral("false");
    if (value.isString()) {
        QJsonArray array;
        array.append(value);
        const QByteArray encoded = QJsonDocument(array).toJson(QJsonDocument::Compact);
        if (encoded.size() < 2) {
            *ok = false;
            return {};
        }
        return encoded.mid(1, encoded.size() - 2);
    }
    if (value.isArray()) {
        QByteArray result("[");
        const QJsonArray array = value.toArray();
        for (qsizetype index = 0; index < array.size(); ++index) {
            if (index != 0) result.append(',');
            result.append(canonicalJson(array.at(index), ok));
            if (!*ok) return {};
        }
        result.append(']');
        return result;
    }
    if (value.isObject()) {
        QByteArray result("{");
        const QJsonObject object = value.toObject();
        QStringList keys = object.keys();
        std::sort(keys.begin(), keys.end());
        for (qsizetype index = 0; index < keys.size(); ++index) {
            if (index != 0) result.append(',');
            result.append(canonicalJson(keys.at(index), ok));
            result.append(':');
            result.append(canonicalJson(object.value(keys.at(index)), ok));
            if (!*ok) return {};
        }
        result.append('}');
        return result;
    }
    *ok = false;
    return {};
}

bool validProviderIdentity(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject provider = value.toObject();
    QString hash;
    if (!exactKeys(provider, {"provider_id", "role_id", "version", "build_id",
                              "binary_sha256", "engine"})
        || provider.value(QStringLiteral("provider_id")).toString()
            != QStringLiteral("org.synapse.video.preview")
        || provider.value(QStringLiteral("role_id")).toString()
            != QStringLiteral("provider.preview")
        || provider.value(QStringLiteral("version")).toString().isEmpty()
        || !canonicalId(provider.value(QStringLiteral("build_id")))
        || !canonicalHash(provider.value(QStringLiteral("binary_sha256")), &hash)
        || !provider.value(QStringLiteral("engine")).isObject()) {
        return false;
    }
    const QJsonObject engine = provider.value(QStringLiteral("engine")).toObject();
    if (!exactKeys(engine, {"engine_id", "version", "binary_sha256",
                            "configuration_sha256", "runtime_closure_sha256",
                            "adapter_profile_ids"})
        || !canonicalId(engine.value(QStringLiteral("engine_id")))
        || engine.value(QStringLiteral("version")).toString().isEmpty()
        || !canonicalHash(engine.value(QStringLiteral("binary_sha256")))
        || !canonicalHash(engine.value(QStringLiteral("configuration_sha256")))
        || !canonicalHash(engine.value(QStringLiteral("runtime_closure_sha256")))
        || !engine.value(QStringLiteral("adapter_profile_ids")).isArray()) {
        return false;
    }
    const QJsonArray profiles = engine.value(QStringLiteral("adapter_profile_ids")).toArray();
    QString previewProfile;
    QString overviewProfile;
    return profiles.size() == 2
        && canonicalId(profiles.at(0), &previewProfile)
        && canonicalId(profiles.at(1), &overviewProfile)
        && previewProfile.endsWith(QStringLiteral(".preview.decode-v1"))
        && overviewProfile.endsWith(QStringLiteral(".timeline-waveform.s16-peak-512-v1"))
        && previewProfile != overviewProfile;
}

bool near(long double left, long double right) {
    return std::fabs(left - right) <= 1.0e-12L;
}
}

TimelineOverviewWidget::TimelineOverviewWidget(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("timelineOverview"));
    setAccessibleName(tr("Provider waveform and timeline overview"));
    setFocusPolicy(Qt::StrongFocus);
    setAutoFillBackground(true);
    updatePresentationState();
}

bool TimelineOverviewWidget::setOverview(const QJsonObject &document,
                                         const QJsonObject &expectedProjectPreimage,
                                         const QJsonObject &expectedSourcePreimage,
                                         QString *errorMessage) {
    auto reject = [errorMessage](const QString &message) {
        if (errorMessage) *errorMessage = message;
        return false;
    };
    QString id;
    if (!exactKeys(document, {"schema", "request_id", "overview_id", "overview"})
        || document.value(QStringLiteral("schema")).toString()
            != QStringLiteral("synapse.video.timeline-overview/v1")
        || !canonicalId(document.value(QStringLiteral("request_id")))
        || !canonicalHash(document.value(QStringLiteral("overview_id")), &id)
        || !document.value(QStringLiteral("overview")).isObject()) {
        return reject(tr("The façade timeline overview violates its exact-major contract."));
    }
    const QJsonObject overview = document.value(QStringLiteral("overview")).toObject();
    bool canonicalOk = true;
    const QByteArray bytes = canonicalJson(overview, &canonicalOk);
    const QString computedId = QStringLiteral("sha256:")
        + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    QString waveformIdValue;
    QString timelineIdValue;
    QString overviewProfile;
    if (!canonicalOk || computedId != id
        || !exactKeys(overview, {"profile", "provider", "project_preimage",
                                 "source_preimage", "audio_stream",
                                 "timeline_projection_id", "timeline",
                                 "waveform_id", "waveform", "expected_effects"})
        || !canonicalHash(overview.value(QStringLiteral("waveform_id")), &waveformIdValue)
        || !canonicalHash(overview.value(QStringLiteral("timeline_projection_id")),
                          &timelineIdValue)
        || !canonicalId(overview.value(QStringLiteral("profile")), &overviewProfile)
        || !overviewProfile.endsWith(
            QStringLiteral(".timeline-waveform.s16-peak-512-v1"))
        || !validProviderIdentity(overview.value(QStringLiteral("provider")))) {
        return reject(tr("The provider timeline overview identity is invalid."));
    }
    const QJsonArray boundProfiles = overview.value(QStringLiteral("provider")).toObject()
        .value(QStringLiteral("engine")).toObject()
        .value(QStringLiteral("adapter_profile_ids")).toArray();
    if (!boundProfiles.contains(overviewProfile))
        return reject(tr("The timeline overview profile is not provider-bound."));

    if (!overview.value(QStringLiteral("project_preimage")).isObject())
        return reject(tr("The timeline overview project preimage is malformed."));
    const QJsonObject project = overview.value(QStringLiteral("project_preimage")).toObject();
    if (!exactKeys(project, {"project_id", "revision_id", "content_id"})
        || !canonicalId(project.value(QStringLiteral("project_id")))
        || !canonicalHash(project.value(QStringLiteral("revision_id")))
        || !canonicalHash(project.value(QStringLiteral("content_id")))
        || project != expectedProjectPreimage) {
        return reject(tr("The project changed before the timeline overview was accepted."));
    }

    if (!overview.value(QStringLiteral("source_preimage")).isObject())
        return reject(tr("The timeline overview source preimage is malformed."));
    const QJsonObject source = overview.value(QStringLiteral("source_preimage")).toObject();
    quint64 sourceBytes = 0;
    if (!exactKeys(source, {"id", "content_sha256", "size_bytes"})
        || !canonicalId(source.value(QStringLiteral("id")))
        || !canonicalHash(source.value(QStringLiteral("content_sha256")))
        || !canonicalUnsigned(source.value(QStringLiteral("size_bytes")), &sourceBytes,
                              kMaximumSourceBytes)
        || source != expectedSourcePreimage) {
        return reject(tr("The source changed before the timeline overview was accepted."));
    }

    if (!overview.value(QStringLiteral("audio_stream")).isObject())
        return reject(tr("The timeline overview audio stream is malformed."));
    const QJsonObject audio = overview.value(QStringLiteral("audio_stream")).toObject();
    quint64 sampleRate = 0;
    quint64 ordinal = 0;
    long double audioDuration = 0.0L;
    QString audioStreamId;
    if (!exactKeys(audio, {"stream_id", "sample_rate", "channel_ids",
                           "adapter_stream_ordinal", "duration"})
        || !canonicalId(audio.value(QStringLiteral("stream_id")), &audioStreamId)
        || !canonicalUnsigned(audio.value(QStringLiteral("sample_rate")), &sampleRate, 192'000)
        || sampleRate == 0
        || !canonicalUnsigned(audio.value(QStringLiteral("adapter_stream_ordinal")), &ordinal, 63)
        || !rational(audio.value(QStringLiteral("duration")), &audioDuration)
        || audioDuration <= 0.0L || audioDuration > 60.0L
        || !audio.value(QStringLiteral("channel_ids")).isArray()) {
        return reject(tr("The timeline overview audio stream is outside the bounded profile."));
    }
    const QJsonArray channelIds = audio.value(QStringLiteral("channel_ids")).toArray();
    if (channelIds.isEmpty() || channelIds.size() > 8) {
        return reject(tr("The timeline overview channel inventory is outside the bounded profile."));
    }
    QSet<QString> channels;
    for (const QJsonValue &value : channelIds) {
        QString channel;
        if (!canonicalId(value, &channel) || channels.contains(channel)) {
            return reject(tr("The timeline overview channel inventory is malformed."));
        }
        channels.insert(channel);
    }

    if (!overview.value(QStringLiteral("waveform")).isObject())
        return reject(tr("The provider waveform is malformed."));
    const QJsonObject waveform = overview.value(QStringLiteral("waveform")).toObject();
    bool waveformCanonical = true;
    const QString computedWaveformId = QStringLiteral("sha256:")
        + QString::fromLatin1(QCryptographicHash::hash(
            canonicalJson(waveform, &waveformCanonical), QCryptographicHash::Sha256).toHex());
    if (!waveformCanonical || computedWaveformId != waveformIdValue)
        return reject(tr("The provider waveform identity is invalid."));
    ParsedRange coverage;
    quint64 sampleCount = 0;
    quint64 channelCount = 0;
    quint64 binCount = 0;
    long double waveformRate = 0.0L;
    if (!exactKeys(waveform, {"profile", "domain", "coverage", "sample_rate",
                              "sample_count", "channel_count", "bin_count",
                              "partition", "amplitude", "peaks"})
        || waveform.value(QStringLiteral("profile")).toString()
            != QStringLiteral("signed-16-max-absolute-all-channels-v1")
        || waveform.value(QStringLiteral("domain")).toString()
            != QStringLiteral("source-time")
        || !timeRange(waveform.value(QStringLiteral("coverage")),
                      QStringLiteral("source-time"), &coverage)
        || !rational(waveform.value(QStringLiteral("sample_rate")), &waveformRate)
        || !canonicalUnsigned(waveform.value(QStringLiteral("sample_count")), &sampleCount,
                              60ULL * 192'000ULL)
        || sampleCount == 0
        || !canonicalUnsigned(waveform.value(QStringLiteral("channel_count")), &channelCount, 8)
        || channelCount != static_cast<quint64>(channelIds.size())
        || !canonicalUnsigned(waveform.value(QStringLiteral("bin_count")), &binCount,
                              kMaximumBins)
        || binCount == 0 || binCount != std::min<quint64>(sampleCount, kMaximumBins)
        || waveform.value(QStringLiteral("partition")).toString()
            != QStringLiteral("floor-ratio-contiguous-v1")
        || !waveform.value(QStringLiteral("peaks")).isArray()
        || waveform.value(QStringLiteral("peaks")).toArray().size()
            != static_cast<qsizetype>(binCount)
        || !near(waveformRate, static_cast<long double>(sampleRate))
        || !near(coverage.start, 0.0L)
        || !near(coverage.end, static_cast<long double>(sampleCount)
                                  / static_cast<long double>(sampleRate))
        || !near(coverage.end, audioDuration)) {
        return reject(tr("The provider waveform violates its bounded deterministic profile."));
    }
    if (!waveform.value(QStringLiteral("amplitude")).isObject())
        return reject(tr("The provider waveform amplitude scale is malformed."));
    const QJsonObject amplitude = waveform.value(QStringLiteral("amplitude")).toObject();
    if (!exactKeys(amplitude, {"unit", "minimum", "maximum"})
        || amplitude.value(QStringLiteral("unit")).toString()
            != QStringLiteral("signed-16-absolute")
        || amplitude.value(QStringLiteral("minimum")).toString() != QStringLiteral("0")
        || amplitude.value(QStringLiteral("maximum")).toString() != QStringLiteral("32768")) {
        return reject(tr("The provider waveform amplitude scale is unsupported."));
    }
    QVector<int> peaks;
    peaks.reserve(static_cast<qsizetype>(binCount));
    for (const QJsonValue &value : waveform.value(QStringLiteral("peaks")).toArray()) {
        quint64 peak = 0;
        if (!canonicalUnsigned(value, &peak, 32768))
            return reject(tr("The provider waveform contains an invalid peak."));
        peaks.push_back(static_cast<int>(peak));
    }

    if (!overview.value(QStringLiteral("timeline")).isObject())
        return reject(tr("The provider timeline projection is malformed."));
    const QJsonObject timeline = overview.value(QStringLiteral("timeline")).toObject();
    bool timelineCanonical = true;
    const QString computedTimelineId = QStringLiteral("sha256:")
        + QString::fromLatin1(QCryptographicHash::hash(
            canonicalJson(timeline, &timelineCanonical), QCryptographicHash::Sha256).toHex());
    if (!timelineCanonical || computedTimelineId != timelineIdValue)
        return reject(tr("The provider timeline projection identity is invalid."));
    long double timelineDuration = 0.0L;
    if (!exactKeys(timeline, {"domain", "root_container_id", "duration",
                              "segments", "transitions"})
        || timeline.value(QStringLiteral("domain")).toString()
            != QStringLiteral("container-time")
        || !canonicalId(timeline.value(QStringLiteral("root_container_id")))
        || !rational(timeline.value(QStringLiteral("duration")), &timelineDuration)
        || timelineDuration <= 0.0L
        || !timeline.value(QStringLiteral("segments")).isArray()
        || !timeline.value(QStringLiteral("transitions")).isArray()) {
        return reject(tr("The provider timeline projection violates its exact-major contract."));
    }
    const QJsonArray segmentValues = timeline.value(QStringLiteral("segments")).toArray();
    const QJsonArray transitionValues = timeline.value(QStringLiteral("transitions")).toArray();
    if (segmentValues.isEmpty() || segmentValues.size() > kMaximumSegments
        || transitionValues.size() > kMaximumTransitions) {
        return reject(tr("The provider timeline inventory is outside the bounded profile."));
    }
    QVector<Segment> segments;
    QSet<QString> segmentIds;
    long double previousStart = -1.0L;
    for (const QJsonValue &value : segmentValues) {
        if (!value.isObject()) return reject(tr("A provider timeline segment is malformed."));
        const QJsonObject item = value.toObject();
        QString segmentId;
        ParsedRange sourceRange;
        ParsedRange outputRange;
        qint64 lane = 0;
        if (!exactKeys(item, {"segment_id", "lane", "role", "source_range",
                              "output_range", "stream_ids", "hard_locked",
                              "output_enabled"})
            || !canonicalId(item.value(QStringLiteral("segment_id")), &segmentId)
            || segmentIds.contains(segmentId)
            || !canonicalSigned(item.value(QStringLiteral("lane")), &lane, 1'000'000)
            || !canonicalId(item.value(QStringLiteral("role")))
            || !timeRange(item.value(QStringLiteral("source_range")),
                          QStringLiteral("source-time"), &sourceRange)
            || !timeRange(item.value(QStringLiteral("output_range")),
                          QStringLiteral("container-time"), &outputRange)
            || sourceRange.end > coverage.end + 1.0e-12L
            || outputRange.end > timelineDuration + 1.0e-12L
            || outputRange.start + 1.0e-12L < previousStart
            || !item.value(QStringLiteral("stream_ids")).isArray()
            || !item.value(QStringLiteral("hard_locked")).isBool()
            || !item.value(QStringLiteral("output_enabled")).isBool()) {
            return reject(tr("A provider timeline segment violates its exact-major contract."));
        }
        QSet<QString> streamIds;
        for (const QJsonValue &streamValue : item.value(QStringLiteral("stream_ids")).toArray()) {
            QString streamId;
            if (!canonicalId(streamValue, &streamId) || streamIds.contains(streamId)) {
                return reject(tr("A provider timeline segment has malformed stream bindings."));
            }
            streamIds.insert(streamId);
        }
        if (!streamIds.contains(audioStreamId)) {
            return reject(tr("A provider timeline segment omits the selected audio stream."));
        }
        segmentIds.insert(segmentId);
        previousStart = outputRange.start;
        segments.push_back({segmentId, {outputRange.start, outputRange.end},
                            item.value(QStringLiteral("output_enabled")).toBool(),
                            item.value(QStringLiteral("hard_locked")).toBool()});
    }
    QSet<QString> transitionIds;
    for (const QJsonValue &value : transitionValues) {
        if (!value.isObject()) return reject(tr("A provider timeline transition is malformed."));
        const QJsonObject item = value.toObject();
        QString transitionId;
        QString outgoing;
        QString incoming;
        long double transitionDuration = 0.0L;
        if (!exactKeys(item, {"transition_id", "outgoing_segment_id",
                              "incoming_segment_id", "duration", "alignment"})
            || !canonicalId(item.value(QStringLiteral("transition_id")), &transitionId)
            || transitionIds.contains(transitionId)
            || !canonicalId(item.value(QStringLiteral("outgoing_segment_id")), &outgoing)
            || !canonicalId(item.value(QStringLiteral("incoming_segment_id")), &incoming)
            || outgoing == incoming || !segmentIds.contains(outgoing)
            || !segmentIds.contains(incoming)
            || !rational(item.value(QStringLiteral("duration")), &transitionDuration)
            || transitionDuration <= 0.0L
            || item.value(QStringLiteral("alignment")).toString()
                != QStringLiteral("centered")) {
            return reject(tr("A provider timeline transition violates its exact-major contract."));
        }
        transitionIds.insert(transitionId);
    }

    if (!overview.value(QStringLiteral("expected_effects")).isObject())
        return reject(tr("The timeline overview effect declaration is malformed."));
    const QJsonObject effects = overview.value(QStringLiteral("expected_effects")).toObject();
    if (!exactKeys(effects, {"writes_source", "writes_project", "writes_media"})
        || effects.value(QStringLiteral("writes_source")).toBool(true)
        || effects.value(QStringLiteral("writes_project")).toBool(true)
        || effects.value(QStringLiteral("writes_media")).toBool(true)) {
        return reject(tr("The timeline overview is not declared read-only."));
    }

    m_peaks = std::move(peaks);
    m_segments = std::move(segments);
    m_overviewId = id;
    m_waveformId = waveformIdValue;
    m_timelineProjectionId = timelineIdValue;
    m_sourceDuration = coverage.end;
    m_timelineDuration = timelineDuration;
    updatePresentationState();
    update();
    return true;
}

void TimelineOverviewWidget::clearOverview() {
    m_peaks.clear();
    m_segments.clear();
    m_proposals.clear();
    m_overviewId.clear();
    m_waveformId.clear();
    m_timelineProjectionId.clear();
    m_sourceDuration = 0.0L;
    m_timelineDuration = 0.0L;
    updatePresentationState();
    update();
}

void TimelineOverviewWidget::setProposalOverlays(const QJsonArray &overlays) {
    QVector<Proposal> proposals;
    if (ready() && overlays.size() <= kMaximumSegments) {
        proposals.reserve(overlays.size());
        bool valid = true;
        for (const QJsonValue &value : overlays) {
            if (!value.isObject()) {
                valid = false;
                break;
            }
            const QJsonObject object = value.toObject();
            ParsedRange range;
            if (!exactKeys(object, {"range", "included"})
                || !timeRange(object.value(QStringLiteral("range")),
                              QStringLiteral("source-time"), &range)
                || range.end > m_sourceDuration + 1.0e-12L
                || !object.value(QStringLiteral("included")).isBool()) {
                valid = false;
                break;
            }
            proposals.push_back({{range.start, range.end},
                                 object.value(QStringLiteral("included")).toBool()});
        }
        if (!valid) proposals.clear();
    }
    m_proposals = std::move(proposals);
    updatePresentationState();
    update();
}

bool TimelineOverviewWidget::ready() const { return !m_overviewId.isEmpty(); }
int TimelineOverviewWidget::waveformBinCount() const { return m_peaks.size(); }
int TimelineOverviewWidget::timelineSegmentCount() const { return m_segments.size(); }
int TimelineOverviewWidget::proposalCount() const { return m_proposals.size(); }
QString TimelineOverviewWidget::overviewId() const { return m_overviewId; }
QString TimelineOverviewWidget::waveformId() const { return m_waveformId; }
QString TimelineOverviewWidget::timelineProjectionId() const {
    return m_timelineProjectionId;
}

QSize TimelineOverviewWidget::minimumSizeHint() const { return QSize(480, 120); }

void TimelineOverviewWidget::updatePresentationState() {
    setProperty("overviewReady", ready());
    setProperty("waveformBinCount", waveformBinCount());
    setProperty("timelineSegmentCount", timelineSegmentCount());
    setProperty("proposalCount", proposalCount());
    setProperty("overviewId", m_overviewId);
    setProperty("waveformId", m_waveformId);
    setProperty("timelineProjectionId", m_timelineProjectionId);
    if (ready()) {
        setAccessibleDescription(
            tr("Provider-derived overview with %1 waveform bins, %2 timeline segments, and %3 cut proposals.")
                .arg(m_peaks.size()).arg(m_segments.size()).arg(m_proposals.size()));
    } else {
        setAccessibleDescription(tr("No provider-derived timeline overview is loaded."));
    }
}

void TimelineOverviewWidget::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event)
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());
    painter.setRenderHint(QPainter::Antialiasing, false);
    const QRect bounds = rect().adjusted(12, 12, -12, -12);
    painter.setPen(palette().mid().color());
    painter.drawRect(bounds.adjusted(0, 0, -1, -1));
    if (!ready() || bounds.width() < 2 || bounds.height() < 2) {
        painter.setPen(palette().text().color());
        painter.drawText(bounds, Qt::AlignCenter, tr("Timeline overview is not loaded."));
        return;
    }

    const int waveformHeight = std::max(48, bounds.height() * 2 / 3);
    const QRect waveformRect(bounds.left() + 1, bounds.top() + 1,
                             bounds.width() - 2, waveformHeight - 2);
    const int center = waveformRect.center().y();
    painter.setPen(palette().mid().color());
    painter.drawLine(waveformRect.left(), center, waveformRect.right(), center);
    painter.setPen(QColor(54, 132, 210));
    for (int index = 0; index < m_peaks.size(); ++index) {
        const int x = waveformRect.left()
            + static_cast<int>((static_cast<long double>(index) + 0.5L)
                               * waveformRect.width() / m_peaks.size());
        const int amplitude = static_cast<int>(
            static_cast<long double>(m_peaks.at(index))
            * std::max(1, waveformRect.height() / 2 - 2) / 32768.0L);
        painter.drawLine(x, center - amplitude, x, center + amplitude);
    }
    for (const Proposal &proposal : m_proposals) {
        const int left = waveformRect.left() + static_cast<int>(
            proposal.range.start * waveformRect.width() / m_sourceDuration);
        const int right = waveformRect.left() + static_cast<int>(
            proposal.range.end * waveformRect.width() / m_sourceDuration);
        QColor color = proposal.included ? QColor(220, 72, 72, 72)
                                         : QColor(120, 120, 120, 56);
        painter.fillRect(QRect(left, waveformRect.top(), std::max(1, right - left),
                               waveformRect.height()), color);
    }

    const QRect timelineRect(bounds.left() + 1, waveformRect.bottom() + 8,
                             bounds.width() - 2,
                             std::max(18, bounds.bottom() - waveformRect.bottom() - 9));
    painter.setPen(palette().mid().color());
    painter.drawRect(timelineRect.adjusted(0, 0, -1, -1));
    for (const Segment &segment : m_segments) {
        const int left = timelineRect.left() + static_cast<int>(
            segment.range.start * timelineRect.width() / m_timelineDuration);
        const int right = timelineRect.left() + static_cast<int>(
            segment.range.end * timelineRect.width() / m_timelineDuration);
        QColor color = segment.outputEnabled ? QColor(54, 164, 110) : QColor(112, 112, 112);
        if (segment.hardLocked) color = QColor(172, 112, 40);
        painter.fillRect(QRect(left, timelineRect.top() + 2, std::max(1, right - left),
                               std::max(1, timelineRect.height() - 4)), color);
    }
}
