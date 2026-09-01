#include "main_window.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableView>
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
        QVERIFY(initialize && plan && replan && apply && previewProposal && previewFull);
        QVERIFY(play && close && deliveryPlan && deliveryApply && reconcile && table && status);
        QVERIFY(profileStatus && lossSummary && lossConsent);

        QTest::mouseClick(initialize, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(plan->isEnabled(), 300000);
        if (mediaProfile == QStringLiteral("release-v1")) {
            QVERIFY(profileStatus->text().contains(QStringLiteral(
                "sha256:e55b87ad4bd136bbcf2d8161ef593e31c2a2a1ec8d13e2e662415e10b716c10e")));
        }
        QTest::mouseClick(plan, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 2, 300000);
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 300000);
        table->selectRow(0);
        QTRY_VERIFY_WITH_TIMEOUT(previewProposal->isEnabled(), 10000);

        QTest::mouseClick(previewProposal, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(play->isEnabled(), 300000);
        QTest::mouseClick(play, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("ended")), 300000);
        QTest::mouseClick(close, Qt::LeftButton);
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
        QTest::mouseClick(replan, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 300000);
        QFile headBefore(project + QStringLiteral("/HEAD"));
        QVERIFY(headBefore.open(QIODevice::ReadOnly));
        const QByteArray headPreimage = headBefore.readAll().trimmed();
        QVERIFY(!headPreimage.isEmpty());
        acceptNextQuestion();
        QTest::mouseClick(apply, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(previewFull->isEnabled(), 300000);
        QFile headAfter(project + QStringLiteral("/HEAD"));
        QVERIFY(headAfter.open(QIODevice::ReadOnly));
        const QByteArray headPostimage = headAfter.readAll().trimmed();
        QVERIFY(headPostimage != headPreimage);

        QTest::mouseClick(previewFull, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(play->isEnabled(), 300000);
        QTest::mouseClick(play, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("ended")), 300000);
        QTest::mouseClick(close, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(deliveryPlan->isEnabled(), 300000);

        chooseNextOutput(output);
        QTest::mouseClick(deliveryPlan, Qt::LeftButton);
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
        QTest::mouseClick(deliveryApply, Qt::LeftButton);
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
