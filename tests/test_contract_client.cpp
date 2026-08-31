#include "contract_client.h"
#include "main_window.h"

#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest>

class ContractClientTest final : public QObject {
    Q_OBJECT
private slots:
    void acceptsExactTerminal() {
        QJsonObject document; QString code; QString message; bool reconcile = false;
        const QByteArray data = R"({"schema":"synapse.video.timeline-edit-plan/v1","request_id":"request:1","plan_id":"sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","plan":{}})";
        QVERIFY(ContractClient::validateTerminal(data, QStringLiteral("synapse.video.timeline-edit-plan/v1"), &document, &code, &message, &reconcile));
        QCOMPARE(document.value(QStringLiteral("schema")).toString(), QStringLiteral("synapse.video.timeline-edit-plan/v1"));
    }
    void rejectsDuplicateMembers() {
        QJsonObject document; QString code; QString message; bool reconcile = false;
        const QByteArray data = R"({"schema":"synapse.video.timeline-edit-plan/v1","\u0073chema":"synapse.video.timeline-edit-plan/v1"})";
        QVERIFY(!ContractClient::validateTerminal(data, QStringLiteral("synapse.video.timeline-edit-plan/v1"), &document, &code, &message, &reconcile));
        QCOMPARE(code, QStringLiteral("provider.protocol-violation"));
        QVERIFY(reconcile);
    }
    void rejectsWrongMajor() {
        QJsonObject document; QString code; QString message; bool reconcile = false;
        QVERIFY(!ContractClient::validateTerminal(R"({"schema":"synapse.video.timeline-edit-plan/v2"})", QStringLiteral("synapse.video.timeline-edit-plan/v1"), &document, &code, &message, &reconcile));
        QCOMPARE(code, QStringLiteral("contract.major-unsupported"));
        QVERIFY(reconcile);
    }
    void preservesReconcileOnlyError() {
        QJsonObject document; QString code; QString message; bool reconcile = false;
        const QByteArray data = R"({"schema":"synapse.video.error/v1","code":"transaction.ambiguous","message":"Ambiguous","retry":"reconcile-only","commit_state":"ambiguous"})";
        QVERIFY(!ContractClient::validateTerminal(data, QStringLiteral("synapse.video.delivery-receipt/v1"), &document, &code, &message, &reconcile));
        QCOMPARE(code, QStringLiteral("transaction.ambiguous"));
        QVERIFY(reconcile);
    }
    void invokesPinnedFacadeWithoutShell() {
        const QString facade = qEnvironmentVariable("SYNAPSE_VIDEO_FACADE");
        const QString lock = qEnvironmentVariable("SYNAPSE_VIDEO_PROVIDER_LOCK");
        QVERIFY(!facade.isEmpty());
        QVERIFY(!lock.isEmpty());
        ContractClient client(facade);
        QSignalSpy completed(&client, &ContractClient::completed);
        QSignalSpy failed(&client, &ContractClient::failed);
        QVERIFY(client.invoke({QStringLiteral("capabilities"), QStringLiteral("--provider-lock"), lock},
                              QStringLiteral("synapse.video.facade-capabilities/v1")));
        QVERIFY(completed.wait(300000));
        QCOMPARE(failed.count(), 0);
        QCOMPARE(completed.count(), 1);
        const QJsonObject result = completed.takeFirst().at(0).toJsonObject();
        QCOMPARE(result.value(QStringLiteral("schema")).toString(),
                 QStringLiteral("synapse.video.facade-capabilities/v1"));
        QCOMPARE(client.lastArguments().first(), QStringLiteral("capabilities"));
    }
    void constructsWindowWithoutMediaAuthority() {
        MainWindow window(QStringLiteral("/bin/true"));
        QVERIFY(window.smokeReady());
        QVERIFY(window.findChild<QObject *>(QStringLiteral("planSilenceCut")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("reconcileWrite")));
    }
};

QTEST_MAIN(ContractClientTest)
#include "test_contract_client.moc"
