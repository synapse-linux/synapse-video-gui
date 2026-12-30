// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStringList>

class QSocketNotifier;

class ContractClient final : public QObject {
    Q_OBJECT
public:
    explicit ContractClient(QString facadePath, QObject *parent = nullptr);
    ~ContractClient() override;

    bool busy() const;
    QStringList lastArguments() const;
    bool invoke(const QStringList &arguments, const QString &expectedSchema);
    bool requestCancel();
    void cancelBeforeCommit();

    static bool parseStrictObject(const QByteArray &bytes, QJsonObject *document,
                                  QString *errorMessage);
    static bool validateTerminal(const QByteArray &bytes, const QString &expectedSchema,
                                 QJsonObject *document, QString *errorCode,
                                 QString *errorMessage, bool *reconcileOnly);

signals:
    void completed(const QJsonObject &document);
    void failed(const QString &code, const QString &message, bool reconcileOnly);
    void progressEvent(const QJsonObject &document);
    void cancellationAcknowledged(const QJsonObject &document);

private slots:
    void processStarted();
    void processError(QProcess::ProcessError error);
    void readEvents();
    void readStandardOutput();
    void readStandardError();
    void processFinished(int exitCode, QProcess::ExitStatus status);

private:
    void closeDescriptors();
    bool acceptEventLine(const QByteArray &line);
    void failProtocol(const QString &message);

    QString m_facadePath;
    QString m_expectedSchema;
    QStringList m_lastArguments;
    QProcess m_process;
    QByteArray m_stdout;
    QByteArray m_stderr;
    QByteArray m_eventBuffer;
    QString m_requestId;
    QString m_cancelId;
    quint64 m_eventSequence = 0;
    int m_eventRead = -1;
    int m_eventWriteChild = -1;
    int m_controlReadChild = -1;
    int m_controlWrite = -1;
    QSocketNotifier *m_eventNotifier = nullptr;
    bool m_overflow = false;
    bool m_eventProtocolFailed = false;
    bool m_failureEmitted = false;
};
