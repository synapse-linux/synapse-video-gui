// SPDX-License-Identifier: MIT
#include "preview_session_client.h"

#include "contract_client.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QIODevice>
#include <QMediaDevices>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QSocketNotifier>
#include <QUuid>

#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <numeric>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr qsizetype kMaxTerminal = 4 * 1024 * 1024;
constexpr qsizetype kMaxStderr = 1024 * 1024;
constexpr qsizetype kMaxEventLine = 65'536;
constexpr qsizetype kMaxAudioBuffer = 8 * 1024 * 1024;

bool exactKeys(const QJsonObject &object, std::initializer_list<const char *> keys) {
    QSet<QString> expected;
    for (const char *key : keys) expected.insert(QString::fromLatin1(key));
    const QStringList actualList = object.keys();
    return QSet<QString>(actualList.begin(), actualList.end()) == expected;
}

bool canonicalUnsigned(const QJsonValue &value, quint64 maximum, quint64 *result) {
    if (!value.isString()) return false;
    const QString text = value.toString();
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("(?:0|[1-9][0-9]*)")));
    if (!pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const quint64 number = text.toULongLong(&ok);
    if (!ok || number > maximum) return false;
    *result = number;
    return true;
}

bool canonicalId(const QJsonValue &value, QString *result) {
    if (!value.isString()) return false;
    const QString text = value.toString();
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9][A-Za-z0-9._:-]{0,127}")));
    if (!pattern.match(text).hasMatch()) return false;
    *result = text;
    return true;
}

bool boundedAscii(const QJsonValue &value) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9][A-Za-z0-9._:+-]{0,127}")));
    return pattern.match(value.toString()).hasMatch();
}

bool boundedText(const QJsonValue &value) {
    if (!value.isString()) return false;
    const QString text = value.toString();
    if (text.isEmpty() || text.toUtf8().size() > 128) return false;
    for (const QChar character : text) {
        if (character.unicode() < 0x20 || character.unicode() == 0x7f) return false;
    }
    return true;
}

bool canonicalHash(const QJsonValue &value) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("sha256:[0-9a-f]{64}")));
    return pattern.match(value.toString()).hasMatch();
}

bool canonicalSigned(const QJsonValue &value, qint64 *result) {
    if (!value.isString()) return false;
    const QString text = value.toString();
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("-?(?:0|[1-9][0-9]*)")));
    if (text == QStringLiteral("-0") || !pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const qint64 number = text.toLongLong(&ok);
    if (!ok) return false;
    *result = number;
    return true;
}

bool rationalValue(const QJsonValue &value, qint64 *numerator = nullptr,
                   quint64 *denominator = nullptr) {
    if (!value.isObject()) return false;
    const QJsonObject object = value.toObject();
    qint64 num = 0;
    quint64 den = 0;
    if (!exactKeys(object, {"num", "den"})
        || !canonicalSigned(object.value(QStringLiteral("num")), &num)
        || !canonicalUnsigned(object.value(QStringLiteral("den")),
                              static_cast<quint64>(std::numeric_limits<qint64>::max()), &den)
        || den == 0) {
        return false;
    }
    const quint64 magnitude = num < 0
        ? static_cast<quint64>(-(num + 1)) + 1
        : static_cast<quint64>(num);
    // The GUI presentation profile narrows exact rationals to avoid any
    // cross-product overflow while the façade retains the full int64 domain.
    if (magnitude > 1'000'000'000ULL || den > 1'000'000'000ULL
        || std::gcd(magnitude, den) != 1) return false;
    if (numerator) *numerator = num;
    if (denominator) *denominator = den;
    return true;
}

bool pointValue(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject point = value.toObject();
    return exactKeys(point, {"domain", "value"})
        && point.value(QStringLiteral("domain")).toString() == QStringLiteral("container-time")
        && rationalValue(point.value(QStringLiteral("value")));
}

bool rangeValue(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject range = value.toObject();
    qint64 startNum = 0;
    qint64 endNum = 0;
    quint64 startDen = 0;
    quint64 endDen = 0;
    if (!exactKeys(range, {"domain", "start", "end"})
        || range.value(QStringLiteral("domain")).toString() != QStringLiteral("container-time")
        || !rationalValue(range.value(QStringLiteral("start")), &startNum, &startDen)
        || !rationalValue(range.value(QStringLiteral("end")), &endNum, &endDen)) {
        return false;
    }
    return endNum * static_cast<qint64>(startDen)
        > startNum * static_cast<qint64>(endDen);
}

bool providerValue(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject provider = value.toObject();
    if (!exactKeys(provider, {"role_id", "provider_id", "version", "binary_sha256",
                              "build_id", "engine"})
        || provider.value(QStringLiteral("role_id")).toString() != QStringLiteral("provider.preview")
        || provider.value(QStringLiteral("provider_id")).toString() != QStringLiteral("org.synapse.video.preview")
        || !boundedAscii(provider.value(QStringLiteral("version")))
        || !canonicalHash(provider.value(QStringLiteral("binary_sha256")))) {
        return false;
    }
    QString buildId;
    if (!canonicalId(provider.value(QStringLiteral("build_id")), &buildId)
        || !provider.value(QStringLiteral("engine")).isObject()) {
        return false;
    }
    const QJsonObject engine = provider.value(QStringLiteral("engine")).toObject();
    QString engineId;
    if (!exactKeys(engine, {"engine_id", "version", "binary_sha256", "configuration_sha256",
                            "runtime_closure_sha256", "adapter_profile_ids"})
        || !canonicalId(engine.value(QStringLiteral("engine_id")), &engineId)
        || !boundedAscii(engine.value(QStringLiteral("version")))
        || !canonicalHash(engine.value(QStringLiteral("binary_sha256")))
        || !canonicalHash(engine.value(QStringLiteral("configuration_sha256")))
        || !canonicalHash(engine.value(QStringLiteral("runtime_closure_sha256")))) {
        return false;
    }
    const QJsonArray profiles = engine.value(QStringLiteral("adapter_profile_ids")).toArray();
    return profiles.size() == 2
        && boundedAscii(profiles.at(0)) && boundedAscii(profiles.at(1))
        && profiles.at(0).toString().endsWith(QStringLiteral(".preview.decode-v1"))
        && profiles.at(1).toString().endsWith(
            QStringLiteral(".timeline-waveform.s16-peak-512-v1"))
        && profiles.at(0) != profiles.at(1);
}

