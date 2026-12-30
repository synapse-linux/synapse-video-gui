// SPDX-License-Identifier: MIT
#include "contract_client.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QSocketNotifier>
#include <QUuid>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace {
constexpr qsizetype kMaxStdout = 64 * 1024 * 1024;
constexpr qsizetype kMaxStderr = 1024 * 1024;
constexpr qsizetype kMaxEventBuffer = 4 * 1024 * 1024;
constexpr qsizetype kMaxEventLine = 65'536;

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

bool exactOrOptionalKeys(const QJsonObject &object,
                         std::initializer_list<const char *> required,
                         std::initializer_list<const char *> optional = {}) {
    QSet<QString> allowed;
    for (const char *key : required) {
        const QString name = QString::fromLatin1(key);
        if (!object.contains(name)) return false;
        allowed.insert(name);
    }
    for (const char *key : optional) allowed.insert(QString::fromLatin1(key));
    for (const QString &key : object.keys()) {
        if (!allowed.contains(key)) return false;
    }
    return true;
}

bool canonicalUnsigned(const QJsonValue &value, quint64 *result) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("(?:0|[1-9][0-9]*)")));
    const QString text = value.toString();
    if (!pattern.match(text).hasMatch()) return false;
    bool ok = false;
    const quint64 parsed = text.toULongLong(&ok);
    if (!ok) return false;
    *result = parsed;
    return true;
}

bool canonicalId(const QJsonValue &value, QString *result = nullptr) {
    if (!value.isString()) return false;
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9][A-Za-z0-9._:-]{0,127}")));
    const QString text = value.toString();
    if (!pattern.match(text).hasMatch()) return false;
    if (result) *result = text;
    return true;
}

class StrictJsonScanner final {
public:
    explicit StrictJsonScanner(const QByteArray &bytes) : m_bytes(bytes) {}

    bool accepts() {
        skipSpace();
        if (!value()) return false;
        skipSpace();
        return m_index == m_bytes.size();
    }

private:
    void skipSpace() {
        while (m_index < m_bytes.size()
               && (m_bytes[m_index] == ' ' || m_bytes[m_index] == '\n'
                   || m_bytes[m_index] == '\r' || m_bytes[m_index] == '\t')) {
            ++m_index;
        }
    }

    bool string(QString *decoded = nullptr) {
        if (m_index >= m_bytes.size() || m_bytes[m_index] != '"') return false;
        const qsizetype start = m_index++;
        bool escaped = false;
        while (m_index < m_bytes.size()) {
            const char current = m_bytes[m_index++];
            if (escaped) {
                escaped = false;
            } else if (current == '\\') {
                escaped = true;
            } else if (current == '"') {
                if (decoded) {
                    QJsonParseError error;
                    const QByteArray wrapped = QByteArrayLiteral("[")
                        + m_bytes.mid(start, m_index - start) + QByteArrayLiteral("]");
                    const QJsonDocument document = QJsonDocument::fromJson(wrapped, &error);
                    if (error.error != QJsonParseError::NoError || !document.isArray()
                        || document.array().size() != 1 || !document.array().at(0).isString()) {
                        return false;
                    }
                    *decoded = document.array().at(0).toString();
                }
                return true;
            } else if (static_cast<unsigned char>(current) < 0x20) {
                return false;
            }
        }
        return false;
    }

    bool object() {
        ++m_index;
        skipSpace();
        QSet<QString> keys;
        if (m_index < m_bytes.size() && m_bytes[m_index] == '}') {
            ++m_index;
            return true;
        }
        while (m_index < m_bytes.size()) {
            QString key;
            if (!string(&key) || keys.contains(key)) return false;
            keys.insert(key);
            skipSpace();
            if (m_index >= m_bytes.size() || m_bytes[m_index++] != ':') return false;
            skipSpace();
            if (!value()) return false;
            skipSpace();
            if (m_index < m_bytes.size() && m_bytes[m_index] == '}') {
                ++m_index;
                return true;
            }
            if (m_index >= m_bytes.size() || m_bytes[m_index++] != ',') return false;
            skipSpace();
        }
        return false;
    }

    bool array() {
        ++m_index;
        skipSpace();
        if (m_index < m_bytes.size() && m_bytes[m_index] == ']') {
            ++m_index;
            return true;
        }
        while (m_index < m_bytes.size()) {
            if (!value()) return false;
            skipSpace();
            if (m_index < m_bytes.size() && m_bytes[m_index] == ']') {
                ++m_index;
                return true;
            }
            if (m_index >= m_bytes.size() || m_bytes[m_index++] != ',') return false;
            skipSpace();
        }
        return false;
    }

