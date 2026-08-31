#include "main_window.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSizePolicy>
#include <QTextEdit>
#include <QUuid>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(const QString &facadePath, QWidget *parent)
    : QMainWindow(parent), m_client(facadePath, this), m_previewClient(facadePath, true, this) {
    setWindowTitle(tr("Synapse Video — Silence Cut"));
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    auto *form = new QFormLayout;
    m_source = new QLineEdit;
    m_project = new QLineEdit;
    m_lock = new QLineEdit;
    m_projectId = new QLineEdit(QStringLiteral("project:video"));
    m_threshold = new QLineEdit(QStringLiteral("-50"));
    m_minimum = new QLineEdit(QStringLiteral("1/2"));
    m_paddingBefore = new QLineEdit(QStringLiteral("3/25"));
    m_paddingAfter = new QLineEdit(QStringLiteral("3/25"));
    m_crossfade = new QLineEdit(QStringLiteral("1/25"));
    m_previewStart = new QLineEdit;
    m_previewEnd = new QLineEdit;
    m_previewSeek = new QLineEdit(QStringLiteral("0/1"));
    m_previewStart->setPlaceholderText(tr("blank = programme start"));
    m_previewEnd->setPlaceholderText(tr("blank = programme end"));
    m_source->setObjectName(QStringLiteral("sourcePath"));
    m_project->setObjectName(QStringLiteral("projectRoot"));
    m_lock->setObjectName(QStringLiteral("providerLock"));
    form->addRow(tr("Local source"), m_source);
    form->addRow(tr("Private project root"), m_project);
    form->addRow(tr("Provider lock"), m_lock);
    form->addRow(tr("Project ID"), m_projectId);
    form->addRow(tr("Silence threshold (dB)"), m_threshold);
    form->addRow(tr("Minimum silence (NUM/DEN)"), m_minimum);
    form->addRow(tr("Padding before (NUM/DEN)"), m_paddingBefore);
    form->addRow(tr("Padding after (NUM/DEN)"), m_paddingAfter);
    form->addRow(tr("Crossfade (NUM/DEN)"), m_crossfade);
    form->addRow(tr("Preview start (NUM/DEN)"), m_previewStart);
    form->addRow(tr("Preview end (NUM/DEN)"), m_previewEnd);
    form->addRow(tr("Preview seek point (NUM/DEN)"), m_previewSeek);
    layout->addLayout(form);

    auto *buttons = new QHBoxLayout;
    m_initButton = new QPushButton(tr("Initialize project"));
    m_planButton = new QPushButton(tr("Analyze and plan"));
    m_applyButton = new QPushButton(tr("Authorize timeline apply"));
    m_previewButton = new QPushButton(tr("Open playback preview"));
    m_deliveryPlanButton = new QPushButton(tr("Plan new output"));
    m_exportButton = new QPushButton(tr("Authorize export"));
    m_reconcileButton = new QPushButton(tr("Reconcile last write"));
    for (auto *button : {m_initButton, m_planButton, m_applyButton, m_previewButton,
                         m_deliveryPlanButton, m_exportButton, m_reconcileButton}) {
        buttons->addWidget(button);
    }
    m_initButton->setObjectName(QStringLiteral("initializeProject"));
    m_planButton->setObjectName(QStringLiteral("planSilenceCut"));
    m_applyButton->setObjectName(QStringLiteral("applyTimeline"));
    m_previewButton->setObjectName(QStringLiteral("openPreview"));
    m_deliveryPlanButton->setObjectName(QStringLiteral("planDelivery"));
    m_exportButton->setObjectName(QStringLiteral("applyDelivery"));
    m_reconcileButton->setObjectName(QStringLiteral("reconcileWrite"));
    m_planButton->setEnabled(false);
    m_applyButton->setEnabled(false);
    m_previewButton->setEnabled(false);
    m_deliveryPlanButton->setEnabled(false);
    m_exportButton->setEnabled(false);
    m_reconcileButton->setEnabled(false);
    layout->addLayout(buttons);

    auto *previewControls = new QHBoxLayout;
    m_previewPlayButton = new QPushButton(tr("Play"));
    m_previewPauseButton = new QPushButton(tr("Pause"));
    m_previewSeekButton = new QPushButton(tr("Seek"));
    m_previewCloseButton = new QPushButton(tr("Close preview"));
    m_previewCancelButton = new QPushButton(tr("Cancel preview"));
    m_previewPlayButton->setObjectName(QStringLiteral("playPreview"));
    m_previewPauseButton->setObjectName(QStringLiteral("pausePreview"));
    m_previewSeekButton->setObjectName(QStringLiteral("seekPreview"));
    m_previewCloseButton->setObjectName(QStringLiteral("closePreview"));
    m_previewCancelButton->setObjectName(QStringLiteral("cancelPreview"));
    m_previewPlayButton->setEnabled(false);
    m_previewPauseButton->setEnabled(false);
    m_previewSeekButton->setEnabled(false);
    m_previewCloseButton->setEnabled(false);
    m_previewCancelButton->setEnabled(false);
    previewControls->addWidget(m_previewPlayButton);
    previewControls->addWidget(m_previewPauseButton);
    previewControls->addWidget(m_previewSeekButton);
    previewControls->addWidget(m_previewCloseButton);
    previewControls->addWidget(m_previewCancelButton);
    previewControls->addStretch(1);
    layout->addLayout(previewControls);

    m_previewSurface = new QLabel(tr("Preview is closed."));
    m_previewSurface->setObjectName(QStringLiteral("previewSurface"));
    m_previewSurface->setAlignment(Qt::AlignCenter);
    m_previewSurface->setMinimumSize(320, 180);
    m_previewSurface->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addWidget(m_previewSurface, 1);

    m_status = new QLabel(tr("Ready. No media operation has run."));
    m_status->setObjectName(QStringLiteral("statusLabel"));
    m_planView = new QTextEdit;
    m_planView->setObjectName(QStringLiteral("planView"));
    m_planView->setReadOnly(true);
    m_planView->setPlaceholderText(tr("The exact canonical plan and identities will appear here."));
    layout->addWidget(m_status);
    layout->addWidget(m_planView, 1);
    setCentralWidget(central);
    resize(1180, 640);

    connect(m_initButton, &QPushButton::clicked, this, &MainWindow::initializeProject);
    connect(m_planButton, &QPushButton::clicked, this, &MainWindow::planSilenceCut);
    connect(m_applyButton, &QPushButton::clicked, this, &MainWindow::applyTimeline);
    connect(m_previewButton, &QPushButton::clicked, this, &MainWindow::openPreview);
    connect(m_previewPlayButton, &QPushButton::clicked, this, &MainWindow::playPreview);
    connect(m_previewPauseButton, &QPushButton::clicked, this, &MainWindow::pausePreview);
    connect(m_previewSeekButton, &QPushButton::clicked, this, &MainWindow::seekPreview);
    connect(m_previewCloseButton, &QPushButton::clicked, this, &MainWindow::closePreview);
    connect(m_previewCancelButton, &QPushButton::clicked, this, &MainWindow::cancelPreview);
    connect(m_deliveryPlanButton, &QPushButton::clicked, this, &MainWindow::planDelivery);
    connect(m_exportButton, &QPushButton::clicked, this, &MainWindow::applyDelivery);
    connect(m_reconcileButton, &QPushButton::clicked, this, &MainWindow::reconcileLastWrite);
    connect(&m_client, &ContractClient::completed, this, &MainWindow::operationCompleted);
    connect(&m_client, &ContractClient::failed, this, &MainWindow::operationFailed);
    connect(&m_previewClient, &PreviewSessionClient::sessionOpened, this, &MainWindow::previewOpened);
    connect(&m_previewClient, &PreviewSessionClient::sessionEvent, this, &MainWindow::previewEvent);
    connect(&m_previewClient, &PreviewSessionClient::frameReady, this, &MainWindow::previewFrame);
    connect(&m_previewClient, &PreviewSessionClient::sessionClosed, this, &MainWindow::previewClosed);
    connect(&m_previewClient, &PreviewSessionClient::failed, this, &MainWindow::previewFailed);
}