bool sandboxLockValue(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject sandbox = value.toObject();
    if (!exactKeys(sandbox, {"profile_id", "profile_revision_id", "profile", "tools"})
        || sandbox.value(QStringLiteral("profile_id")).toString()
            != QStringLiteral("org.synapse.video.sandbox.provider-bounded-v1")
        || sandbox.value(QStringLiteral("profile_revision_id")).toString()
            != QStringLiteral("sha256:1568b2638d15ee08988f12d2acec5ae81b9ebf07996b17a4b9ff6685859e1f5d")) {
        return false;
    }
    const QJsonObject profile = sandbox.value(QStringLiteral("profile")).toObject();
    if (!exactKeys(profile, {"major", "platform", "cgroup_manager", "memory_max_bytes",
                             "memory_swap_max_bytes", "tasks_max", "cpu_quota_percent",
                             "network", "root_filesystem", "writable_authority",
                             "temporary_filesystem", "runtime_filesystem", "namespaces", "capabilities",
                             "no_new_privileges", "parent_death", "scope_kill_mode"})
        || profile.value(QStringLiteral("major")).toString() != QStringLiteral("1")
        || profile.value(QStringLiteral("platform")).toString() != QStringLiteral("linux")
        || profile.value(QStringLiteral("cgroup_manager")).toString() != QStringLiteral("systemd-user-scope-v1")
        || profile.value(QStringLiteral("memory_max_bytes")).toString() != QStringLiteral("1073741824")
        || profile.value(QStringLiteral("memory_swap_max_bytes")).toString() != QStringLiteral("0")
        || profile.value(QStringLiteral("tasks_max")).toString() != QStringLiteral("64")
        || profile.value(QStringLiteral("cpu_quota_percent")).toString() != QStringLiteral("800")
        || profile.value(QStringLiteral("network")).toString() != QStringLiteral("private-namespace")
        || profile.value(QStringLiteral("root_filesystem")).toString() != QStringLiteral("host-read-only")
        || profile.value(QStringLiteral("writable_authority")).toString() != QStringLiteral("inherited-descriptors-only")
        || profile.value(QStringLiteral("temporary_filesystem")).toString() != QStringLiteral("private-tmpfs")
        || profile.value(QStringLiteral("runtime_filesystem")).toString() != QStringLiteral("private-tmpfs")
        || profile.value(QStringLiteral("capabilities")).toString() != QStringLiteral("drop-all")
        || !profile.value(QStringLiteral("no_new_privileges")).isBool()
        || !profile.value(QStringLiteral("no_new_privileges")).toBool()
        || profile.value(QStringLiteral("parent_death")).toString() != QStringLiteral("kill")
        || profile.value(QStringLiteral("scope_kill_mode")).toString() != QStringLiteral("control-group")) {
        return false;
    }
    const QJsonArray namespaces = profile.value(QStringLiteral("namespaces")).toArray();
    const QStringList expectedNamespaces{
        QStringLiteral("cgroup"), QStringLiteral("ipc"), QStringLiteral("mount"),
        QStringLiteral("network"), QStringLiteral("pid"), QStringLiteral("user"),
        QStringLiteral("uts"),
    };
    if (namespaces.size() != expectedNamespaces.size()) return false;
    for (qsizetype index = 0; index < namespaces.size(); ++index) {
        if (namespaces.at(index).toString() != expectedNamespaces.at(index)) return false;
    }
    const QJsonArray tools = sandbox.value(QStringLiteral("tools")).toArray();
    if (tools.size() != 2) return false;
    QSet<QString> toolIds;
    for (const QJsonValue &toolValue : tools) {
        if (!toolValue.isObject()) return false;
        const QJsonObject tool = toolValue.toObject();
        if (!exactKeys(tool, {"tool_id", "version", "binary_sha256",
                              "version_text_sha256", "runtime_closure_sha256"})
            || !boundedText(tool.value(QStringLiteral("version")))
            || !canonicalHash(tool.value(QStringLiteral("binary_sha256")))
            || !canonicalHash(tool.value(QStringLiteral("version_text_sha256")))
            || !canonicalHash(tool.value(QStringLiteral("runtime_closure_sha256")))) {
            return false;
        }
        toolIds.insert(tool.value(QStringLiteral("tool_id")).toString());
    }
    return toolIds == QSet<QString>{QStringLiteral("org.containers.bubblewrap"),
                                    QStringLiteral("org.freedesktop.systemd-run")};
}

bool projectPreimageValue(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const QJsonObject preimage = value.toObject();
    QString projectId;
    return exactKeys(preimage, {"project_id", "revision_id", "content_id"})
        && canonicalId(preimage.value(QStringLiteral("project_id")), &projectId)
        && canonicalHash(preimage.value(QStringLiteral("revision_id")))
        && canonicalHash(preimage.value(QStringLiteral("content_id")));
}

bool createPipe(int *readFd, int *writeFd) {
    int descriptors[2] = {-1, -1};
    if (::pipe2(descriptors, O_CLOEXEC | O_NONBLOCK) != 0) return false;
    *readFd = descriptors[0];
    *writeFd = descriptors[1];
    return true;
}

