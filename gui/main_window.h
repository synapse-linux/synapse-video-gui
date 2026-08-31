#pragma once

#include <QJsonObject>
#include <QMainWindow>
#include <QTemporaryDir>

#include "contract_client.h"
#include "preview_session_client.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTextEdit;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &facadePath, QWidget *parent = nullptr);
    bool smokeReady() const;

private slots:
    void initializeProject();
    void planSilenceCut();
    void applyTimeline();
    void openPreview();
    void playPreview();
    void pausePreview();
    void seekPreview();
    void closePreview();
    void cancelPreview();
    void planDelivery();
    void applyDelivery();
    void reconcileLastWrite();
    void operationCompleted(const QJsonObject &document);
    void operationFailed(const QString &code, const QString &message, bool reconcileOnly);
    void previewOpened(const QJsonObject &document);
    void previewEvent(const QJsonObject &document);
    void previewFrame(const QImage &frame);
    void previewClosed(const QJsonObject &receipt);
    void previewFailed(const QString &code, const QString &message);

private:
    enum class Pending { None, Initialize, Plan, Apply, DeliveryPlan, DeliveryApply, Reconcile };
    enum class WriteKind { None, Timeline, Delivery };

    QStringList lockArguments() const;
    bool requiredInputs(QString *message) const;
    void setBusy(bool busy, const QString &status);
    void showDocumentSummary(const QJsonObject &document);

    ContractClient m_client;
    PreviewSessionClient m_previewClient;
    QTemporaryDir m_session;
    Pending m_pending = Pending::None;
    WriteKind m_lastWrite = WriteKind::None;

    QLineEdit *m_source = nullptr;
    QLineEdit *m_project = nullptr;
    QLineEdit *m_lock = nullptr;
    QLineEdit *m_projectId = nullptr;
    QLineEdit *m_threshold = nullptr;
    QLineEdit *m_minimum = nullptr;
    QLineEdit *m_paddingBefore = nullptr;
    QLineEdit *m_paddingAfter = nullptr;
    QLineEdit *m_crossfade = nullptr;
    QLineEdit *m_previewStart = nullptr;
    QLineEdit *m_previewEnd = nullptr;
    QLineEdit *m_previewSeek = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_previewSurface = nullptr;
    QTextEdit *m_planView = nullptr;
    QPushButton *m_initButton = nullptr;
    QPushButton *m_planButton = nullptr;
    QPushButton *m_applyButton = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_previewPlayButton = nullptr;
    QPushButton *m_previewPauseButton = nullptr;
    QPushButton *m_previewSeekButton = nullptr;
    QPushButton *m_previewCloseButton = nullptr;
    QPushButton *m_previewCancelButton = nullptr;
    QPushButton *m_deliveryPlanButton = nullptr;
    QPushButton *m_exportButton = nullptr;
    QPushButton *m_reconcileButton = nullptr;

    QString m_timelinePlanPath;
    QString m_timelinePlanId;
    QString m_timelinePreimage;
    QString m_timelineApplyId;
    QString m_revisionId;
    QString m_deliveryPlanPath;
    QString m_deliveryPlanId;
    QString m_deliveryApplyId;
    QString m_deliveryPreimage;
    QString m_outputDirectory;
    QString m_outputName;
};