    bool value() {
        skipSpace();
        if (m_index >= m_bytes.size()) return false;
        if (m_bytes[m_index] == '{') return object();
        if (m_bytes[m_index] == '[') return array();
        if (m_bytes[m_index] == '"') return string();
        const qsizetype start = m_index;
        while (m_index < m_bytes.size()
               && m_bytes[m_index] != ',' && m_bytes[m_index] != '}'
               && m_bytes[m_index] != ']' && m_bytes[m_index] != ' '
               && m_bytes[m_index] != '\n' && m_bytes[m_index] != '\r'
               && m_bytes[m_index] != '\t') {
            ++m_index;
        }
        return m_index > start;
    }

    const QByteArray &m_bytes;
    qsizetype m_index = 0;
};
}

ContractClient::ContractClient(QString facadePath, QObject *parent)
    : QObject(parent), m_facadePath(std::move(facadePath)) {
    connect(&m_process, &QProcess::started, this, &ContractClient::processStarted);
    connect(&m_process, &QProcess::errorOccurred, this, &ContractClient::processError);
    connect(&m_process, &QProcess::readyReadStandardOutput,
            this, &ContractClient::readStandardOutput);
    connect(&m_process, &QProcess::readyReadStandardError,
            this, &ContractClient::readStandardError);
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, &ContractClient::processFinished);
}

ContractClient::~ContractClient() {
    if (busy()) {
        m_process.kill();
        m_process.waitForFinished(2000);
    }
    closeDescriptors();
}

bool ContractClient::busy() const {
    return m_process.state() != QProcess::NotRunning;
}

QStringList ContractClient::lastArguments() const {
    return m_lastArguments;
}