void closeFd(int *fd) {
    if (*fd >= 0) {
        ::close(*fd);
        *fd = -1;
    }
}

QByteArray controlRecord(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}
}

PreviewSessionClient::PreviewSessionClient(QString facadePath, bool enableAudioOutput, QObject *parent)
    : QObject(parent), m_facadePath(std::move(facadePath)),
      m_enableAudioOutput(enableAudioOutput) {
    connect(&m_process, &QProcess::started, this, &PreviewSessionClient::processStarted);
    connect(&m_process, &QProcess::errorOccurred, this, &PreviewSessionClient::processError);
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, &PreviewSessionClient::processFinished);
    connect(&m_process, &QProcess::readyReadStandardOutput,
            this, &PreviewSessionClient::readStandardOutput);
    connect(&m_process, &QProcess::readyReadStandardError,
            this, &PreviewSessionClient::readStandardError);
}

PreviewSessionClient::~PreviewSessionClient() {
    if (active()) {
        m_process.kill();
        m_process.waitForFinished(2000);
    }
    stopAudio();
    closeDescriptors();
}

bool PreviewSessionClient::active() const {
    return m_process.state() != QProcess::NotRunning;
}

bool PreviewSessionClient::opened() const {
    return m_opened;
}

QStringList PreviewSessionClient::lastArguments() const {
    return m_lastArguments;
}

void PreviewSessionClient::resetSession() {
    m_expectedRevisionId.clear();
    m_requestId.clear();
    m_sessionId.clear();
    m_failureCode.clear();
    m_failureMessage.clear();
    m_providerIdentity = {};
    m_expectedProviderIdentity = {};
    m_projectPreimage = {};
    m_stdout.clear();
    m_stderr.clear();
    m_eventBuffer.clear();
    m_videoBuffer.clear();
    m_audioBuffer.clear();
    m_eventSequence = 0;
    m_controlSequence = 0;
    m_videoBytes = 0;
    m_audioBytes = 0;
    m_maxVideoBytes = 0;
    m_maxAudioBytes = 0;
    m_frameBytes = 0;
    m_width = 0;
    m_height = 0;
    m_opened = false;
    m_closeRequested = false;
    m_failed = false;
    m_failureEmitted = false;
    m_overflow = false;
}

bool PreviewSessionClient::loadExpectedProvider(const QStringList &arguments) {
    const int index = arguments.indexOf(QStringLiteral("--provider-lock"));
    if (index < 0 || index + 1 >= arguments.size()
        || arguments.lastIndexOf(QStringLiteral("--provider-lock")) != index) {
        return false;
    }
    const QString path = QDir::cleanPath(arguments.at(index + 1));
    const QFileInfo pathInfo(path);
    if (!pathInfo.isAbsolute() || pathInfo.isSymLink()
        || pathInfo.canonicalFilePath() != pathInfo.absoluteFilePath()) {
        return false;
    }
    const QByteArray encodedPath = QFile::encodeName(path);
    const int fd = ::open(encodedPath.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    QByteArray bytes;
    bool safe = false;
    struct stat info {};
    if (::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == ::geteuid()
        && info.st_nlink == 1 && (info.st_mode & 0077) == 0
        && info.st_size > 0 && info.st_size <= 4 * 1024 * 1024) {
        bytes.resize(static_cast<qsizetype>(info.st_size));
        qsizetype offset = 0;
        safe = true;
        while (offset < bytes.size()) {
            const ssize_t count = ::read(fd, bytes.data() + offset,
                                         static_cast<size_t>(bytes.size() - offset));
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                safe = false;
                break;
            }
            offset += count;
        }
        char probe = 0;
        if (safe && ::read(fd, &probe, 1) != 0) safe = false;
    }
    ::close(fd);
    if (!safe) return false;
    QJsonObject outer;
    QString error;
    if (!ContractClient::parseStrictObject(bytes, &outer, &error)
        || !exactKeys(outer, {"schema", "lock_id", "lock"})
        || outer.value(QStringLiteral("schema")).toString()
            != QStringLiteral("synapse.video.provider-lock/v1")
        || !canonicalHash(outer.value(QStringLiteral("lock_id")))) {
        return false;
    }
    const QJsonObject lock = outer.value(QStringLiteral("lock")).toObject();
    if (!exactKeys(lock, {"profile_id", "profile_revision_id", "platform", "architecture",
                          "baseline", "providers", "effective_budgets", "sandbox"})
        || !sandboxLockValue(lock.value(QStringLiteral("sandbox")))) {
        return false;
    }
    const QJsonArray providers = lock.value(QStringLiteral("providers")).toArray();
    if (providers.isEmpty() || providers.size() > 16) return false;
    QJsonObject match;
    for (const QJsonValue &value : providers) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        if (!exactKeys(item, {"role_id", "provider_id", "version", "binary_sha256",
                              "build_id", "build_sha256", "capability_ids", "operation_ids",
                              "request_schemas", "result_schemas", "binding_classes",
                              "effective_limits", "engine", "qualification_record_ids"})) {
            return false;
        }
        if (item.value(QStringLiteral("role_id")).toString() == QStringLiteral("provider.preview")) {
            if (!match.isEmpty()) return false;
            const QJsonArray capabilities = item.value(QStringLiteral("capability_ids")).toArray();
            QSet<QString> capabilityIds;
            for (const QJsonValue &capability : capabilities) {
                if (!boundedAscii(capability) || capabilityIds.contains(capability.toString())) return false;
                capabilityIds.insert(capability.toString());
            }
            if (!capabilityIds.contains(QStringLiteral("runtime.sandbox"))) return false;
            const QJsonArray qualificationRecords =
                item.value(QStringLiteral("qualification_record_ids")).toArray();
            QSet<QString> qualificationIds;
            for (const QJsonValue &recordId : qualificationRecords) {
                if (!canonicalHash(recordId) || qualificationIds.contains(recordId.toString())) return false;
                qualificationIds.insert(recordId.toString());
            }
            const QSet<QString> expectedQualificationIds{
                QStringLiteral("sha256:61174393c9f98e075f35c033633bc52239623eaf89a783a190ac829201fadb43"),
                QStringLiteral("sha256:c9c09f797fdb4d284bbc8c74baf576211c842c3c68022533b1615d41ca7d0eff"),
            };
            if (qualificationIds != expectedQualificationIds) return false;
            match = {
                {QStringLiteral("role_id"), item.value(QStringLiteral("role_id"))},
                {QStringLiteral("provider_id"), item.value(QStringLiteral("provider_id"))},
                {QStringLiteral("version"), item.value(QStringLiteral("version"))},
                {QStringLiteral("binary_sha256"), item.value(QStringLiteral("binary_sha256"))},
                {QStringLiteral("build_id"), item.value(QStringLiteral("build_id"))},
                {QStringLiteral("engine"), item.value(QStringLiteral("engine"))},
            };
        }
    }
    if (!providerValue(match)) return false;
    m_expectedProviderIdentity = match;
    return true;
}

