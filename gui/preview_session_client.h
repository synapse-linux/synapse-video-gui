// SPDX-License-Identifier: MIT
#pragma once

#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStringList>

class QAudioSink;
class QIODevice;
class QSocketNotifier;

class PreviewSessionClient final : public QObject {
    Q_OBJECT
public:
    explicit PreviewSessionClient(QString facadePath, bool enableAudioOutput = true,
                                  QObject *parent = nullptr);
    ~PreviewSessionClient() override;

    bool active() const;
    bool opened() const;
    QStringList lastArguments() const;
    bool openSession(const QStringList &arguments, const QString &expectedRevisionId);
    bool play();
    bool pause();
    bool seek(const QString &numerator, const QString &denominator);
    bool closeSession();
    bool cancel();

signals:
    void sessionOpened(const QJsonObject &document);
    void sessionEvent(const QJsonObject &document);
    void frameReady(const QImage &frame);
    void sessionClosed(const QJsonObject &receipt);
    void failed(const QString &code, const QString &message);

private slots:
    void processStarted();
    void processError(QProcess::ProcessError error);
    void processFinished(int exitCode, QProcess::ExitStatus status);
    void readEvents();
    void readVideo();
    void readAudio();
    void readStandardOutput();
    void readStandardError();

private:
    bool sendControl(const QString &action, const QJsonObject &extra = {});
    bool handleEventLine(const QByteArray &line);
    bool configureEndpoints(const QJsonObject &openResult);
    bool loadExpectedProvider(const QStringList &arguments);
    void failProtocol(const QString &message);
    void closeDescriptors();
    void resetSession();
    void stopAudio();
    void startAudioDevice();
    void flushAudio();

    QString m_facadePath;
    QString m_expectedRevisionId;
    QString m_requestId;
    QString m_sessionId;
    QString m_failureCode;
    QString m_failureMessage;
    QStringList m_lastArguments;
    QJsonObject m_providerIdentity;
    QJsonObject m_expectedProviderIdentity;
    QJsonObject m_projectPreimage;
    QProcess m_process;
    QByteArray m_stdout;
    QByteArray m_stderr;
    QByteArray m_eventBuffer;
    QByteArray m_videoBuffer;
    QByteArray m_audioBuffer;
    QSocketNotifier *m_eventNotifier = nullptr;
    QSocketNotifier *m_videoNotifier = nullptr;
    QSocketNotifier *m_audioNotifier = nullptr;
    QAudioSink *m_audioSink = nullptr;
    QIODevice *m_audioDevice = nullptr;
    int m_eventRead = -1;
    int m_eventWriteChild = -1;
    int m_videoRead = -1;
    int m_videoWriteChild = -1;
    int m_audioRead = -1;
    int m_audioWriteChild = -1;
    quint64 m_eventSequence = 0;
    quint64 m_controlSequence = 0;
    quint64 m_videoBytes = 0;
    quint64 m_audioBytes = 0;
    quint64 m_maxVideoBytes = 0;
    quint64 m_maxAudioBytes = 0;
    qsizetype m_frameBytes = 0;
    int m_width = 0;
    int m_height = 0;
    bool m_opened = false;
    bool m_closeRequested = false;
    bool m_failed = false;
    bool m_failureEmitted = false;
    bool m_overflow = false;
    bool m_enableAudioOutput = true;
};