bool ContractClient::invoke(const QStringList &arguments, const QString &expectedSchema) {
    const QFileInfo facade(m_facadePath);
    if (busy() || !facade.isAbsolute() || !facade.isFile() || facade.isSymLink()
        || !facade.isExecutable() || !expectedSchema.startsWith(QStringLiteral("synapse.video."))
        || !expectedSchema.endsWith(QStringLiteral("/v1"))) {
        return false;
    }
    closeDescriptors();
    m_stdout.clear();
    m_stderr.clear();
    m_eventBuffer.clear();
    m_requestId = QStringLiteral("request:gui:")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_cancelId.clear();
    m_eventSequence = 0;
    m_overflow = false;
    m_eventProtocolFailed = false;
    m_failureEmitted = false;
    m_expectedSchema = expectedSchema;
    if (!createPipe(&m_eventRead, &m_eventWriteChild)
        || !createPipe(&m_controlReadChild, &m_controlWrite)) {
        closeDescriptors();
        return false;
    }
    m_eventNotifier = new QSocketNotifier(m_eventRead, QSocketNotifier::Read, this);
    connect(m_eventNotifier, &QSocketNotifier::activated, this, &ContractClient::readEvents);
    QStringList actual = arguments;
    actual << QStringLiteral("--request-id") << m_requestId
           << QStringLiteral("--events-fd") << QString::number(m_eventWriteChild)
           << QStringLiteral("--control-fd") << QString::number(m_controlReadChild);
    m_lastArguments = actual;
    const int eventFd = m_eventWriteChild;
    const int controlFd = m_controlReadChild;
    m_process.setChildProcessModifier([this, eventFd, controlFd]() {
        for (int fd : {eventFd, controlFd}) {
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
    m_process.start(QIODevice::ReadOnly);
    return true;
}

bool ContractClient::requestCancel() {
    if (!busy() || m_controlWrite < 0 || !m_cancelId.isEmpty()) return false;
    m_cancelId = QStringLiteral("cancel:gui:")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject document{
        {QStringLiteral("schema"), QStringLiteral("synapse.video.cancel/v1")},
        {QStringLiteral("request_id"), m_requestId},
        {QStringLiteral("cancel_id"), m_cancelId},
        {QStringLiteral("reason"), QStringLiteral("user-request")},
    };
    const QByteArray bytes = QJsonDocument(document).toJson(QJsonDocument::Compact) + '\n';
    const ssize_t written = ::write(m_controlWrite, bytes.constData(), static_cast<size_t>(bytes.size()));
    if (written != static_cast<ssize_t>(bytes.size())) {
        failProtocol(tr("The cancellation channel could not accept one bounded record."));
        return false;
    }
    return true;
}

void ContractClient::cancelBeforeCommit() {
    (void)requestCancel();
}

void ContractClient::processStarted() {
    closeFd(&m_eventWriteChild);
    closeFd(&m_controlReadChild);
}

void ContractClient::processError(QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart && !m_failureEmitted) {
        closeDescriptors();
        m_failureEmitted = true;
        emit failed(QStringLiteral("provider.protocol-violation"),
                    tr("The provider process could not be started safely."), false);
    }
}

void ContractClient::closeDescriptors() {
    if (m_eventNotifier) {
        m_eventNotifier->setEnabled(false);
        delete m_eventNotifier;
        m_eventNotifier = nullptr;
    }
    closeFd(&m_eventRead);
    closeFd(&m_eventWriteChild);
    closeFd(&m_controlReadChild);
    closeFd(&m_controlWrite);
}

void ContractClient::failProtocol(const QString &message) {
    if (m_eventProtocolFailed) return;
    m_eventProtocolFailed = true;
    if (busy()) m_process.kill();
    if (!m_failureEmitted) {
        m_failureEmitted = true;
        emit failed(QStringLiteral("provider.protocol-violation"), message, true);
    }
}

bool ContractClient::acceptEventLine(const QByteArray &line) {
    if (line.isEmpty() || line.size() > kMaxEventLine) return false;
    QJsonObject object;
    QString error;
    if (!parseStrictObject(line, &object, &error)) return false;
    const QString schema = object.value(QStringLiteral("schema")).toString();
    quint64 sequence = 0;
    if (!canonicalUnsigned(object.value(QStringLiteral("sequence")), &sequence)
        || sequence != m_eventSequence + 1
        || object.value(QStringLiteral("request_id")).toString() != m_requestId) {
        return false;
    }
    if (schema == QStringLiteral("synapse.video.progress/v1")) {
        if (!exactOrOptionalKeys(
                object, {"schema", "request_id", "sequence", "event_kind", "phase"},
                {"completed_units", "total_units", "warning"})
            || !canonicalId(object.value(QStringLiteral("phase")))) {
            return false;
        }
        const QString kind = object.value(QStringLiteral("event_kind")).toString();
        if (kind != QStringLiteral("phase") && kind != QStringLiteral("progress")
            && kind != QStringLiteral("warning") && kind != QStringLiteral("heartbeat")) {
            return false;
        }
        quint64 completed = 0;
        quint64 total = 0;
        if (object.contains(QStringLiteral("completed_units"))
            && !canonicalUnsigned(object.value(QStringLiteral("completed_units")), &completed)) {
            return false;
        }
        if (object.contains(QStringLiteral("total_units"))
            && !canonicalUnsigned(object.value(QStringLiteral("total_units")), &total)) {
            return false;
        }
        if (object.contains(QStringLiteral("completed_units"))
            && object.contains(QStringLiteral("total_units")) && completed > total) {
            return false;
        }
        if (object.contains(QStringLiteral("warning"))
            && !canonicalId(object.value(QStringLiteral("warning")))) {
            return false;
        }
        m_eventSequence = sequence;
        emit progressEvent(object);
        return true;
    }
    if (schema == QStringLiteral("synapse.video.cancel-ack/v1")) {
        QString cancelId;
        if (!exactOrOptionalKeys(
                object, {"schema", "request_id", "cancel_id", "sequence", "commit_phase"})
            || !canonicalId(object.value(QStringLiteral("cancel_id")), &cancelId)
            || cancelId != m_cancelId
            || !canonicalId(object.value(QStringLiteral("commit_phase")))) {
            return false;
        }
        m_eventSequence = sequence;
        emit cancellationAcknowledged(object);
        return true;
    }
    return false;
}

void ContractClient::readEvents() {
    if (m_eventRead < 0 || m_eventProtocolFailed) return;
    char buffer[16 * 1024];
    while (true) {
        const ssize_t count = ::read(m_eventRead, buffer, sizeof(buffer));
        if (count > 0) {
            m_eventBuffer.append(buffer, static_cast<qsizetype>(count));
            if (m_eventBuffer.size() > kMaxEventBuffer) {
                failProtocol(tr("The provider event stream exceeded its bounded buffer."));
                return;
            }
            while (true) {
                const qsizetype newline = m_eventBuffer.indexOf('\n');
                if (newline < 0) break;
                const QByteArray line = m_eventBuffer.left(newline);
                m_eventBuffer.remove(0, newline + 1);
                if (!acceptEventLine(line)) {
                    failProtocol(tr("The provider event stream violated its exact-major contract."));
                    return;
                }
            }
            continue;
        }
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (count == 0 && m_eventNotifier) m_eventNotifier->setEnabled(false);
        break;
    }
}

void ContractClient::readStandardOutput() {
    m_stdout += m_process.readAllStandardOutput();
    if (m_stdout.size() > kMaxStdout) {
        m_overflow = true;
        m_process.kill();
    }
}

void ContractClient::readStandardError() {
    m_stderr += m_process.readAllStandardError();
    if (m_stderr.size() > kMaxStderr) {
        m_overflow = true;
        m_process.kill();
    }
}

bool ContractClient::parseStrictObject(const QByteArray &bytes, QJsonObject *document,
                                       QString *errorMessage) {
    StrictJsonScanner scanner(bytes);
    if (!scanner.accepts()) {
        *errorMessage = tr("The provider returned malformed JSON or duplicate object members.");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument parsed = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !parsed.isObject()) {
        *errorMessage = tr("The provider did not return one valid JSON object.");
        return false;
    }
    *document = parsed.object();
    return true;
}

bool ContractClient::validateTerminal(const QByteArray &bytes, const QString &expectedSchema,
                                      QJsonObject *document, QString *errorCode,
                                      QString *errorMessage, bool *reconcileOnly) {
    QJsonObject object;
    if (!parseStrictObject(bytes, &object, errorMessage)) {
        *errorCode = QStringLiteral("provider.protocol-violation");
        *reconcileOnly = true;
        return false;
    }
    const QString schema = object.value(QStringLiteral("schema")).toString();
    if (schema == QStringLiteral("synapse.video.error/v1")) {
        *errorCode = object.value(QStringLiteral("code")).toString(QStringLiteral("provider.protocol-violation"));
        *errorMessage = object.value(QStringLiteral("message")).toString(tr("The provider failed."));
        const QJsonArray details = object.value(QStringLiteral("details")).toArray();
        for (const QJsonValue &item : details) {
            const QJsonObject detail = item.toObject();
            QString rule;
            if (detail.value(QStringLiteral("kind")).toString()
                    == QStringLiteral("release-media-rule")
                && canonicalId(detail.value(QStringLiteral("value")), &rule)) {
                *errorMessage += tr(" Release media rule: %1").arg(rule);
                break;
            }
        }
        *reconcileOnly = object.value(QStringLiteral("retry")).toString() == QStringLiteral("reconcile-only")
            || object.value(QStringLiteral("commit_state")).toString() == QStringLiteral("ambiguous");
        *document = object;
        return false;
    }
    if (schema != expectedSchema) {
        *errorCode = QStringLiteral("contract.major-unsupported");
        *errorMessage = tr("The provider returned an unexpected exact-major contract.");
        *reconcileOnly = true;
        return false;
    }
    *document = object;
    return true;
}

void ContractClient::processFinished(int exitCode, QProcess::ExitStatus status) {
    readStandardOutput();
    readStandardError();
    readEvents();
    const bool incompleteEvent = !m_eventBuffer.trimmed().isEmpty();
    closeDescriptors();
    if (m_failureEmitted) return;
    if (incompleteEvent) {
        m_failureEmitted = true;
        emit failed(QStringLiteral("provider.protocol-violation"),
                    tr("The provider event stream ended with an incomplete record."), true);
        return;
    }
    if (m_overflow || status != QProcess::NormalExit) {
        m_failureEmitted = true;
        emit failed(QStringLiteral("provider.protocol-violation"),
                    tr("The provider process did not terminate safely."), true);
        return;
    }
    QJsonObject document;
    QString code;
    QString message;
    bool reconcileOnly = false;
    if (!validateTerminal(m_stdout, m_expectedSchema, &document, &code, &message,
                          &reconcileOnly)) {
        m_failureEmitted = true;
        emit failed(code, message, reconcileOnly);
        return;
    }
    if (exitCode != 0) {
        m_failureEmitted = true;
        emit failed(QStringLiteral("provider.protocol-violation"),
                    tr("The provider exit status disagrees with its terminal document."), true);
        return;
    }
    emit completed(document);
}