bool PreviewSessionClient::openSession(const QStringList &arguments,
                                       const QString &expectedRevisionId) {
    const QFileInfo facade(m_facadePath);
    if (active() || !facade.isAbsolute() || !facade.isFile() || facade.isSymLink()
        || !facade.isExecutable() || expectedRevisionId.isEmpty()) {
        return false;
    }
    stopAudio();
    closeDescriptors();
    resetSession();
    m_expectedRevisionId = expectedRevisionId;
    if (!loadExpectedProvider(arguments)) return false;
    if (!createPipe(&m_eventRead, &m_eventWriteChild)
        || !createPipe(&m_videoRead, &m_videoWriteChild)
        || !createPipe(&m_audioRead, &m_audioWriteChild)) {
        closeDescriptors();
        return false;
    }
    m_eventNotifier = new QSocketNotifier(m_eventRead, QSocketNotifier::Read, this);
    m_videoNotifier = new QSocketNotifier(m_videoRead, QSocketNotifier::Read, this);
    m_audioNotifier = new QSocketNotifier(m_audioRead, QSocketNotifier::Read, this);
    connect(m_eventNotifier, &QSocketNotifier::activated, this, &PreviewSessionClient::readEvents);
    connect(m_videoNotifier, &QSocketNotifier::activated, this, &PreviewSessionClient::readVideo);
    connect(m_audioNotifier, &QSocketNotifier::activated, this, &PreviewSessionClient::readAudio);

    QStringList actual = arguments;
    actual << QStringLiteral("--events-fd") << QString::number(m_eventWriteChild)
           << QStringLiteral("--control-stdin")
           << QStringLiteral("--video-fd") << QString::number(m_videoWriteChild)
           << QStringLiteral("--audio-fd") << QString::number(m_audioWriteChild);
    m_lastArguments = actual;
    const int eventFd = m_eventWriteChild;
    const int videoFd = m_videoWriteChild;
    const int audioFd = m_audioWriteChild;
    m_process.setChildProcessModifier([this, eventFd, videoFd, audioFd]() {
        for (int fd : {eventFd, videoFd, audioFd}) {
            if (::fcntl(fd, F_SETFD, 0) != 0) {
                m_process.failChildProcessModifier("fcntl(F_SETFD)", errno);
            }
        }
    });
    QProcess::UnixProcessParameters unixParameters;
    unixParameters.flags = QProcess::UnixProcessFlag::ResetSignalHandlers
        | QProcess::UnixProcessFlag::DisableCoreDumps;
    m_process.setUnixProcessParameters(unixParameters);
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("HOME"), QStringLiteral("/nonexistent"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
    environment.insert(QStringLiteral("TZ"), QStringLiteral("UTC"));
    m_process.setProcessEnvironment(environment);
    m_process.setProgram(m_facadePath);
    m_process.setArguments(actual);
    m_process.setWorkingDirectory(QStringLiteral("/"));
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    m_process.start(QIODevice::ReadWrite);
    return true;
}

void PreviewSessionClient::processStarted() {
    closeFd(&m_eventWriteChild);
    closeFd(&m_videoWriteChild);
    closeFd(&m_audioWriteChild);
}

bool PreviewSessionClient::sendControl(const QString &action, const QJsonObject &extra) {
    if (!active() || !m_opened || m_closeRequested) return false;
    QJsonObject document{
        {QStringLiteral("schema"), QStringLiteral("synapse.video.preview-control/v1")},
        {QStringLiteral("request_id"), m_requestId},
        {QStringLiteral("session_id"), m_sessionId},
        {QStringLiteral("sequence"), QString::number(++m_controlSequence)},
        {QStringLiteral("action"), action},
    };
    for (auto it = extra.begin(); it != extra.end(); ++it) document.insert(it.key(), it.value());
    const QByteArray data = controlRecord(document);
    if (data.size() > kMaxEventLine || m_process.bytesToWrite() + data.size() > kMaxEventLine
        || m_process.write(data) != data.size()) {
        failProtocol(tr("The preview control channel could not accept a bounded record."));
        return false;
    }
    if (action == QStringLiteral("close")) {
        m_closeRequested = true;
        m_process.closeWriteChannel();
    }
    return true;
}

bool PreviewSessionClient::play() {
    return sendControl(QStringLiteral("play"), {
        {QStringLiteral("rate"), QJsonObject{{QStringLiteral("num"), QStringLiteral("1")},
                                              {QStringLiteral("den"), QStringLiteral("1")}}},
    });
}

bool PreviewSessionClient::pause() {
    return sendControl(QStringLiteral("pause"));
}

bool PreviewSessionClient::seek(const QString &numerator, const QString &denominator) {
    static const QRegularExpression integer(
        QRegularExpression::anchoredPattern(QStringLiteral("-?(?:0|[1-9][0-9]*)")));
    static const QRegularExpression positive(
        QRegularExpression::anchoredPattern(QStringLiteral("(?:[1-9][0-9]*)")));
    if (numerator == QStringLiteral("-0") || !integer.match(numerator).hasMatch()
        || !positive.match(denominator).hasMatch()) return false;
    return sendControl(QStringLiteral("seek"), {
        {QStringLiteral("position"), QJsonObject{
            {QStringLiteral("domain"), QStringLiteral("container-time")},
            {QStringLiteral("value"), QJsonObject{{QStringLiteral("num"), numerator},
                                                   {QStringLiteral("den"), denominator}}},
        }},
    });
}

bool PreviewSessionClient::closeSession() {
    return sendControl(QStringLiteral("close"));
}

bool PreviewSessionClient::cancel() {
    if (!active() || !m_opened || m_closeRequested) return false;
    const QJsonObject document{
        {QStringLiteral("schema"), QStringLiteral("synapse.video.cancel/v1")},
        {QStringLiteral("request_id"), m_requestId},
        {QStringLiteral("cancel_id"), QStringLiteral("cancel:gui:")
            + QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("reason"), QStringLiteral("user-request")},
    };
    const QByteArray data = controlRecord(document);
    if (data.size() > kMaxEventLine || m_process.bytesToWrite() + data.size() > kMaxEventLine
        || m_process.write(data) != data.size()) {
        failProtocol(tr("The preview cancellation channel could not accept a bounded record."));
        return false;
    }
    m_closeRequested = true;
    m_process.closeWriteChannel();
    return true;
}

bool PreviewSessionClient::configureEndpoints(const QJsonObject &openResult) {
    const QJsonArray endpoints = openResult.value(QStringLiteral("endpoints")).toArray();
    if (endpoints.size() != 2) return false;
    QJsonObject video;
    QJsonObject audio;
    for (const QJsonValue &value : endpoints) {
        if (!value.isObject()) return false;
        const QJsonObject endpoint = value.toObject();
        if (!exactKeys(endpoint, {"token", "class", "direction", "transport", "media_kind",
                                  "format", "expected_bytes", "session_max_bytes"})
            || endpoint.value(QStringLiteral("class")).toString() != QStringLiteral("preview.endpoint")
            || endpoint.value(QStringLiteral("direction")).toString() != QStringLiteral("provider-to-client")
            || endpoint.value(QStringLiteral("transport")).toString() != QStringLiteral("pipe")) {
            return false;
        }
        const QString kind = endpoint.value(QStringLiteral("media_kind")).toString();
        if (kind == QStringLiteral("video-frames")) video = endpoint;
        else if (kind == QStringLiteral("audio-pcm")) audio = endpoint;
        else return false;
    }
    if (video.isEmpty() || audio.isEmpty()
        || video.value(QStringLiteral("token")).toString() != QStringLiteral("preview-video")
        || audio.value(QStringLiteral("token")).toString() != QStringLiteral("preview-audio")) {
        return false;
    }
    quint64 expectedVideoBytes = 0;
    quint64 expectedAudioBytes = 0;
    if (!canonicalUnsigned(video.value(QStringLiteral("expected_bytes")), 1024ULL * 1024 * 1024, &expectedVideoBytes)
        || !canonicalUnsigned(video.value(QStringLiteral("session_max_bytes")), 1024ULL * 1024 * 1024, &m_maxVideoBytes)
        || !canonicalUnsigned(audio.value(QStringLiteral("expected_bytes")), 256ULL * 1024 * 1024, &expectedAudioBytes)
        || !canonicalUnsigned(audio.value(QStringLiteral("session_max_bytes")), 256ULL * 1024 * 1024, &m_maxAudioBytes)
        || expectedVideoBytes == 0 || expectedAudioBytes == 0
        || expectedVideoBytes > m_maxVideoBytes || expectedAudioBytes > m_maxAudioBytes) {
        return false;
    }
    const QJsonObject videoFormat = video.value(QStringLiteral("format")).toObject();
    const QJsonObject audioFormat = audio.value(QStringLiteral("format")).toObject();
    if (!exactKeys(videoFormat, {"pixel_format", "width", "height", "frame_rate"})
        || !exactKeys(audioFormat, {"sample_format", "sample_rate", "channels", "channel_layout"})
        || videoFormat.value(QStringLiteral("pixel_format")).toString() != QStringLiteral("rgb24")
        || audioFormat.value(QStringLiteral("sample_format")).toString() != QStringLiteral("s16le")
        || !boundedText(audioFormat.value(QStringLiteral("channel_layout")))) {
        return false;
    }
    quint64 width = 0;
    quint64 height = 0;
    quint64 channels = 0;
    if (!canonicalUnsigned(videoFormat.value(QStringLiteral("width")), 4096, &width)
        || !canonicalUnsigned(videoFormat.value(QStringLiteral("height")), 4096, &height)
        || !canonicalUnsigned(audioFormat.value(QStringLiteral("channels")), 8, &channels)
        || width == 0 || height == 0 || channels == 0) {
        return false;
    }
    const QJsonObject sampleRate = audioFormat.value(QStringLiteral("sample_rate")).toObject();
    const QJsonObject frameRate = videoFormat.value(QStringLiteral("frame_rate")).toObject();
    quint64 sampleRateValue = 0;
    quint64 sampleDenominator = 0;
    quint64 frameDenominator = 0;
    qint64 sampleNumerator = 0;
    qint64 frameSignedNumerator = 0;
    if (!rationalValue(sampleRate, &sampleNumerator, &sampleDenominator)
        || sampleNumerator < 8000 || sampleNumerator > 192000 || sampleDenominator != 1
        || !rationalValue(frameRate, &frameSignedNumerator, &frameDenominator)
        || frameSignedNumerator <= 0 || frameSignedNumerator > 120000 || frameDenominator > 10000) {
        return false;
    }
    sampleRateValue = static_cast<quint64>(sampleNumerator);
    const quint64 bytes = width * height * 3;
    if (bytes == 0 || bytes > static_cast<quint64>(std::numeric_limits<qsizetype>::max())
        || expectedVideoBytes % bytes != 0 || expectedAudioBytes % (channels * 2) != 0) return false;
    m_width = static_cast<int>(width);
    m_height = static_cast<int>(height);
    m_frameBytes = static_cast<qsizetype>(bytes);

    if (m_enableAudioOutput) {
        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull()) return true;
        QAudioFormat format;
        format.setSampleRate(static_cast<int>(sampleRateValue));
        format.setChannelCount(static_cast<int>(channels));
        format.setSampleFormat(QAudioFormat::Int16);
        if (device.isFormatSupported(format)) {
            m_audioSink = new QAudioSink(device, format, this);
            m_audioSink->setBufferSize(256 * 1024);
            startAudioDevice();
        }
    }
    return true;
}

