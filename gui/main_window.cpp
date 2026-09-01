#include "main_window.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QSizePolicy>
#include <QTableView>
#include <QTextEdit>
#include <QUuid>
#include <QVBoxLayout>
#include <QWidget>

#include <limits>

MainWindow::MainWindow(const QString &facadePath, QWidget *parent)
    : QMainWindow(parent), m_client(facadePath, this), m_reviewModel(this),
      m_previewClient(facadePath, true, this) {
    setWindowTitle(tr("Synapse Video — Silence Cut"));
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_source = new QLineEdit;
    m_project = new QLineEdit;
    m_lock = new QLineEdit;
    m_projectId = new QLineEdit(QStringLiteral("project:video"));
    m_threshold = new QLineEdit(QStringLiteral("-50"));
    m_minimum = new QLineEdit(QStringLiteral("1/2"));
    m_paddingBefore = new QLineEdit(QStringLiteral("3/25"));
    m_paddingAfter = new QLineEdit(QStringLiteral("3/25"));
    m_crossfade = new QLineEdit(QStringLiteral("1/25"));
    m_previewSeek = new QLineEdit(QStringLiteral("0/1"));
    m_source->setObjectName(QStringLiteral("sourcePath"));
    m_project->setObjectName(QStringLiteral("projectRoot"));
    m_lock->setObjectName(QStringLiteral("providerLock"));
    m_projectId->setObjectName(QStringLiteral("projectId"));
    m_threshold->setObjectName(QStringLiteral("silenceThreshold"));
    m_minimum->setObjectName(QStringLiteral("minimumSilence"));
    m_paddingBefore->setObjectName(QStringLiteral("paddingBefore"));
    m_paddingAfter->setObjectName(QStringLiteral("paddingAfter"));
    m_crossfade->setObjectName(QStringLiteral("crossfadeDuration"));
    m_previewSeek->setObjectName(QStringLiteral("previewSeekPoint"));

    auto *sourceRow = new QWidget;
    auto *sourceLayout = new QHBoxLayout(sourceRow);
    sourceLayout->setContentsMargins(0, 0, 0, 0);
    sourceLayout->addWidget(m_source, 1);
    m_sourceBrowseButton = new QPushButton(tr("&Browse source…"));
    m_sourceBrowseButton->setObjectName(QStringLiteral("browseSource"));
    sourceLayout->addWidget(m_sourceBrowseButton);

    auto *projectRow = new QWidget;
    auto *projectLayout = new QHBoxLayout(projectRow);
    projectLayout->setContentsMargins(0, 0, 0, 0);
    projectLayout->addWidget(m_project, 1);
    m_projectBrowseButton = new QPushButton(tr("Choose &project…"));
    m_projectBrowseButton->setObjectName(QStringLiteral("browseProject"));
    projectLayout->addWidget(m_projectBrowseButton);

    auto addRow = [form](const QString &text, QWidget *field, QWidget *buddy) {
        auto *label = new QLabel(text);
        label->setBuddy(buddy);
        form->addRow(label, field);
        QString accessible = text;
        accessible.remove(QLatin1Char('&'));
        buddy->setAccessibleName(accessible);
    };
    addRow(tr("&Local source"), sourceRow, m_source);
    addRow(tr("Private &project root"), projectRow, m_project);
    addRow(tr("Provider &lock"), m_lock, m_lock);
    addRow(tr("Project &ID"), m_projectId, m_projectId);
    addRow(tr("Silence &threshold (dB)"), m_threshold, m_threshold);
    addRow(tr("&Minimum silence (NUM/DEN)"), m_minimum, m_minimum);
    addRow(tr("Padding &before (NUM/DEN)"), m_paddingBefore, m_paddingBefore);
    addRow(tr("Padding &after (NUM/DEN)"), m_paddingAfter, m_paddingAfter);
    addRow(tr("&Crossfade (NUM/DEN)"), m_crossfade, m_crossfade);
    addRow(tr("Preview &seek point (NUM/DEN)"), m_previewSeek, m_previewSeek);
    layout->addLayout(form);

    auto *workflowButtons = new QHBoxLayout;
    m_initButton = new QPushButton(tr("&Initialize project"));
    m_planButton = new QPushButton(tr("&Analyze and plan"));
    m_applyButton = new QPushButton(tr("Authorize timeline &apply"));
    m_initButton->setObjectName(QStringLiteral("initializeProject"));
    m_planButton->setObjectName(QStringLiteral("planSilenceCut"));
    m_applyButton->setObjectName(QStringLiteral("applyTimeline"));
    workflowButtons->addWidget(m_initButton);
    workflowButtons->addWidget(m_planButton);
    workflowButtons->addWidget(m_applyButton);
    workflowButtons->addStretch(1);
    layout->addLayout(workflowButtons);

    auto *reviewLabel = new QLabel(tr("Proposed silence removals"));
    reviewLabel->setObjectName(QStringLiteral("reviewHeading"));
    m_reviewTable = new QTableView;
    m_reviewTable->setObjectName(QStringLiteral("cutReviewTable"));
    m_reviewTable->setModel(&m_reviewModel);
    m_reviewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_reviewTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_reviewTable->setAlternatingRowColors(true);
    m_reviewTable->horizontalHeader()->setStretchLastSection(true);
    m_reviewTable->horizontalHeader()->setSectionResizeMode(CutReviewModel::Include, QHeaderView::ResizeToContents);
    m_reviewTable->horizontalHeader()->setSectionResizeMode(CutReviewModel::Number, QHeaderView::ResizeToContents);
    m_reviewTable->setAccessibleName(tr("Proposed silence removal review"));
    m_reviewTable->setAccessibleDescription(
        tr("Every provider-authored proposal is listed. Toggle Remove or Keep, then update the plan."));
    reviewLabel->setBuddy(m_reviewTable);
    layout->addWidget(reviewLabel);
    layout->addWidget(m_reviewTable, 1);

    auto *reviewButtons = new QHBoxLayout;
    m_replanButton = new QPushButton(tr("&Update selected cuts"));
    m_previewProposalButton = new QPushButton(tr("Preview selected &proposal"));
    m_replanButton->setObjectName(QStringLiteral("replanSelection"));
    m_previewProposalButton->setObjectName(QStringLiteral("previewProposal"));
    reviewButtons->addWidget(m_replanButton);
    reviewButtons->addWidget(m_previewProposalButton);
    reviewButtons->addStretch(1);
    layout->addLayout(reviewButtons);

    m_previewSurface = new QLabel(tr("Preview is closed."));
    m_previewSurface->setObjectName(QStringLiteral("previewSurface"));
    m_previewSurface->setAccessibleName(tr("Video preview"));
    m_previewSurface->setAlignment(Qt::AlignCenter);
    m_previewSurface->setMinimumSize(320, 180);
    m_previewSurface->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addWidget(m_previewSurface, 1);

    auto *previewControls = new QHBoxLayout;
    m_previewButton = new QPushButton(tr("Open &full result preview"));
    m_previewPlayButton = new QPushButton(tr("&Play"));
    m_previewPauseButton = new QPushButton(tr("P&ause"));
    m_previewSeekButton = new QPushButton(tr("&Seek"));
    m_previewCloseButton = new QPushButton(tr("&Close preview"));
    m_previewCancelButton = new QPushButton(tr("Cancel pre&view"));
    m_previewButton->setObjectName(QStringLiteral("openPreview"));
    m_previewPlayButton->setObjectName(QStringLiteral("playPreview"));
    m_previewPauseButton->setObjectName(QStringLiteral("pausePreview"));
    m_previewSeekButton->setObjectName(QStringLiteral("seekPreview"));
    m_previewCloseButton->setObjectName(QStringLiteral("closePreview"));
    m_previewCancelButton->setObjectName(QStringLiteral("cancelPreview"));
    for (auto *button : {m_previewButton, m_previewPlayButton, m_previewPauseButton,
                         m_previewSeekButton, m_previewCloseButton, m_previewCancelButton}) {
        previewControls->addWidget(button);
    }
    previewControls->addStretch(1);
    layout->addLayout(previewControls);

    auto *deliveryButtons = new QHBoxLayout;
    m_deliveryPlanButton = new QPushButton(tr("Plan &new output"));
    m_exportButton = new QPushButton(tr("Authorize &export"));
    m_reconcileButton = new QPushButton(tr("&Reconcile last write"));
    m_cancelOperationButton = new QPushButton(tr("Cancel current &operation"));
    m_deliveryPlanButton->setObjectName(QStringLiteral("planDelivery"));
    m_exportButton->setObjectName(QStringLiteral("applyDelivery"));
    m_reconcileButton->setObjectName(QStringLiteral("reconcileWrite"));
    m_cancelOperationButton->setObjectName(QStringLiteral("cancelOperation"));
    deliveryButtons->addWidget(m_deliveryPlanButton);
    deliveryButtons->addWidget(m_exportButton);
    deliveryButtons->addWidget(m_reconcileButton);
    deliveryButtons->addWidget(m_cancelOperationButton);
    deliveryButtons->addStretch(1);
    layout->addLayout(deliveryButtons);

    m_status = new QLabel(tr("Ready. No media operation has run."));
    m_status->setObjectName(QStringLiteral("statusLabel"));
    m_status->setAccessibleName(tr("Operation status"));
    m_progress = new QProgressBar;
    m_progress->setObjectName(QStringLiteral("operationProgress"));
    m_progress->setAccessibleName(tr("Operation progress"));
    m_progress->setTextVisible(true);
    m_progress->setVisible(false);
    m_planView = new QTextEdit;
    m_planView->setObjectName(QStringLiteral("planView"));
    m_planView->setAccessibleName(tr("Exact plan and receipt details"));
    m_planView->setReadOnly(true);
    m_planView->setPlaceholderText(tr("The exact canonical plan and identities will appear here."));
    m_planView->setMaximumHeight(180);
    layout->addWidget(m_status);
    layout->addWidget(m_progress);
    layout->addWidget(m_planView);
    setCentralWidget(central);
    resize(1280, 900);

    connect(m_sourceBrowseButton, &QPushButton::clicked, this, &MainWindow::browseSource);
    connect(m_projectBrowseButton, &QPushButton::clicked, this, &MainWindow::browseProject);
    connect(m_initButton, &QPushButton::clicked, this, &MainWindow::initializeProject);
    connect(m_planButton, &QPushButton::clicked, this, &MainWindow::planSilenceCut);
    connect(m_replanButton, &QPushButton::clicked, this, &MainWindow::replanSelection);
    connect(m_applyButton, &QPushButton::clicked, this, &MainWindow::applyTimeline);
    connect(m_previewButton, &QPushButton::clicked, this, &MainWindow::openPreview);
    connect(m_previewProposalButton, &QPushButton::clicked, this, &MainWindow::previewSelectedProposal);
    connect(m_previewPlayButton, &QPushButton::clicked, this, &MainWindow::playPreview);
    connect(m_previewPauseButton, &QPushButton::clicked, this, &MainWindow::pausePreview);
    connect(m_previewSeekButton, &QPushButton::clicked, this, &MainWindow::seekPreview);
    connect(m_previewCloseButton, &QPushButton::clicked, this, &MainWindow::closePreview);
    connect(m_previewCancelButton, &QPushButton::clicked, this, &MainWindow::cancelPreview);
    connect(m_deliveryPlanButton, &QPushButton::clicked, this, &MainWindow::planDelivery);
    connect(m_exportButton, &QPushButton::clicked, this, &MainWindow::applyDelivery);
    connect(m_reconcileButton, &QPushButton::clicked, this, &MainWindow::reconcileLastWrite);
    connect(m_cancelOperationButton, &QPushButton::clicked, this, &MainWindow::cancelOperation);
    connect(&m_reviewModel, &CutReviewModel::reviewChanged, this, &MainWindow::reviewSelectionChanged);
    connect(m_reviewTable->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &, const QModelIndex &) {
                setBusy(false, m_status->text());
            });
    connect(&m_client, &ContractClient::completed, this, &MainWindow::operationCompleted);
    connect(&m_client, &ContractClient::failed, this, &MainWindow::operationFailed);
    connect(&m_client, &ContractClient::progressEvent, this, &MainWindow::operationProgress);
    connect(&m_client, &ContractClient::cancellationAcknowledged,
            this, &MainWindow::operationCancelAcknowledged);
    connect(&m_previewClient, &PreviewSessionClient::sessionOpened, this, &MainWindow::previewOpened);
    connect(&m_previewClient, &PreviewSessionClient::sessionEvent, this, &MainWindow::previewEvent);
    connect(&m_previewClient, &PreviewSessionClient::frameReady, this, &MainWindow::previewFrame);
    connect(&m_previewClient, &PreviewSessionClient::sessionClosed, this, &MainWindow::previewClosed);
    connect(&m_previewClient, &PreviewSessionClient::failed, this, &MainWindow::previewFailed);

    setTabOrder(m_source, m_sourceBrowseButton);
    setTabOrder(m_sourceBrowseButton, m_project);
    setTabOrder(m_project, m_projectBrowseButton);
    setTabOrder(m_projectBrowseButton, m_lock);
    setTabOrder(m_lock, m_projectId);
    setTabOrder(m_projectId, m_threshold);
    setTabOrder(m_threshold, m_minimum);
    setTabOrder(m_minimum, m_paddingBefore);
    setTabOrder(m_paddingBefore, m_paddingAfter);
    setTabOrder(m_paddingAfter, m_crossfade);
    setTabOrder(m_crossfade, m_previewSeek);
    setBusy(false, tr("Ready. No media operation has run."));
}

