// SPDX-License-Identifier: MIT
#include "main_window.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableView>
#include <QTextEdit>
#include <QTimer>
#include <QtTest>

namespace {
QByteArray sha256File(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray bytes = file.read(1024 * 1024);
        if (bytes.isEmpty() && !file.atEnd()) return {};
        hash.addData(bytes);
    }
    return hash.result();
}

void acceptQuestionProbe() {
    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    if (!box) {
        QTimer::singleShot(10, [] { acceptQuestionProbe(); });
        return;
    }
    auto *yes = box->button(QMessageBox::Yes);
    if (yes) QTest::keyClick(yes, Qt::Key_Space);
}

void acceptNextQuestion() {
    QTimer::singleShot(0, [] { acceptQuestionProbe(); });
}

void chooseOutputProbe(const QString &path) {
    auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    if (!dialog) {
        QTimer::singleShot(10, [path] { chooseOutputProbe(path); });
        return;
    }
    dialog->selectFile(path);
    QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
}

void chooseNextOutput(const QString &path) {
    QTimer::singleShot(0, [path] { chooseOutputProbe(path); });
}

void activateButton(QPushButton *button) {
    button->setFocus();
    button->click();
    QCoreApplication::processEvents();
}
}

class GuidedE2ETest final : public QObject {
    Q_OBJECT
private slots:
    void executesReviewedSilenceCutWithoutSourceMutation() {
        const QString facade = qEnvironmentVariable("SYNAPSE_VIDEO_FACADE");
        const QString source = qEnvironmentVariable("SYNAPSE_VIDEO_GUIDED_SOURCE");
        const QString project = qEnvironmentVariable("SYNAPSE_VIDEO_GUIDED_PROJECT");
        const QString lock = qEnvironmentVariable("SYNAPSE_VIDEO_PROVIDER_LOCK");
        const QString output = qEnvironmentVariable("SYNAPSE_VIDEO_GUIDED_OUTPUT");
        QString mediaProfile = qEnvironmentVariable("SYNAPSE_VIDEO_MEDIA_PROFILE");
        if (mediaProfile.isEmpty()) mediaProfile = QStringLiteral("development");
        QVERIFY(mediaProfile == QStringLiteral("development")
                || mediaProfile == QStringLiteral("release-v1"));
        QVERIFY(!facade.isEmpty());
        QVERIFY(!source.isEmpty());
        QVERIFY(!project.isEmpty());
        QVERIFY(!lock.isEmpty());
        QVERIFY(!output.isEmpty());
        const QByteArray sourcePreimage = sha256File(source);
        QVERIFY(!sourcePreimage.isEmpty());
        QVERIFY(!QFileInfo::exists(output));

        MainWindow window(facade);
        window.findChild<QLineEdit *>(QStringLiteral("sourcePath"))->setText(source);
        window.findChild<QLineEdit *>(QStringLiteral("projectRoot"))->setText(project);
        window.findChild<QLineEdit *>(QStringLiteral("providerLock"))->setText(lock);
        window.findChild<QLineEdit *>(QStringLiteral("projectId"))->setText(QStringLiteral("project:guided-e2e"));
        auto *profile = window.findChild<QComboBox *>(QStringLiteral("mediaProfile"));
        QVERIFY(profile);
        const int profileIndex = profile->findData(mediaProfile);
        QVERIFY(profileIndex >= 0);
        profile->setCurrentIndex(profileIndex);
        window.show();

        auto *initialize = window.findChild<QPushButton *>(QStringLiteral("initializeProject"));
        auto *overview = window.findChild<QPushButton *>(QStringLiteral("loadTimelineOverview"));
        auto *overviewWidget = window.findChild<QWidget *>(QStringLiteral("timelineOverview"));
        auto *plan = window.findChild<QPushButton *>(QStringLiteral("planSilenceCut"));
        auto *replan = window.findChild<QPushButton *>(QStringLiteral("replanSelection"));
        auto *apply = window.findChild<QPushButton *>(QStringLiteral("applyTimeline"));
        auto *previewProposal = window.findChild<QPushButton *>(QStringLiteral("previewProposal"));
        auto *previewFull = window.findChild<QPushButton *>(QStringLiteral("openPreview"));
        auto *play = window.findChild<QPushButton *>(QStringLiteral("playPreview"));
        auto *close = window.findChild<QPushButton *>(QStringLiteral("closePreview"));
        auto *deliveryPlan = window.findChild<QPushButton *>(QStringLiteral("planDelivery"));
        auto *deliveryApply = window.findChild<QPushButton *>(QStringLiteral("applyDelivery"));
        auto *reconcile = window.findChild<QPushButton *>(QStringLiteral("reconcileWrite"));
        auto *table = window.findChild<QTableView *>(QStringLiteral("cutReviewTable"));
        auto *status = window.findChild<QLabel *>(QStringLiteral("statusLabel"));
        auto *profileStatus = window.findChild<QLabel *>(QStringLiteral("mediaProfileStatus"));
        auto *lossSummary = window.findChild<QLabel *>(QStringLiteral("featureLossSummary"));
        auto *lossConsent = window.findChild<QCheckBox *>(QStringLiteral("lossConsent"));
        auto *planDetails = window.findChild<QTextEdit *>(QStringLiteral("planView"));
        QVERIFY(initialize && overview && overviewWidget && plan && replan && apply
                && previewProposal && previewFull);
        QVERIFY(play && close && deliveryPlan && deliveryApply && reconcile && table && status);
        QVERIFY(profileStatus && lossSummary && lossConsent && planDetails);

        QTest::mouseClick(initialize, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(plan->isEnabled(), 300000);
        if (mediaProfile == QStringLiteral("release-v1")) {
            QVERIFY(profileStatus->text().contains(QStringLiteral(
                "sha256:e55b87ad4bd136bbcf2d8161ef593e31c2a2a1ec8d13e2e662415e10b716c10e")));
        }
        QFile initialHeadFile(project + QStringLiteral("/HEAD"));
        QVERIFY(initialHeadFile.open(QIODevice::ReadOnly));
        const QByteArray initializedHead = initialHeadFile.readAll().trimmed();
        QTest::mouseClick(overview, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(overviewWidget->property("overviewReady").toBool(), 300000);
        QCOMPARE(overviewWidget->property("waveformBinCount").toInt(), 512);
        QCOMPARE(overviewWidget->property("timelineSegmentCount").toInt(), 1);
        QCOMPARE(overviewWidget->property("proposalCount").toInt(), 0);
        const QString initialOverviewId = overviewWidget->property("overviewId").toString();
        const QString initialWaveformId = overviewWidget->property("waveformId").toString();
        const QString initialTimelineId = overviewWidget->property("timelineProjectionId").toString();
        QVERIFY(initialOverviewId.startsWith(QStringLiteral("sha256:")));
        QVERIFY(initialWaveformId.startsWith(QStringLiteral("sha256:")));
        QVERIFY(initialTimelineId.startsWith(QStringLiteral("sha256:")));
        qInfo().noquote() << QStringLiteral("SYNAPSE_OVERVIEW_INITIAL")
                          << initialOverviewId << initialWaveformId << initialTimelineId
                          << QStringLiteral("512") << QStringLiteral("1") << QStringLiteral("0");
        QFile headAfterOverview(project + QStringLiteral("/HEAD"));
        QVERIFY(headAfterOverview.open(QIODevice::ReadOnly));
        QCOMPARE(headAfterOverview.readAll().trimmed(), initializedHead);
        QCOMPARE(sha256File(source), sourcePreimage);

        QTest::mouseClick(plan, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 2, 300000);
        QTRY_COMPARE_WITH_TIMEOUT(overviewWidget->property("proposalCount").toInt(), 2, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 300000);
        table->selectRow(0);
        QTRY_VERIFY_WITH_TIMEOUT(previewProposal->isEnabled(), 10000);

        activateButton(previewProposal);
        QTRY_VERIFY_WITH_TIMEOUT(
            play->isEnabled() || status->text().contains(QStringLiteral("failed"), Qt::CaseInsensitive),
            300000);
        QVERIFY2(play->isEnabled(), qPrintable(planDetails->toPlainText()));
        activateButton(play);
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("ended")), 300000);
        activateButton(close);
        QTRY_VERIFY_WITH_TIMEOUT(previewProposal->isEnabled(), 300000);

        const QModelIndex second = table->model()->index(1, CutReviewModel::Include);
        table->setCurrentIndex(second);
        table->setFocus();
        QCOMPARE(second.data(Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Checked));
        QTest::keyClick(table, Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(second.data(Qt::CheckStateRole).toInt(),
                                  static_cast<int>(Qt::Unchecked), 10000);
        QVERIFY(replan->isEnabled());
        QVERIFY(!apply->isEnabled());
        activateButton(replan);
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 300000);
        QFile headBefore(project + QStringLiteral("/HEAD"));
        QVERIFY(headBefore.open(QIODevice::ReadOnly));
        const QByteArray headPreimage = headBefore.readAll().trimmed();
        QVERIFY(!headPreimage.isEmpty());
        acceptNextQuestion();
        activateButton(apply);
        QTRY_VERIFY_WITH_TIMEOUT(previewFull->isEnabled(), 300000);
        QVERIFY(!overviewWidget->property("overviewReady").toBool());
        QFile headAfter(project + QStringLiteral("/HEAD"));
        QVERIFY(headAfter.open(QIODevice::ReadOnly));
        const QByteArray headPostimage = headAfter.readAll().trimmed();
        QVERIFY(headPostimage != headPreimage);
        activateButton(overview);
        QTRY_VERIFY_WITH_TIMEOUT(overviewWidget->property("overviewReady").toBool(), 300000);
        QCOMPARE(overviewWidget->property("waveformBinCount").toInt(), 512);
        QCOMPARE(overviewWidget->property("timelineSegmentCount").toInt(), 2);
        QCOMPARE(overviewWidget->property("proposalCount").toInt(), 0);
        const QString committedOverviewId = overviewWidget->property("overviewId").toString();
        const QString committedWaveformId = overviewWidget->property("waveformId").toString();
        const QString committedTimelineId = overviewWidget->property("timelineProjectionId").toString();
        QVERIFY(committedOverviewId != initialOverviewId);
        QCOMPARE(committedWaveformId, initialWaveformId);
        QVERIFY(committedTimelineId != initialTimelineId);
        qInfo().noquote() << QStringLiteral("SYNAPSE_OVERVIEW_COMMITTED")
                          << committedOverviewId << committedWaveformId << committedTimelineId
                          << QStringLiteral("512") << QStringLiteral("2") << QStringLiteral("0");
        QFile headAfterCommittedOverview(project + QStringLiteral("/HEAD"));
        QVERIFY(headAfterCommittedOverview.open(QIODevice::ReadOnly));
        QCOMPARE(headAfterCommittedOverview.readAll().trimmed(), headPostimage);
        QCOMPARE(sha256File(source), sourcePreimage);

        activateButton(previewFull);
        QTRY_VERIFY_WITH_TIMEOUT(play->isEnabled(), 300000);
        activateButton(play);
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("ended")), 300000);
        activateButton(close);
        QTRY_VERIFY_WITH_TIMEOUT(deliveryPlan->isEnabled(), 300000);

        chooseNextOutput(output);
        activateButton(deliveryPlan);
        if (mediaProfile == QStringLiteral("release-v1")) {
            QTRY_VERIFY_WITH_TIMEOUT(lossConsent->isEnabled(), 300000);
            QVERIFY(!deliveryApply->isEnabled());
            QVERIFY(lossSummary->text().contains(
                QStringLiteral("media.audio.encoding-fidelity")));
            QVERIFY(lossSummary->text().contains(
                QStringLiteral("media.video.encoding-fidelity")));
            QVERIFY(lossSummary->text().contains(QStringLiteral("approximated")));
            lossConsent->setFocus();
            QTest::keyClick(lossConsent, Qt::Key_Space);
            QVERIFY(lossConsent->isChecked());
        }
        QTRY_VERIFY_WITH_TIMEOUT(deliveryApply->isEnabled(), 300000);
        acceptNextQuestion();
        activateButton(deliveryApply);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(output), 600000);
        QTRY_VERIFY_WITH_TIMEOUT(reconcile->isEnabled(), 300000);
        QVERIFY(!deliveryApply->isEnabled());
        QCOMPARE(sha256File(source), sourcePreimage);
        QVERIFY(QFileInfo(output).size() > 0);
    }

    void refusesUnsupportedReleaseSourceWithoutProjectWrite() {
        const QString facade = qEnvironmentVariable("SYNAPSE_VIDEO_FACADE");
        const QString source = qEnvironmentVariable("SYNAPSE_VIDEO_REFUSAL_SOURCE");
        const QString project = qEnvironmentVariable("SYNAPSE_VIDEO_REFUSAL_PROJECT");
        const QString lock = qEnvironmentVariable("SYNAPSE_VIDEO_PROVIDER_LOCK");
        const QString expectedRule = qEnvironmentVariable("SYNAPSE_VIDEO_REFUSAL_RULE");
        if (source.isEmpty()) QSKIP("No real release refusal fixture was requested.", 0);
        QVERIFY(!facade.isEmpty());
        QVERIFY(!project.isEmpty());
        QVERIFY(!lock.isEmpty());
        QVERIFY(!expectedRule.isEmpty());
        const QByteArray sourcePreimage = sha256File(source);
        QVERIFY(!sourcePreimage.isEmpty());
        QVERIFY(QDir(project).entryList(
            QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());

        MainWindow window(facade);
        window.findChild<QLineEdit *>(QStringLiteral("sourcePath"))->setText(source);
        window.findChild<QLineEdit *>(QStringLiteral("projectRoot"))->setText(project);
        window.findChild<QLineEdit *>(QStringLiteral("providerLock"))->setText(lock);
        window.findChild<QLineEdit *>(QStringLiteral("projectId"))->setText(
            QStringLiteral("project:release-refusal"));
        auto *profile = window.findChild<QComboBox *>(QStringLiteral("mediaProfile"));
        auto *initialize = window.findChild<QPushButton *>(QStringLiteral("initializeProject"));
        auto *plan = window.findChild<QPushButton *>(QStringLiteral("planSilenceCut"));
        auto *status = window.findChild<QLabel *>(QStringLiteral("mediaProfileStatus"));
        QVERIFY(profile && initialize && plan && status);
        QCOMPARE(profile->currentData().toString(), QStringLiteral("release-v1"));
        window.show();
        QTest::mouseClick(initialize, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(expectedRule), 300000);
        QVERIFY(!plan->isEnabled());
        QCOMPARE(sha256File(source), sourcePreimage);
        QVERIFY(QDir(project).entryList(
            QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());
    }
};

QTEST_MAIN(GuidedE2ETest)
#include "test_guided_e2e.moc"