bool PreviewSessionClient::handleEventLine(const QByteArray &line) {
    QJsonObject object;
    QString error;
    if (!ContractClient::parseStrictObject(line, &object, &error)) {
        failProtocol(error);
        return false;
    }
    const QString schema = object.value(QStringLiteral("schema")).toString();
    if (schema == QStringLiteral("synapse.video.preview-open-result/v1")) {
        if (m_opened || !exactKeys(object, {"schema", "request_id", "sequence", "provider", "session_id",
                                             "project_preimage", "accepted_range", "endpoints", "deadline"})) {
            failProtocol(tr("The preview open result violates the exact-major contract."));
            return false;
        }
        quint64 sequence = 0;
        QString request;
        QString session;
        const QJsonObject preimage = object.value(QStringLiteral("project_preimage")).toObject();
        const QJsonObject deadline = object.value(QStringLiteral("deadline")).toObject();
        quint64 wallTime = 0;
        if (!canonicalUnsigned(object.value(QStringLiteral("sequence")), 1, &sequence) || sequence != 1
            || !canonicalId(object.value(QStringLiteral("request_id")), &request)
            || !canonicalId(object.value(QStringLiteral("session_id")), &session)
            || !providerValue(object.value(QStringLiteral("provider")))
            || !projectPreimageValue(object.value(QStringLiteral("project_preimage")))
            || preimage.value(QStringLiteral("revision_id")).toString() != m_expectedRevisionId
            || !rangeValue(object.value(QStringLiteral("accepted_range")))
            || !exactKeys(deadline, {"wall_time_seconds"})
            || !canonicalUnsigned(deadline.value(QStringLiteral("wall_time_seconds")), 300, &wallTime)
            || wallTime == 0
            || !configureEndpoints(object)) {
            failProtocol(tr("The preview open result is not correlated to the requested revision."));
            return false;
        }
        m_requestId = request;
        m_sessionId = session;
        m_providerIdentity = object.value(QStringLiteral("provider")).toObject();
        m_projectPreimage = preimage;
        if (m_providerIdentity.isEmpty() || m_providerIdentity != m_expectedProviderIdentity
            || m_projectPreimage.isEmpty()) {
            failProtocol(tr("The preview open result does not match the pinned provider or project identity."));
            return false;
        }
        m_eventSequence = sequence;
        m_opened = true;
        emit sessionOpened(object);
        return true;
    }
    if (!m_opened) {
        failProtocol(tr("The preview provider emitted an event before the open result."));
        return false;
    }
    if (schema == QStringLiteral("synapse.video.preview-event/v1")) {
        if (!exactKeys(object, {"schema", "request_id", "session_id", "sequence", "event_kind",
                                "state", "position", "details"})) {
            failProtocol(tr("A preview state event violates the exact-major contract."));
            return false;
        }
        QString reason;
        const QString eventKind = object.value(QStringLiteral("event_kind")).toString();
        const QString state = object.value(QStringLiteral("state")).toString();
        const QJsonObject details = object.value(QStringLiteral("details")).toObject();
        const QSet<QString> eventKinds{
            QStringLiteral("state"), QStringLiteral("position"),
            QStringLiteral("end"), QStringLiteral("underrun"),
        };
        const QSet<QString> states{
            QStringLiteral("ready"), QStringLiteral("playing"), QStringLiteral("paused"),
            QStringLiteral("ended"), QStringLiteral("closing"), QStringLiteral("cancelled"),
        };
        if (object.value(QStringLiteral("request_id")).toString() != m_requestId
            || object.value(QStringLiteral("session_id")).toString() != m_sessionId
            || !eventKinds.contains(eventKind) || !states.contains(state)
            || !pointValue(object.value(QStringLiteral("position")))
            || !exactKeys(details, {"reason"})
            || !canonicalId(details.value(QStringLiteral("reason")), &reason)) {
            failProtocol(tr("A preview state event has invalid identity, state or position."));
            return false;
        }
    } else if (schema == QStringLiteral("synapse.video.cancel-ack/v1")) {
        QString cancelId;
        if (!exactKeys(object, {"schema", "request_id", "cancel_id", "sequence", "commit_phase"})
            || object.value(QStringLiteral("request_id")).toString() != m_requestId
            || !canonicalId(object.value(QStringLiteral("cancel_id")), &cancelId)
            || object.value(QStringLiteral("commit_phase")).toString() != QStringLiteral("read-only-session")) {
            failProtocol(tr("A preview cancellation acknowledgement is malformed."));
            return false;
        }
    } else {
        failProtocol(tr("The preview provider emitted an unexpected exact-major schema."));
        return false;
    }
    quint64 sequence = 0;
    if (!canonicalUnsigned(object.value(QStringLiteral("sequence")), std::numeric_limits<quint64>::max(), &sequence)
        || sequence != m_eventSequence + 1) {
        failProtocol(tr("Preview event sequence is not monotonic."));
        return false;
    }
    m_eventSequence = sequence;
    if (schema == QStringLiteral("synapse.video.preview-event/v1") && m_audioSink) {
        const QString state = object.value(QStringLiteral("state")).toString();
        const QString reason = object.value(QStringLiteral("details")).toObject()
            .value(QStringLiteral("reason")).toString();
        if (state == QStringLiteral("paused")) m_audioSink->suspend();
        else if (state == QStringLiteral("playing")) m_audioSink->resume();
        if (reason == QStringLiteral("seek")) {
            m_audioSink->reset();
            m_audioBuffer.clear();
            startAudioDevice();
        }
    }
    emit sessionEvent(object);
    return true;
}

