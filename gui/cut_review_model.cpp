// SPDX-License-Identifier: MIT
#include "cut_review_model.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <numeric>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int kMaxProposals = 16'384;
constexpr qsizetype kMaxIntentBytes = 4 * 1024 * 1024;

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

bool canonicalSigned(const QJsonValue &value, qint64 *result) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("-?(?:0|[1-9][0-9]*)")));
    const QString text = value.toString();
    if (text == QStringLiteral("-0") || !pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const qint64 number = text.toLongLong(&ok);
    if (!ok) return false;
    *result = number;
    return true;
}

bool canonicalUnsigned(const QJsonValue &value, quint64 *result) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("(?:0|[1-9][0-9]*)")));
    const QString text = value.toString();
    if (!pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const quint64 number = text.toULongLong(&ok);
    if (!ok) return false;
    *result = number;
    return true;
}

bool rational(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject object = value.toObject();
    qint64 numerator = 0;
    quint64 denominator = 0;
    if (!exactKeys(object, {"num", "den"})
        || !canonicalSigned(object.value(QStringLiteral("num")), &numerator)
        || !canonicalUnsigned(object.value(QStringLiteral("den")), &denominator)
        || denominator == 0
        || denominator > static_cast<quint64>(std::numeric_limits<qint64>::max())) {
        return false;
    }
    const quint64 magnitude = numerator < 0
        ? static_cast<quint64>(-(numerator + 1)) + 1
        : static_cast<quint64>(numerator);
    return magnitude <= 1'000'000'000ULL && denominator <= 1'000'000'000ULL
        && std::gcd(magnitude, denominator) == 1;
}

bool range(const QJsonValue &value, const QString &domain) {
    if (!value.isObject()) return false;
    const QJsonObject object = value.toObject();
    if (!exactKeys(object, {"domain", "start", "end"})
        || object.value(QStringLiteral("domain")).toString() != domain
        || !rational(object.value(QStringLiteral("start")))
        || !rational(object.value(QStringLiteral("end")))) {
        return false;
    }
    const QJsonObject start = object.value(QStringLiteral("start")).toObject();
    const QJsonObject end = object.value(QStringLiteral("end")).toObject();
    qint64 startNum = 0;
    qint64 endNum = 0;
    quint64 startDen = 0;
    quint64 endDen = 0;
    return canonicalSigned(start.value(QStringLiteral("num")), &startNum)
        && canonicalSigned(end.value(QStringLiteral("num")), &endNum)
        && canonicalUnsigned(start.value(QStringLiteral("den")), &startDen)
        && canonicalUnsigned(end.value(QStringLiteral("den")), &endDen)
        && startNum >= 0 && endNum >= 0
        && endNum * static_cast<qint64>(startDen)
            > startNum * static_cast<qint64>(endDen);
}

QString pointText(const QJsonObject &point) {
    return point.value(QStringLiteral("num")).toString()
        + QLatin1Char('/') + point.value(QStringLiteral("den")).toString();
}

QString rangeText(const QJsonObject &value) {
    if (value.isEmpty()) return CutReviewModel::tr("Not removable after padding");
    return CutReviewModel::tr("%1 to %2")
        .arg(pointText(value.value(QStringLiteral("start")).toObject()),
             pointText(value.value(QStringLiteral("end")).toObject()));
}

bool writeAll(int fd, const QByteArray &bytes) {
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        const ssize_t count = ::write(fd, bytes.constData() + offset,
                                      static_cast<size_t>(bytes.size() - offset));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        offset += count;
    }
    return true;
}
}

CutReviewModel::CutReviewModel(QObject *parent) : QAbstractTableModel(parent) {}

int CutReviewModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_proposals.size();
}

int CutReviewModel::columnCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant CutReviewModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_proposals.size()) return {};
    const Proposal &proposal = m_proposals.at(index.row());
    if (role == Qt::CheckStateRole && index.column() == Include) {
        return proposal.included ? Qt::Checked : Qt::Unchecked;
    }
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case Include: return proposal.included ? tr("Remove") : tr("Keep");
        case Number: return index.row() + 1;
        case ObservationRange: return rangeText(proposal.observationRange);
        case RemovalRange: return rangeText(proposal.removalRange);
        default: return {};
        }
    }
    if (role == Qt::ToolTipRole) return proposal.observationId;
    if (role == Qt::AccessibleTextRole) {
        return tr("Proposal %1: %2; observed %3; removal %4")
            .arg(index.row() + 1)
            .arg(proposal.included ? tr("remove") : tr("keep"),
                 rangeText(proposal.observationRange), rangeText(proposal.removalRange));
    }
    return {};
}

