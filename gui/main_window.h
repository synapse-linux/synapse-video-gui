// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonObject>
#include <QMainWindow>
#include <QTemporaryDir>

#include "contract_client.h"
#include "cut_review_model.h"
#include "preview_session_client.h"
#include "timeline_overview_widget.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTableView;
class QTextEdit;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &facadePath, QWidget *parent = nullptr);
    bool smokeReady() const;

private slots:
    void browseSource();
    void browseProject();
    void initializeProject();
    void loadTimelineOverview();
    void planSilenceCut();
    void replanSelection();
    void applyTimeline();
    void openPreview();
    void previewSelectedProposal();
    void playPreview();
    void pausePreview();
    void seekPreview();
    void closePreview();
    void cancelPreview();
    void planDelivery();
    void applyDelivery();
    void reconcileLastWrite();
    void cancelOperation();
    void reviewSelectionChanged();
    void mediaProfileChanged();
    void lossConsentChanged(Qt::CheckState state);
    void operationCompleted(const QJsonObject &document);
    void operationFailed(const QString &code, const QString &message, bool reconcileOnly);
    void operationProgress(const QJsonObject &document);
    void operationCancelAcknowledged(const QJsonObject &document);
    void previewOpened(const QJsonObject &document);
    void previewEvent(const QJsonObject &document);
    void previewFrame(const QImage &frame);
    void previewClosed(const QJsonObject &receipt);
    void previewFailed(const QString &code, const QString &message);

private:
    enum class Pending { None, ReleaseInspect, Initialize, Overview, Plan, Replan, Apply, DeliveryPlan, DeliveryApply, Reconcile };
    enum class WriteKind { None, Timeline, Delivery };

    QStringList lockArguments() const;
    bool requiredInputs(QString *message) const;
    bool releaseProfileSelected() const;
    void invokeProjectInitialization();
    bool acceptReleaseInspection(const QJsonObject &document, QString *message);
    bool acceptReleaseProjectReceipt(const QJsonObject &document, QString *message) const;
    bool acceptProjectSourcePreimage(const QJsonObject &document, QString *message);
    bool acceptDeliveryPlan(const QJsonObject &document, QString *message);
    bool acceptReleaseDeliveryReceipt(const QJsonObject &document, QString *message) const;
    void resetDeliveryConsent();
    void setBusy(bool busy, const QString &status);
    void showDocumentSummary(const QJsonObject &document);
    bool startPreview(const QJsonObject &range);
    static QString rationalText(const QJsonObject &value);

    ContractClient m_client;
    CutReviewModel m_reviewModel;
    PreviewSessionClient m_previewClient;
    QTemporaryDir m_session;
    Pending m_pending = Pending::None;
    WriteKind m_lastWrite = WriteKind::None;

    QLineEdit *m_source = nullptr;
    QLineEdit *m_project = nullptr;
    QLineEdit *m_lock = nullptr;
    QLineEdit *m_projectId = nullptr;
    QComboBox *m_mediaProfile = nullptr;
    QLineEdit *m_threshold = nullptr;
    QLineEdit *m_minimum = nullptr;
    QLineEdit *m_paddingBefore = nullptr;
    QLineEdit *m_paddingAfter = nullptr;
    QLineEdit *m_crossfade = nullptr;
    QLineEdit *m_previewSeek = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_profileStatus = nullptr;
    QLabel *m_featureLossSummary = nullptr;
    QLabel *m_previewSurface = nullptr;
    QCheckBox *m_lossConsent = nullptr;
    QProgressBar *m_progress = nullptr;
    QTableView *m_reviewTable = nullptr;
    TimelineOverviewWidget *m_timelineOverview = nullptr;
    QTextEdit *m_planView = nullptr;
    QPushButton *m_sourceBrowseButton = nullptr;
    QPushButton *m_projectBrowseButton = nullptr;
    QPushButton *m_initButton = nullptr;
    QPushButton *m_overviewButton = nullptr;
    QPushButton *m_planButton = nullptr;
    QPushButton *m_replanButton = nullptr;
    QPushButton *m_applyButton = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_previewProposalButton = nullptr;
    QPushButton *m_previewPlayButton = nullptr;
    QPushButton *m_previewPauseButton = nullptr;
    QPushButton *m_previewSeekButton = nullptr;
    QPushButton *m_previewCloseButton = nullptr;
    QPushButton *m_previewCancelButton = nullptr;
    QPushButton *m_deliveryPlanButton = nullptr;
    QPushButton *m_exportButton = nullptr;
    QPushButton *m_reconcileButton = nullptr;
    QPushButton *m_cancelOperationButton = nullptr;

    QString m_analysisPlanPath;
    QString m_reviewIntentPath;
    QString m_timelinePlanPath;
    QString m_timelinePlanId;
    QString m_timelinePreimage;
    QString m_timelineApplyId;
    QString m_revisionId;
    QString m_contentId;
    QString m_deliveryPlanPath;
    QString m_deliveryPlanId;
    QString m_deliveryApplyId;
    QString m_deliveryPreimage;
    QString m_outputDirectory;
    QString m_outputName;
    QString m_releaseProfileId;
    QString m_releaseProfileRevisionId;
    QString m_releaseCombinationId;
    QJsonObject m_releaseSourcePreimage;
    QJsonObject m_sourcePreimage;
    QString m_deliveryFeatureLossText;
    QString m_lossConsentPlanId;
    bool m_releaseProfileQualified = false;
    bool m_deliveryPlanAccepted = false;
    bool m_timelineCommitted = false;
    bool m_timelineApplyRetired = false;
    bool m_reconcileAvailable = false;
};