void PreviewSessionClient::readEvents() {
    if (m_eventRead < 0) return;
    char buffer[16 * 1024];
    while (true) {
        const ssize_t count = ::read(m_eventRead, buffer, sizeof(buffer));
        if (count > 0) {
            m_eventBuffer.append(buffer, count);
            if (m_eventBuffer.size() > 2 * kMaxEventLine) {
                failProtocol(tr("The preview event stream exceeded its bounded buffer."));
                return;
            }
            while (true) {
                const qsizetype newline = m_eventBuffer.indexOf('\n');
                if (newline < 0) break;
                const QByteArray line = m_eventBuffer.left(newline);
                m_eventBuffer.remove(0, newline + 1);
                if (line.size() > kMaxEventLine || !handleEventLine(line)) return;
            }
            continue;
        }
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (count < 0 && errno == EINTR) continue;
        if (count == 0 && !m_eventBuffer.isEmpty()) {
            failProtocol(tr("The preview event stream ended with a partial record."));
        }
        break;
    }
}

void PreviewSessionClient::readVideo() {
    if (m_videoRead < 0) return;
    char buffer[64 * 1024];
    while (true) {
        const ssize_t count = ::read(m_videoRead, buffer, sizeof(buffer));
        if (count > 0) {
            m_videoBytes += static_cast<quint64>(count);
            if (m_videoBytes > m_maxVideoBytes || m_frameBytes <= 0) {
                failProtocol(tr("The preview video endpoint exceeded its negotiated bound."));
                return;
            }
            m_videoBuffer.append(buffer, count);
            while (m_videoBuffer.size() >= m_frameBytes) {
                QImage view(reinterpret_cast<const uchar *>(m_videoBuffer.constData()),
                            m_width, m_height, m_width * 3, QImage::Format_RGB888);
                emit frameReady(view.copy());
                m_videoBuffer.remove(0, m_frameBytes);
            }
            if (m_videoBuffer.size() >= m_frameBytes) {
                failProtocol(tr("The preview video frame buffer exceeded its bound."));
                return;
            }
            continue;
        }
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (count < 0 && errno == EINTR) continue;
        break;
    }
}

