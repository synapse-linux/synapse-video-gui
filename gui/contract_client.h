#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStringList>

class ContractClient final : public QObject {
    Q_OBJECT
public:
    explicit ContractClient(QString facadePath, QObject *parent = nullptr);

    bool busy() const;
    QStringList lastArguments() const;
    bool invoke(const QStringList &arguments, const QString &expectedSchema);
    void cancelBeforeCommit();

    static bool parseStrictObject(const QByteArray &bytes, QJsonObject *document,
                                  QString *errorMessage);
    static bool validateTerminal(const QByteArray &bytes, const QString &expectedSchema,
                                 QJsonObject *document, QString *errorCode,
                                 QString *errorMessage, bool *reconcileOnly);

signals:
    void completed(const QJsonObject &document);
    void failed(const QString &code, const QString &message, bool reconcileOnly);

private slots:
    void readStandardOutput();
    void readStandardError();
    void processFinished(int exitCode, QProcess::ExitStatus status);

private:
    QString m_facadePath;
    QString m_expectedSchema;
    QStringList m_lastArguments;
    QProcess m_process;
    QByteArray m_stdout;
    QByteArray m_stderr;
    bool m_overflow = false;
};