bool MainWindow::smokeReady() const {
    return m_session.isValid() && m_source && m_planView && m_previewSurface && m_initButton
        && m_source->objectName() == QStringLiteral("sourcePath");
}

QStringList MainWindow::lockArguments() const {
    return {QStringLiteral("--provider-lock"), m_lock->text()};
}

bool MainWindow::requiredInputs(QString *message) const {
    if (m_source->text().isEmpty() || m_project->text().isEmpty() || m_lock->text().isEmpty()) {
        *message = tr("Source, project root and provider lock are required.");
        return false;
    }
    const QFileInfo lockInfo(m_lock->text());
    if (!QFileInfo(m_source->text()).isFile() || !lockInfo.isAbsolute()
        || !lockInfo.isFile() || lockInfo.isSymLink()) {
        *message = tr("Source must be a local file and provider lock must be an absolute non-symlink file.");
        return false;
    }
    return true;
}

void MainWindow::setBusy(bool busy, const QString &status) {
    m_status->setText(status);
    const bool locked = busy || m_previewClient.active();
    m_initButton->setEnabled(!locked);
    m_planButton->setEnabled(!locked && !m_revisionId.isEmpty());
    m_applyButton->setEnabled(!locked && !m_timelinePlanId.isEmpty());
    m_previewButton->setEnabled(!locked && !m_revisionId.isEmpty() && m_lastWrite == WriteKind::Timeline);
    m_deliveryPlanButton->setEnabled(!locked && !m_revisionId.isEmpty() && m_lastWrite == WriteKind::Timeline);
    m_exportButton->setEnabled(!locked && !m_deliveryPlanId.isEmpty());
    if (locked) {
        m_reconcileButton->setEnabled(false);
    }
}