QVariant CutReviewModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case Include: return tr("Decision");
    case Number: return tr("Cut");
    case ObservationRange: return tr("Observed silence");
    case RemovalRange: return tr("Proposed removal");
    default: return {};
    }
}

Qt::ItemFlags CutReviewModel::flags(const QModelIndex &index) const {
    Qt::ItemFlags result = QAbstractTableModel::flags(index);
    if (index.isValid() && index.column() == Include) result |= Qt::ItemIsUserCheckable;
    return result;
}

bool CutReviewModel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if (!index.isValid() || index.column() != Include || role != Qt::CheckStateRole
        || index.row() < 0 || index.row() >= m_proposals.size()) {
        return false;
    }
    const bool included = value.toInt() == Qt::Checked;
    Proposal &proposal = m_proposals[index.row()];
    if (proposal.included == included) return true;
    proposal.included = included;
    m_dirty = true;
    emit dataChanged(index, index, {Qt::CheckStateRole, Qt::DisplayRole, Qt::AccessibleTextRole});
    emit reviewChanged();
    return true;
}

bool CutReviewModel::loadPlan(const QJsonObject &document, QString *errorMessage) {
    auto reject = [errorMessage](const QString &message) {
        if (errorMessage) *errorMessage = message;
        return false;
    };
    if (document.value(QStringLiteral("schema")).toString()
            != QStringLiteral("synapse.video.timeline-edit-plan/v1")
        || !document.value(QStringLiteral("plan")).isObject()) {
        return reject(tr("The façade did not return a timeline review plan."));
    }
    const QJsonObject plan = document.value(QStringLiteral("plan")).toObject();
    if (!plan.value(QStringLiteral("review")).isObject()) {
        return reject(tr("The timeline plan has no provider-authored review summary."));
    }
    const QJsonObject review = plan.value(QStringLiteral("review")).toObject();
    QString analysisId;
    QString decisionIdValue;
    if (!exactKeys(review, {"schema", "analysis_plan_id", "decision_id",
                            "selection_policy", "proposals"})
        || review.value(QStringLiteral("schema")).toString()
            != QStringLiteral("synapse.video.silence-review-summary/v1")
        || !canonicalHash(review.value(QStringLiteral("analysis_plan_id")), &analysisId)
        || !canonicalHash(review.value(QStringLiteral("decision_id")), &decisionIdValue)
        || review.value(QStringLiteral("selection_policy")).toString()
            != QStringLiteral("explicit-all-observations")
        || !review.value(QStringLiteral("proposals")).isArray()) {
        return reject(tr("The timeline review summary violates its exact-major contract."));
    }
    const QJsonArray proposals = review.value(QStringLiteral("proposals")).toArray();
    if (proposals.isEmpty() || proposals.size() > kMaxProposals) {
        return reject(tr("The timeline review proposal count is outside the supported bound."));
    }
    QVector<Proposal> parsed;
    parsed.reserve(proposals.size());
    QSet<QString> seen;
    for (const QJsonValue &value : proposals) {
        if (!value.isObject()) return reject(tr("A timeline review proposal is not an object."));
        const QJsonObject object = value.toObject();
        QString observationIdValue;
        if (!exactKeys(object, {"observation_id", "disposition", "observation_range",
                                "proposed_removal_range", "preview_range"})
            || !canonicalHash(object.value(QStringLiteral("observation_id")), &observationIdValue)
            || seen.contains(observationIdValue)
            || !range(object.value(QStringLiteral("observation_range")), QStringLiteral("source-time"))) {
            return reject(tr("A timeline review proposal is malformed or duplicated."));
        }
        const QString disposition = object.value(QStringLiteral("disposition")).toString();
        if (disposition != QStringLiteral("include") && disposition != QStringLiteral("exclude")) {
            return reject(tr("A timeline review disposition is unsupported."));
        }
        QJsonObject removal;
        if (!object.value(QStringLiteral("proposed_removal_range")).isNull()) {
            if (!range(object.value(QStringLiteral("proposed_removal_range")),
                       QStringLiteral("source-time"))) {
                return reject(tr("A proposed removal range is malformed."));
            }
            removal = object.value(QStringLiteral("proposed_removal_range")).toObject();
        }
        QJsonObject preview;
        if (!object.value(QStringLiteral("preview_range")).isNull()) {
            if (!range(object.value(QStringLiteral("preview_range")),
                       QStringLiteral("container-time"))) {
                return reject(tr("A provider-authored preview range is malformed."));
            }
            preview = object.value(QStringLiteral("preview_range")).toObject();
        }
        seen.insert(observationIdValue);
        parsed.push_back({observationIdValue, disposition == QStringLiteral("include"),
                          object.value(QStringLiteral("observation_range")).toObject(),
                          removal, preview});
    }
    beginResetModel();
    m_proposals = std::move(parsed);
    m_analysisPlanId = analysisId;
    m_decisionId = decisionIdValue;
    m_dirty = false;
    endResetModel();
    return true;
}

