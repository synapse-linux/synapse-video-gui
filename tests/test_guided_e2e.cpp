#include "main_window.h"

#include <QApplication>
#include <QCryptographicHash>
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
        QVERIFY(initialize && plan && replan && apply && previewProposal && previewFull);
        QVERIFY(play && close && deliveryPlan && deliveryApply && reconcile && table && status);

        QTest::mouseClick(initialize, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(plan->isEnabled(), 300000);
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
        QTRY_VERIFY_WITH_TIMEOUT(deliveryApply->isEnabled(), 300000);
        acceptNextQuestion();
        QTest::mouseClick(deliveryApply, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(output), 600000);
        QTRY_VERIFY_WITH_TIMEOUT(reconcile->isEnabled(), 300000);
        QCOMPARE(sha256File(source), sourcePreimage);
        QVERIFY(QFileInfo(output).size() > 0);
    }
};

QTEST_MAIN(GuidedE2ETest)
#include "test_guided_e2e.moc"