void PreviewSessionClient::flushAudio() {
    if (!m_audioDevice || m_audioBuffer.isEmpty()) return;
    while (!m_audioBuffer.isEmpty()) {
        const qint64 written = m_audioDevice->write(m_audioBuffer);
        if (written <= 0) break;
        m_audioBuffer.remove(0, written);
    }
}

void PreviewSessionClient::readAudio() {
    if (m_audioRead < 0) return;
    char buffer[64 * 1024];
    while (true) {
        const ssize_t count = ::read(m_audioRead, buffer, sizeof(buffer));
        if (count > 0) {
            m_audioBytes += static_cast<quint64>(count);
            if (m_audioBytes > m_maxAudioBytes) {
                failProtocol(tr("The preview audio endpoint exceeded its negotiated bound."));
                return;
            }
            if (m_audioDevice) {
                m_audioBuffer.append(buffer, count);
                if (m_audioBuffer.size() > kMaxAudioBuffer) {
                    failProtocol(tr("The preview audio buffer exceeded its bound."));
                    return;
                }
                flushAudio();
            }
            continue;
        }
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (count < 0 && errno == EINTR) continue;
        break;
    }
}

void PreviewSessionClient::readStandardOutput() {
    m_stdout += m_process.readAllStandardOutput();
    if (m_stdout.size() > kMaxTerminal) {
        m_overflow = true;
        failProtocol(tr("The preview terminal result exceeded its bound."));
    }
}

void PreviewSessionClient::readStandardError() {
    m_stderr += m_process.readAllStandardError();
    if (m_stderr.size() > kMaxStderr) {
        m_overflow = true;
        failProtocol(tr("The preview diagnostic stream exceeded its bound."));
    }
}

void PreviewSessionClient::processError(QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) {
        failProtocol(tr("The preview façade could not be started safely."));
    }
}

