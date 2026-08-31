#include "contract_client.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QProcessEnvironment>
#include <QSet>

namespace {
constexpr qsizetype kMaxStdout = 64 * 1024 * 1024;
constexpr qsizetype kMaxStderr = 1024 * 1024;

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
    connect(&m_process, &QProcess::readyReadStandardOutput,
            this, &ContractClient::readStandardOutput);
    connect(&m_process, &QProcess::readyReadStandardError,
            this, &ContractClient::readStandardError);
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, &ContractClient::processFinished);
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
    m_stdout.clear();
    m_stderr.clear();
    m_overflow = false;
    m_expectedSchema = expectedSchema;
    m_lastArguments = arguments;
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("HOME"), QStringLiteral("/nonexistent"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
    environment.insert(QStringLiteral("TZ"), QStringLiteral("UTC"));
    m_process.setProcessEnvironment(environment);
    m_process.setProgram(m_facadePath);
    m_process.setArguments(arguments);
    m_process.setWorkingDirectory(QStringLiteral("/"));
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    m_process.start(QIODevice::ReadOnly);
    return true;
}

void ContractClient::cancelBeforeCommit() {
    if (busy()) {
        m_process.terminate();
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
    if (m_overflow || status != QProcess::NormalExit) {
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
        emit failed(code, message, reconcileOnly);
        return;
    }
    if (exitCode != 0) {
        emit failed(QStringLiteral("provider.protocol-violation"),
                    tr("The provider exit status disagrees with its terminal document."), true);
        return;
    }
    emit completed(document);
}
