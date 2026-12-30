// SPDX-License-Identifier: MIT
#include "preview_session_client.h"

#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest>

class PreviewE2ETest final : public QObject {
    Q_OBJECT
private slots:
    void playsOneSecondFromRealPinnedFacade() {
        const QString facade = qEnvironmentVariable("SYNAPSE_VIDEO_FACADE");
        const QString lock = qEnvironmentVariable("SYNAPSE_VIDEO_PROVIDER_LOCK");
        const QString source = qEnvironmentVariable("SYNAPSE_VIDEO_PREVIEW_SOURCE");
        const QString project = qEnvironmentVariable("SYNAPSE_VIDEO_PREVIEW_PROJECT");
        const QString revision = qEnvironmentVariable("SYNAPSE_VIDEO_PREVIEW_REVISION");
        QVERIFY(!facade.isEmpty());
        QVERIFY(!lock.isEmpty());
        QVERIFY(!source.isEmpty());
        QVERIFY(!project.isEmpty());
        QVERIFY(!revision.isEmpty());

        PreviewSessionClient client(facade, false);
        QSignalSpy opened(&client, &PreviewSessionClient::sessionOpened);
        QSignalSpy events(&client, &PreviewSessionClient::sessionEvent);
        QSignalSpy frames(&client, &PreviewSessionClient::frameReady);
        QSignalSpy closed(&client, &PreviewSessionClient::sessionClosed);
        QSignalSpy failed(&client, &PreviewSessionClient::failed);
        connect(&client, &PreviewSessionClient::sessionOpened, &client,
                [&client](const QJsonObject &) { QVERIFY(client.play()); });
        connect(&client, &PreviewSessionClient::sessionEvent, &client,
                [&client](const QJsonObject &event) {
                    if (event.value(QStringLiteral("state")).toString() == QStringLiteral("ended"))
                        QVERIFY(client.closeSession());
                });
        QStringList arguments{
            QStringLiteral("preview"), QStringLiteral("playback"),
            QStringLiteral("--provider-lock"), lock,
            QStringLiteral("--source"), source,
            QStringLiteral("--project-root"), project,
            QStringLiteral("--authorize-revision-id"), revision,
            QStringLiteral("--range-start"), QStringLiteral("0/1"),
            QStringLiteral("--range-end"), QStringLiteral("1/1"),
            QStringLiteral("--wall-time-seconds"), QStringLiteral("30"),
        };
        connect(&client, &PreviewSessionClient::failed, &client,
                [](const QString &code, const QString &message) { qWarning() << code << message; });
        QVERIFY(client.openSession(arguments, revision));
        QTRY_VERIFY_WITH_TIMEOUT(closed.count() + failed.count() > 0, 120000);
        QCOMPARE(failed.count(), 0);
        QCOMPARE(closed.count(), 1);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(frames.count(), 25);
        QVERIFY(events.count() >= 3);
        const QImage first = qvariant_cast<QImage>(frames.at(0).at(0));
        QCOMPARE(first.size(), QSize(160, 90));
        const QJsonObject receipt = closed.at(0).at(0).toJsonObject();
        QCOMPARE(receipt.value(QStringLiteral("schema")).toString(),
                 QStringLiteral("synapse.video.preview-close-receipt/v1"));
        QCOMPARE(receipt.value(QStringLiteral("terminal_state")).toString(),
                 QStringLiteral("closed"));
    }
};

QTEST_MAIN(PreviewE2ETest)
#include "test_preview_e2e.moc"