bool CutReviewModel::writeIntent(const QString &path, QString *errorMessage) const {
    if (m_analysisPlanId.isEmpty() || m_proposals.isEmpty()) {
        if (errorMessage) *errorMessage = tr("No reviewed analysis plan is available.");
        return false;
    }
    QVector<Proposal> sorted = m_proposals;
    std::sort(sorted.begin(), sorted.end(), [](const Proposal &left, const Proposal &right) {
        return left.observationId < right.observationId;
    });
    QJsonArray selections;
    for (const Proposal &proposal : sorted) {
        selections.append(QJsonObject{
            {QStringLiteral("observation_id"), proposal.observationId},
            {QStringLiteral("disposition"), proposal.included
                ? QStringLiteral("include") : QStringLiteral("exclude")},
        });
    }
    const QJsonObject intent{
        {QStringLiteral("schema"), QStringLiteral("synapse.video.silence-review-intent/v1")},
        {QStringLiteral("analysis_plan_id"), m_analysisPlanId},
        {QStringLiteral("selections"), selections},
    };
    const QByteArray bytes = QJsonDocument(intent).toJson(QJsonDocument::Compact);
    if (bytes.isEmpty() || bytes.size() > kMaxIntentBytes) {
        if (errorMessage) *errorMessage = tr("The review intent exceeds its control-plane bound.");
        return false;
    }
    const QByteArray encoded = QFile::encodeName(path);
    const int fd = ::open(encoded.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        if (errorMessage) *errorMessage = tr("The private review intent could not be created without overwrite.");
        return false;
    }
    const bool written = writeAll(fd, bytes) && ::fsync(fd) == 0;
    const int closeResult = ::close(fd);
    if (!written || closeResult != 0) {
        ::unlink(encoded.constData());
        if (errorMessage) *errorMessage = tr("The private review intent could not be durably written.");
        return false;
    }
    return true;
}

bool CutReviewModel::hasIncludedProposal() const {
    return std::any_of(m_proposals.cbegin(), m_proposals.cend(),
                       [](const Proposal &proposal) {
                           return proposal.included && !proposal.removalRange.isEmpty();
                       });
}

bool CutReviewModel::dirty() const { return m_dirty; }
QString CutReviewModel::analysisPlanId() const { return m_analysisPlanId; }
QString CutReviewModel::decisionId() const { return m_decisionId; }

QJsonObject CutReviewModel::previewRange(int row) const {
    return row >= 0 && row < m_proposals.size() ? m_proposals.at(row).previewRange : QJsonObject{};
}

QJsonArray CutReviewModel::proposalOverlays() const {
    QJsonArray overlays;
    for (const Proposal &proposal : m_proposals) {
        if (proposal.removalRange.isEmpty()) continue;
        overlays.append(QJsonObject{
            {QStringLiteral("range"), proposal.removalRange},
            {QStringLiteral("included"), proposal.included},
        });
    }
    return overlays;
}

QString CutReviewModel::observationId(int row) const {
    return row >= 0 && row < m_proposals.size() ? m_proposals.at(row).observationId : QString{};
}