void PreviewSessionClient::processFinished(int exitCode, QProcess::ExitStatus status) {
    readEvents();
    readVideo();
    readAudio();
    readStandardOutput();
    readStandardError();
    stopAudio();
    closeDescriptors();
    if (m_failed) {
        if (!m_failureEmitted) {
            m_failureEmitted = true;
            emit failed(m_failureCode, m_failureMessage);
        }
        return;
    }
    if (m_overflow || status != QProcess::NormalExit || !m_eventBuffer.isEmpty()
        || !m_videoBuffer.isEmpty()) {
        failProtocol(tr("The preview process or endpoint streams did not terminate safely."));
        return;
    }
    QJsonObject document;
    QString code;
    QString message;
    bool reconcileOnly = false;
    if (!ContractClient::validateTerminal(
            m_stdout, QStringLiteral("synapse.video.preview-close-receipt/v1"),
            &document, &code, &message, &reconcileOnly)) {
        Q_UNUSED(reconcileOnly);
        m_failed = true;
        emit failed(code, message);
        return;
    }
    const QJsonObject summary = document.value(QStringLiteral("events_summary")).toObject();
    const QJsonObject scheduled = summary.value(QStringLiteral("scheduled_endpoint_bytes")).toObject();
    const QJsonObject maximum = summary.value(QStringLiteral("session_max_bytes")).toObject();
    quint64 lastSequence = 0;
    quint64 stateEvents = 0;
    quint64 positionEvents = 0;
    quint64 scheduledVideo = 0;
    quint64 scheduledAudio = 0;
    quint64 maximumVideo = 0;
    quint64 maximumAudio = 0;
    QString terminalReason;
    const QSet<QString> terminalStates{
        QStringLiteral("closed"), QStringLiteral("cancelled"), QStringLiteral("deadline"),
    };
    if (exitCode != 0 || !exactKeys(document, {"schema", "request_id", "provider", "session_id",
                                               "project_preimage", "terminal_state", "last_position",
                                               "events_summary", "receipt_id"})
        || document.value(QStringLiteral("request_id")).toString() != m_requestId
        || document.value(QStringLiteral("session_id")).toString() != m_sessionId
        || !providerValue(document.value(QStringLiteral("provider")))
        || document.value(QStringLiteral("provider")).toObject() != m_providerIdentity
        || !projectPreimageValue(document.value(QStringLiteral("project_preimage")))
        || document.value(QStringLiteral("project_preimage")).toObject() != m_projectPreimage
        || document.value(QStringLiteral("project_preimage")).toObject()
               .value(QStringLiteral("revision_id")).toString() != m_expectedRevisionId
        || !terminalStates.contains(document.value(QStringLiteral("terminal_state")).toString())
        || !pointValue(document.value(QStringLiteral("last_position")))
        || !canonicalHash(document.value(QStringLiteral("receipt_id")))
        || !exactKeys(summary, {"last_sequence", "state_events", "position_events",
                                "cancel_acknowledged", "scheduled_endpoint_bytes",
                                "session_max_bytes", "terminal_reason"})
        || !canonicalUnsigned(summary.value(QStringLiteral("last_sequence")),
                              std::numeric_limits<quint64>::max(), &lastSequence)
        || lastSequence != m_eventSequence
        || !canonicalUnsigned(summary.value(QStringLiteral("state_events")),
                              std::numeric_limits<quint64>::max(), &stateEvents)
        || !canonicalUnsigned(summary.value(QStringLiteral("position_events")),
                              std::numeric_limits<quint64>::max(), &positionEvents)
        || !summary.value(QStringLiteral("cancel_acknowledged")).isBool()
        || lastSequence != 1 + stateEvents + positionEvents
            + (summary.value(QStringLiteral("cancel_acknowledged")).toBool() ? 1 : 0)
        || (document.value(QStringLiteral("terminal_state")).toString() == QStringLiteral("cancelled"))
            != summary.value(QStringLiteral("cancel_acknowledged")).toBool()
        || !exactKeys(scheduled, {"video", "audio"})
        || !exactKeys(maximum, {"video", "audio"})
        || !canonicalUnsigned(scheduled.value(QStringLiteral("video")), m_maxVideoBytes, &scheduledVideo)
        || !canonicalUnsigned(scheduled.value(QStringLiteral("audio")), m_maxAudioBytes, &scheduledAudio)
        || !canonicalUnsigned(maximum.value(QStringLiteral("video")), m_maxVideoBytes, &maximumVideo)
        || !canonicalUnsigned(maximum.value(QStringLiteral("audio")), m_maxAudioBytes, &maximumAudio)
        || maximumVideo != m_maxVideoBytes || maximumAudio != m_maxAudioBytes
        || m_videoBytes > scheduledVideo || m_audioBytes > scheduledAudio
        || !canonicalId(summary.value(QStringLiteral("terminal_reason")), &terminalReason)) {
        failProtocol(tr("The preview close receipt is not correlated to the open session."));
        return;
    }
    m_opened = false;
    emit sessionClosed(document);
}

void PreviewSessionClient::failProtocol(const QString &message) {
    if (m_failed) return;
    m_failed = true;
    m_failureCode = QStringLiteral("provider.protocol-violation");
    m_failureMessage = message;
    if (active()) {
        m_process.kill();
        return;
    }
    stopAudio();
    closeDescriptors();
    m_failureEmitted = true;
    emit failed(m_failureCode, m_failureMessage);
}

void PreviewSessionClient::startAudioDevice() {
    if (!m_audioSink) return;
    m_audioDevice = m_audioSink->start();
    if (m_audioDevice) {
        connect(m_audioDevice, &QIODevice::bytesWritten, this,
                [this](qint64) { flushAudio(); });
    }
}

void PreviewSessionClient::stopAudio() {
    m_audioDevice = nullptr;
    if (m_audioSink) {
        m_audioSink->stop();
        delete m_audioSink;
        m_audioSink = nullptr;
    }
    m_audioBuffer.clear();
}

void PreviewSessionClient::closeDescriptors() {
    for (QSocketNotifier **notifier : {&m_eventNotifier, &m_videoNotifier, &m_audioNotifier}) {
        if (*notifier) {
            delete *notifier;
            *notifier = nullptr;
        }
    }
    for (int *fd : {&m_eventRead, &m_eventWriteChild,
                    &m_videoRead, &m_videoWriteChild, &m_audioRead, &m_audioWriteChild}) {
        closeFd(fd);
    }
}