bool MainWindow::smokeReady() const {
    return m_session.isValid() && m_source && m_planView && m_previewSurface && m_initButton
        && m_reviewTable && m_progress && m_source->objectName() == QStringLiteral("sourcePath")
        && m_reviewTable->model() == &m_reviewModel;
}

void MainWindow::browseSource() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Choose a local video source"), QString(), tr("Video files (*)"));
    if (!path.isEmpty()) m_source->setText(path);
}

void MainWindow::browseProject() {
    const QString path = QFileDialog::getExistingDirectory(
        this, tr("Choose a private project directory"), QString(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!path.isEmpty()) m_project->setText(path);
}

QStringList MainWindow::lockArguments() const {
    return {QStringLiteral("--provider-lock"), m_lock->text()};
}

bool MainWindow::requiredInputs(QString *message) const {
    if (m_source->text().isEmpty() || m_project->text().isEmpty() || m_lock->text().isEmpty()) {
        *message = tr("Source, project root and provider lock are required.");
        return false;
    }
    const QFileInfo sourceInfo(m_source->text());
    const QFileInfo projectInfo(m_project->text());
    const QFileInfo lockInfo(m_lock->text());
    if (!sourceInfo.isAbsolute() || !sourceInfo.isFile() || sourceInfo.isSymLink()
        || !projectInfo.isAbsolute() || projectInfo.isSymLink()
        || !lockInfo.isAbsolute() || !lockInfo.isFile() || lockInfo.isSymLink()) {
        *message = tr("Source, project and provider lock must be absolute local non-symlink paths.");
        return false;
    }
    return true;
}

void MainWindow::setBusy(bool busy, const QString &status) {
    m_status->setText(status);
    const bool locked = busy || m_client.busy() || m_previewClient.active();
    const bool hasProject = !m_revisionId.isEmpty();
    const bool hasPlan = !m_timelinePlanId.isEmpty() && !m_reviewModel.dirty();
    const QModelIndex current = m_reviewTable->currentIndex();
    const bool selectedPreview = current.isValid()
        && !m_reviewModel.previewRange(current.row()).isEmpty();

    m_sourceBrowseButton->setEnabled(!locked && !m_timelineCommitted);
    m_projectBrowseButton->setEnabled(!locked && !m_timelineCommitted);
    m_initButton->setEnabled(!locked && !m_timelineCommitted);
    m_planButton->setEnabled(!locked && hasProject && !m_timelineCommitted);
    m_replanButton->setEnabled(!locked && !m_timelineCommitted && m_reviewModel.dirty()
                               && m_reviewModel.hasIncludedProposal());
    m_applyButton->setEnabled(!locked && !m_timelineCommitted && hasPlan
                              && m_reviewModel.hasIncludedProposal());
    m_previewProposalButton->setEnabled(!locked && !m_timelineCommitted && hasProject
                                        && selectedPreview);
    m_previewButton->setEnabled(!locked && m_timelineCommitted && hasProject);
    m_deliveryPlanButton->setEnabled(!locked && m_timelineCommitted && hasProject);
    m_exportButton->setEnabled(!locked && !m_deliveryPlanId.isEmpty());
    m_reconcileButton->setEnabled(!locked && m_reconcileAvailable
                                  && m_lastWrite != WriteKind::None);
    const bool cancellable = busy && (m_pending == Pending::Plan || m_pending == Pending::Replan
                                      || m_pending == Pending::DeliveryPlan);
    m_cancelOperationButton->setEnabled(cancellable);
    m_progress->setVisible(busy);
    if (busy) {
        m_progress->setRange(0, 0);
    } else {
        m_progress->setRange(0, 1);
        m_progress->setValue(0);
    }
    if (!m_previewClient.active()) {
        m_previewPlayButton->setEnabled(false);
        m_previewPauseButton->setEnabled(false);
        m_previewSeekButton->setEnabled(false);
        m_previewCloseButton->setEnabled(false);
        m_previewCancelButton->setEnabled(false);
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
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_timelinePlanPath = m_session.filePath(QStringLiteral("timeline-plan-") + token + QStringLiteral(".json"));
    m_analysisPlanPath = m_session.filePath(QStringLiteral("analysis-") + token + QStringLiteral(".json"));
    m_timelinePlanId.clear();
    m_timelineCommitted = false;
    m_pending = Pending::Plan;
    QStringList arguments{QStringLiteral("silence-cut"), QStringLiteral("plan")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--plan-output") << m_timelinePlanPath
              << QStringLiteral("--analysis-output") << m_analysisPlanPath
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

void MainWindow::replanSelection() {
    if (m_timelineCommitted || !m_reviewModel.dirty()) return;
    if (!m_reviewModel.hasIncludedProposal()) {
        QMessageBox::warning(this, tr("Cannot update plan"),
                             tr("At least one removable proposal must remain selected."));
        return;
    }
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_reviewIntentPath = m_session.filePath(QStringLiteral("review-intent-") + token + QStringLiteral(".json"));
    const QString nextPlanPath = m_session.filePath(QStringLiteral("timeline-plan-review-") + token + QStringLiteral(".json"));
    QString error;
    if (!m_reviewModel.writeIntent(m_reviewIntentPath, &error)) {
        QMessageBox::warning(this, tr("Cannot update plan"), error);
        return;
    }
    m_timelinePlanPath = nextPlanPath;
    m_pending = Pending::Replan;
    QStringList arguments{QStringLiteral("silence-cut"), QStringLiteral("replan")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--analysis-plan") << m_analysisPlanPath
              << QStringLiteral("--review-intent") << m_reviewIntentPath
              << QStringLiteral("--plan-output") << m_timelinePlanPath
              << QStringLiteral("--padding-before") << m_paddingBefore->text()
              << QStringLiteral("--padding-after") << m_paddingAfter->text()
              << QStringLiteral("--crossfade-duration") << m_crossfade->text();
    setBusy(true, tr("Updating the provider-authored plan from explicit review decisions…"));
    if (!m_client.invoke(arguments, QStringLiteral("synapse.video.timeline-edit-plan/v1"))) {
        operationFailed(QStringLiteral("client.busy"), tr("The façade cannot be started safely."), false);
    }
}

void MainWindow::applyTimeline() {
    if (m_reviewModel.dirty() || m_timelinePlanId.isEmpty()) return;
    if (QMessageBox::question(
            this, tr("Authorize project edit"),
            tr("Apply exactly plan %1 and review decision %2 to project preimage %3? The source remains unchanged.")
                .arg(m_timelinePlanId, m_reviewModel.decisionId(), m_timelinePreimage))
        != QMessageBox::Yes) {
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

QString MainWindow::rationalText(const QJsonObject &value) {
    return value.value(QStringLiteral("num")).toString()
        + QLatin1Char('/') + value.value(QStringLiteral("den")).toString();
}

bool MainWindow::startPreview(const QJsonObject &range) {
    QStringList arguments{QStringLiteral("preview"), QStringLiteral("playback")};
    arguments << lockArguments() << QStringLiteral("--source") << m_source->text()
              << QStringLiteral("--project-root") << m_project->text()
              << QStringLiteral("--authorize-revision-id") << m_revisionId
              << QStringLiteral("--wall-time-seconds") << QStringLiteral("300");
    if (!range.isEmpty()) {
        arguments << QStringLiteral("--range-start")
                  << rationalText(range.value(QStringLiteral("start")).toObject())
                  << QStringLiteral("--range-end")
                  << rationalText(range.value(QStringLiteral("end")).toObject());
    }
    setBusy(true, range.isEmpty()
        ? tr("Opening a bounded full-result preview session…")
        : tr("Opening the provider-authored proposal preview range…"));
    if (!m_previewClient.openSession(arguments, m_revisionId)) {
        previewFailed(QStringLiteral("client.busy"), tr("The preview façade cannot be started safely."));
        return false;
    }
    return true;
}

void MainWindow::openPreview() {
    if (!m_timelineCommitted) return;
    (void)startPreview({});
}

void MainWindow::previewSelectedProposal() {
    if (m_timelineCommitted) return;
    const QModelIndex current = m_reviewTable->currentIndex();
    if (!current.isValid()) return;
    const QJsonObject range = m_reviewModel.previewRange(current.row());
    if (range.isEmpty()) {
        QMessageBox::warning(this, tr("Cannot preview proposal"),
                             tr("The provider could not materialize an aligned preview range."));
        return;
    }
    (void)startPreview(range);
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
    if (!m_timelineCommitted) return;
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Choose a new output"), QString(), tr("Matroska video (*.mkv)"));
    if (path.isEmpty()) return;
    const QFileInfo output(path);
    m_outputDirectory = output.absolutePath();
    m_outputName = output.fileName();
    m_deliveryPlanPath = m_session.filePath(
        QStringLiteral("delivery-plan-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".json"));
    m_deliveryPlanId.clear();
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
    if (QMessageBox::question(
            this, tr("Authorize export"),
            tr("Publish exactly delivery plan %1 as new file %2? Existing files are never overwritten.")
                .arg(m_deliveryPlanId, m_outputName))
        != QMessageBox::Yes) {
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

void MainWindow::cancelOperation() {
    if (!m_client.requestCancel()) {
        m_status->setText(tr("The current operation could not accept a bounded cancellation request."));
        return;
    }
    m_cancelOperationButton->setEnabled(false);
    m_status->setText(tr("Cancellation requested. Waiting for an exact acknowledgement…"));
}

void MainWindow::reviewSelectionChanged() {
    const QString status = m_reviewModel.hasIncludedProposal()
        ? tr("Review changed. Update the plan before authorizing the timeline edit.")
        : tr("Review changed. Select at least one removable proposal to continue.");
    setBusy(false, status);
}

void MainWindow::operationProgress(const QJsonObject &document) {
    const QString phase = document.value(QStringLiteral("phase")).toString();
    m_status->setText(tr("Operation phase: %1").arg(phase));
    bool completedOk = false;
    bool totalOk = false;
    const qulonglong completed = document.value(QStringLiteral("completed_units"))
        .toString().toULongLong(&completedOk);
    const qulonglong total = document.value(QStringLiteral("total_units"))
        .toString().toULongLong(&totalOk);
    if (completedOk && totalOk && total > 0
        && total <= static_cast<qulonglong>(std::numeric_limits<int>::max())) {
        m_progress->setRange(0, static_cast<int>(total));
        m_progress->setValue(static_cast<int>(completed));
    }
}

void MainWindow::operationCancelAcknowledged(const QJsonObject &document) {
    m_status->setText(tr("Cancellation acknowledged at phase: %1")
        .arg(document.value(QStringLiteral("commit_phase")).toString()));
}

void MainWindow::showDocumentSummary(const QJsonObject &document) {
    m_planView->setPlainText(QString::fromUtf8(
        QJsonDocument(document).toJson(QJsonDocument::Indented)));
}

void MainWindow::operationCompleted(const QJsonObject &document) {
    showDocumentSummary(document);
    switch (m_pending) {
    case Pending::Initialize:
        m_revisionId = document.value(QStringLiteral("revision_id")).toString();
        break;
    case Pending::Plan:
    case Pending::Replan: {
        QString error;
        if (!m_reviewModel.loadPlan(document, &error)) {
            operationFailed(QStringLiteral("provider.protocol-violation"), error, false);
            return;
        }
        m_timelinePlanId = document.value(QStringLiteral("plan_id")).toString();
        const QJsonObject plan = document.value(QStringLiteral("plan")).toObject();
        m_timelinePreimage = plan.value(QStringLiteral("project_preimage")).toObject()
            .value(QStringLiteral("revision_id")).toString();
        if (m_reviewModel.rowCount() > 0) {
            m_reviewTable->selectRow(0);
        }
        break;
    }
    case Pending::Apply:
        m_revisionId = document.value(QStringLiteral("postimage")).toObject()
            .value(QStringLiteral("revision_id")).toString();
        m_timelineCommitted = true;
        m_reconcileAvailable = true;
        break;
    case Pending::DeliveryPlan:
        m_deliveryPlanId = document.value(QStringLiteral("plan_id")).toString();
        m_deliveryPreimage = document.value(QStringLiteral("plan")).toObject()
            .value(QStringLiteral("preimages")).toArray().at(0).toObject()
            .value(QStringLiteral("revision_id")).toString();
        break;
    case Pending::DeliveryApply:
        m_reconcileAvailable = true;
        break;
    case Pending::Reconcile:
        m_reconcileAvailable = false;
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
    m_reconcileAvailable = reconcileOnly && m_lastWrite != WriteKind::None;
    setBusy(false, tr("Operation failed. No success is inferred."));
}