void MainWindow::initializeProject() {
    QString error;
    if (!requiredInputs(&error)) {
        QMessageBox::warning(this, tr("Cannot initialize"), error);
        return;
    }
    m_pending = Pending::Initialize;
    QStringList arguments{QStringLiteral("project"), QStringLiteral("init")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--project-id") << m_projectId->text();
    setBusy(true, tr("Initializing the canonical project…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.project-init-receipt/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), false);
    }
}

void MainWindow::planSilenceCut() {
    m_timelinePlanPath = m_session.filePath(QStringLiteral("timeline-plan.json"));
    const QString analysis = m_session.filePath(QStringLiteral("analysis.json"));
    m_pending = Pending::Plan;
    QStringList arguments{QStringLiteral("silence-cut"), QStringLiteral("plan")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--plan-output") << m_timelinePlanPath
              << QStringLiteral("--analysis-output") << analysis
              << QStringLiteral("--threshold-db=") + m_threshold->text()
              << QStringLiteral("--minimum-duration") << m_minimum->text()
              << QStringLiteral("--padding-before") << m_paddingBefore->text()
              << QStringLiteral("--padding-after") << m_paddingAfter->text()
              << QStringLiteral("--crossfade-duration") << m_crossfade->text();
    setBusy(true, tr("Analyzing silence and resolving canonical operations…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.timeline-edit-plan/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), false);
    }
}

void MainWindow::applyTimeline() {
    if (QMessageBox::question(this, tr("Authorize project edit"),
        tr("Apply exactly plan %1 to project preimage %2? This edits only the project revision; the source remains unchanged.")
            .arg(m_timelinePlanId, m_timelinePreimage)) != QMessageBox::Yes) {
        return;
    }
    m_timelineApplyId = QStringLiteral("apply:timeline:gui-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pending = Pending::Apply;
    m_lastWrite = WriteKind::Timeline;
    QStringList arguments{QStringLiteral("timeline"), QStringLiteral("apply")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--plan") << m_timelinePlanPath
              << QStringLiteral("--authorize-plan-id") << m_timelinePlanId
              << QStringLiteral("--apply-id") << m_timelineApplyId;
    setBusy(true, tr("Applying the authorized project transaction…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.timeline-apply-receipt/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), true);
    }
}

void MainWindow::openPreview() {
    QStringList arguments{QStringLiteral("preview"), QStringLiteral("playback")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--authorize-revision-id") << m_revisionId
              << QStringLiteral("--wall-time-seconds") << QStringLiteral("300");
    if (!m_previewStart->text().isEmpty()) {
        arguments << QStringLiteral("--range-start") << m_previewStart->text();
    }
    if (!m_previewEnd->text().isEmpty()) {
        arguments << QStringLiteral("--range-end") << m_previewEnd->text();
    }
    setBusy(true, tr("Opening a bounded read-only preview session…"));
    if (!m_previewClient.openSession(arguments, m_revisionId)) {
        previewFailed(QStringLiteral("client.busy"), tr("The preview façade cannot be started safely."));
    }
}

void MainWindow::playPreview() {
    if (!m_previewClient.play()) {
        m_status->setText(tr("The preview session cannot play in its current state."));
    }
}

void MainWindow::pausePreview() {
    if (!m_previewClient.pause()) {
        m_status->setText(tr("The preview session cannot pause in its current state."));
    }
}

void MainWindow::seekPreview() {
    const QStringList pieces = m_previewSeek->text().split(QLatin1Char('/'));
    if (pieces.size() != 2 || !m_previewClient.seek(pieces.at(0), pieces.at(1))) {
        m_status->setText(tr("The exact preview seek point is invalid for this session."));
    }
}

void MainWindow::closePreview() {
    if (!m_previewClient.closeSession()) {
        m_status->setText(tr("The preview session cannot close in its current state."));
        return;
    }
    m_previewPlayButton->setEnabled(false);
    m_previewPauseButton->setEnabled(false);
    m_previewSeekButton->setEnabled(false);
    m_previewCloseButton->setEnabled(false);
    m_previewCancelButton->setEnabled(false);
}

void MainWindow::cancelPreview() {
    if (!m_previewClient.cancel()) {
        m_status->setText(tr("The preview session cannot be cancelled in its current state."));
        return;
    }
    m_previewPlayButton->setEnabled(false);
    m_previewPauseButton->setEnabled(false);
    m_previewSeekButton->setEnabled(false);
    m_previewCloseButton->setEnabled(false);
    m_previewCancelButton->setEnabled(false);
}

void MainWindow::previewOpened(const QJsonObject &document) {
    showDocumentSummary(document);
    m_previewPlayButton->setEnabled(true);
    m_previewPauseButton->setEnabled(false);
    m_previewSeekButton->setEnabled(true);
    m_previewCloseButton->setEnabled(true);
    m_previewCancelButton->setEnabled(true);
    m_status->setText(tr("Preview ready. Play, pause, seek, close or cancel the read-only session."));
}

void MainWindow::previewEvent(const QJsonObject &document) {
    const QString state = document.value(QStringLiteral("state")).toString();
    if (!state.isEmpty()) {
        m_status->setText(tr("Preview state: %1").arg(state));
        const bool playing = state == QStringLiteral("playing");
        const bool terminal = state == QStringLiteral("closing") || state == QStringLiteral("cancelled");
        m_previewPlayButton->setEnabled(!playing && !terminal);
        m_previewPauseButton->setEnabled(playing && !terminal);
        m_previewSeekButton->setEnabled(!terminal);
        m_previewCloseButton->setEnabled(!terminal);
        m_previewCancelButton->setEnabled(!terminal);
    }
}

void MainWindow::previewFrame(const QImage &frame) {
    const QPixmap pixmap = QPixmap::fromImage(frame);
    m_previewSurface->setPixmap(pixmap.scaled(
        m_previewSurface->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void MainWindow::previewClosed(const QJsonObject &receipt) {
    showDocumentSummary(receipt);
    m_previewPlayButton->setEnabled(false);
    m_previewPauseButton->setEnabled(false);
    m_previewSeekButton->setEnabled(false);
    m_previewCloseButton->setEnabled(false);
    m_previewCancelButton->setEnabled(false);
    setBusy(false, tr("Preview closed. Review the read-only session receipt."));
}

void MainWindow::previewFailed(const QString &code, const QString &message) {
    m_planView->setPlainText(code + QStringLiteral("\n") + message);
    m_previewPlayButton->setEnabled(false);
    m_previewPauseButton->setEnabled(false);
    m_previewSeekButton->setEnabled(false);
    m_previewCloseButton->setEnabled(false);
    m_previewCancelButton->setEnabled(false);
    setBusy(false, tr("Preview failed. No project or source mutation is inferred."));
}

void MainWindow::planDelivery() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Choose a new output"), QString(), tr("Matroska video (*.mkv)"));
    if (path.isEmpty()) return;
    const QFileInfo output(path);
    m_outputDirectory = output.absolutePath();
    m_outputName = output.fileName();
    m_deliveryPlanPath = m_session.filePath(QStringLiteral("delivery-plan.json"));
    m_pending = Pending::DeliveryPlan;
    QStringList arguments{QStringLiteral("delivery"), QStringLiteral("plan")};
    arguments << lockArguments() << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--output-name") << m_outputName
              << QStringLiteral("--plan-output") << m_deliveryPlanPath;
    setBusy(true, tr("Planning a verified no-overwrite output…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.delivery-plan/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), false);
    }
}

void MainWindow::applyDelivery() {
    if (QMessageBox::question(this, tr("Authorize export"),
        tr("Publish exactly delivery plan %1 as new file %2? Existing files are never overwritten.")
            .arg(m_deliveryPlanId, m_outputName)) != QMessageBox::Yes) {
        return;
    }
    m_deliveryApplyId = QStringLiteral("apply:delivery:gui-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pending = Pending::DeliveryApply;
    m_lastWrite = WriteKind::Delivery;
    QStringList arguments{QStringLiteral("delivery"), QStringLiteral("apply")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--output-dir") << m_outputDirectory
              << QStringLiteral("--plan") << m_deliveryPlanPath
              << QStringLiteral("--authorize-plan-id") << m_deliveryPlanId
              << QStringLiteral("--apply-id") << m_deliveryApplyId;
    setBusy(true, tr("Rendering, verifying and publishing the authorized new output…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.delivery-receipt/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), true);
    }
}

void MainWindow::reconcileLastWrite() {
    QStringList arguments;
    QString schema;
    if (m_lastWrite == WriteKind::Timeline) {
        arguments = {QStringLiteral("project"), QStringLiteral("reconcile")};
        arguments << lockArguments() << QStringLiteral("--project-root") << m_project->text()
                  << QStringLiteral("--apply-id") << m_timelineApplyId
                  << QStringLiteral("--plan-id") << m_timelinePlanId
                  << QStringLiteral("--preimage-revision-id") << m_timelinePreimage;
        schema = QStringLiteral("synapse.video.project-reconcile-result/v1");
    } else if (m_lastWrite == WriteKind::Delivery) {
        arguments = {QStringLiteral("delivery"), QStringLiteral("reconcile")};
        arguments << lockArguments() << QStringLiteral("--output-dir") << m_outputDirectory
                  << QStringLiteral("--output-name") << m_outputName
                  << QStringLiteral("--apply-id") << m_deliveryApplyId
                  << QStringLiteral("--plan-id") << m_deliveryPlanId
                  << QStringLiteral("--preimage-revision-id") << m_deliveryPreimage;
        schema = QStringLiteral("synapse.video.delivery-reconcile-result/v1");
    } else {
        return;
    }
    m_pending = Pending::Reconcile;
    setBusy(true, tr("Reconciling the last possible write without retrying it…"));
    if (!m_client.invoke(arguments, schema)) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), true);
    }
}

void MainWindow::showDocumentSummary(const QJsonObject &document) {
    m_planView->setPlainText(QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Indented)));
}

void MainWindow::operationCompleted(const QJsonObject &document) {
    showDocumentSummary(document);
    switch (m_pending) {
    case Pending::Initialize:
        m_revisionId = document.value(QStringLiteral("revision_id")).toString();
        m_planButton->setEnabled(true);
        break;
    case Pending::Plan: {
        m_timelinePlanId = document.value(QStringLiteral("plan_id")).toString();
        const QJsonObject plan = document.value(QStringLiteral("plan")).toObject();
        m_timelinePreimage = plan.value(QStringLiteral("project_preimage")).toObject()
            .value(QStringLiteral("revision_id")).toString();
        break;
    }
    case Pending::Apply:
        m_revisionId = document.value(QStringLiteral("postimage")).toObject()
            .value(QStringLiteral("revision_id")).toString();
        m_reconcileButton->setEnabled(true);
        break;
    case Pending::DeliveryPlan:
        m_deliveryPlanId = document.value(QStringLiteral("plan_id")).toString();
        m_deliveryPreimage = document.value(QStringLiteral("plan")).toObject()
            .value(QStringLiteral("preimages")).toArray().at(0).toObject()
            .value(QStringLiteral("revision_id")).toString();
        break;
    case Pending::DeliveryApply:
        m_reconcileButton->setEnabled(true);
        break;
    default:
        break;
    }
    m_pending = Pending::None;
    setBusy(false, tr("Operation completed. Review the exact receipt before continuing."));
}

void MainWindow::operationFailed(const QString &code, const QString &message, bool reconcileOnly) {
    m_planView->setPlainText(code + QStringLiteral("\n") + message);
    m_pending = Pending::None;
    setBusy(false, tr("Operation failed. No success is inferred."));
    m_reconcileButton->setEnabled(reconcileOnly && m_lastWrite != WriteKind::None);
}
