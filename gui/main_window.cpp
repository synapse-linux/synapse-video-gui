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
#include <QPushButton>
#include <QTextEdit>
#include <QUuid>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(const QString &facadePath, QWidget *parent)
    : QMainWindow(parent), m_client(facadePath, this) {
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
    layout->addLayout(form);

    auto *buttons = new QHBoxLayout;
    m_initButton = new QPushButton(tr("Initialize project"));
    m_planButton = new QPushButton(tr("Analyze and plan"));
    m_applyButton = new QPushButton(tr("Authorize timeline apply"));
    m_previewButton = new QPushButton(tr("Render preview evidence"));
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
    m_previewButton->setObjectName(QStringLiteral("renderPreview"));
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
    connect(m_previewButton, &QPushButton::clicked, this, &MainWindow::renderPreview);
    connect(m_deliveryPlanButton, &QPushButton::clicked, this, &MainWindow::planDelivery);
    connect(m_exportButton, &QPushButton::clicked, this, &MainWindow::applyDelivery);
    connect(m_reconcileButton, &QPushButton::clicked, this, &MainWindow::reconcileLastWrite);
    connect(&m_client, &ContractClient::completed, this, &MainWindow::operationCompleted);
    connect(&m_client, &ContractClient::failed, this, &MainWindow::operationFailed);
}

bool MainWindow::smokeReady() const {
    return m_session.isValid() && m_source && m_planView && m_initButton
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
    if (!QFileInfo(m_source->text()).isFile() || !QFileInfo(m_lock->text()).isFile()) {
        *message = tr("Source and provider lock must be existing local files.");
        return false;
    }
    return true;
}

void MainWindow::setBusy(bool busy, const QString &status) {
    m_status->setText(status);
    m_initButton->setEnabled(!busy);
    m_planButton->setEnabled(!busy && !m_revisionId.isEmpty());
    m_applyButton->setEnabled(!busy && !m_timelinePlanId.isEmpty());
    m_previewButton->setEnabled(!busy && !m_revisionId.isEmpty() && m_lastWrite == WriteKind::Timeline);
    m_deliveryPlanButton->setEnabled(!busy && !m_revisionId.isEmpty() && m_lastWrite == WriteKind::Timeline);
    m_exportButton->setEnabled(!busy && !m_deliveryPlanId.isEmpty());
    if (busy) {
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

void MainWindow::renderPreview() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Save preview evidence"), QString(), tr("Matroska video (*.mkv)"));
    if (path.isEmpty()) return;
    const QFileInfo output(path);
    m_pending = Pending::Preview;
    QStringList arguments{QStringLiteral("preview"), QStringLiteral("render")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--output-dir") << output.absolutePath()
              << QStringLiteral("--output-name") << output.fileName()
              << QStringLiteral("--authorize-revision-id") << m_revisionId;
    setBusy(true, tr("Rendering offline preview evidence…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.preview-evidence/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), false);
    }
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
