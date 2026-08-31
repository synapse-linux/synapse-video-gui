#include "contract_client.h"
#include "main_window.h"
#include "preview_session_client.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
bool writePreviewLock(const QString &path) {
    const QString providerHash = QStringLiteral("sha256:") + QString(64, QLatin1Char('d'));
    const QJsonObject engine{
        {QStringLiteral("engine_id"), QStringLiteral("org.ffmpeg.ffmpeg")},
        {QStringLiteral("version"), QStringLiteral("n9.0")},
        {QStringLiteral("binary_sha256"), QStringLiteral("sha256:") + QString(64, QLatin1Char('a'))},
        {QStringLiteral("configuration_sha256"), QStringLiteral("sha256:") + QString(64, QLatin1Char('b'))},
        {QStringLiteral("runtime_closure_sha256"), QStringLiteral("sha256:") + QString(64, QLatin1Char('c'))},
        {QStringLiteral("adapter_profile_ids"), QJsonArray{QStringLiteral("ffmpeg.preview.decode-v1")}},
    };
    const QJsonObject provider{
        {QStringLiteral("role_id"), QStringLiteral("provider.preview")},
        {QStringLiteral("provider_id"), QStringLiteral("org.synapse.video.preview")},
        {QStringLiteral("version"), QStringLiteral("0.1.0-dev3")},
        {QStringLiteral("binary_sha256"), providerHash},
        {QStringLiteral("build_id"), QStringLiteral("build:") + QString(64, QLatin1Char('d'))},
        {QStringLiteral("build_sha256"), providerHash},
        {QStringLiteral("capability_ids"), QJsonArray{QStringLiteral("preview.playback")}},
        {QStringLiteral("operation_ids"), QJsonArray{}},
        {QStringLiteral("request_schemas"), QJsonArray{QStringLiteral("synapse.video.preview-open-request/v1")}},
        {QStringLiteral("result_schemas"), QJsonArray{QStringLiteral("synapse.video.preview-close-receipt/v1")}},
        {QStringLiteral("binding_classes"), QJsonArray{QStringLiteral("preview.endpoint")}},
        {QStringLiteral("effective_limits"), QJsonObject{}},
        {QStringLiteral("engine"), engine},
        {QStringLiteral("qualification_record_ids"), QJsonArray{}},
    };
    const QJsonObject payload{
        {QStringLiteral("profile_id"), QStringLiteral("org.synapse.video.profile.test")},
        {QStringLiteral("profile_revision_id"), QStringLiteral("sha256:") + QString(64, QLatin1Char('1'))},
        {QStringLiteral("platform"), QStringLiteral("linux")},
        {QStringLiteral("architecture"), QStringLiteral("x86_64")},
        {QStringLiteral("baseline"), QStringLiteral("x86-64-baseline")},
        {QStringLiteral("providers"), QJsonArray{provider}},
        {QStringLiteral("effective_budgets"), QJsonObject{}},
    };
    const QJsonObject outer{
        {QStringLiteral("schema"), QStringLiteral("synapse.video.provider-lock/v1")},
        {QStringLiteral("lock_id"), QStringLiteral("sha256:") + QString(64, QLatin1Char('2'))},
        {QStringLiteral("lock"), payload},
    };
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (file.write(QJsonDocument(outer).toJson(QJsonDocument::Compact)) < 0) return false;
    file.close();
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}
}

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
        QTRY_VERIFY_WITH_TIMEOUT(completed.count() + failed.count() > 0, 300000);
        QCOMPARE(failed.count(), 0);
        QCOMPARE(completed.count(), 1);
        const QJsonObject result = completed.takeFirst().at(0).toJsonObject();
        QCOMPARE(result.value(QStringLiteral("schema")).toString(),
                 QStringLiteral("synapse.video.facade-capabilities/v1"));
        QCOMPARE(client.lastArguments().first(), QStringLiteral("capabilities"));
    }
    void consumesBoundedPreviewSessionWithoutMediaAuthority() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString scriptPath = temporary.filePath(QStringLiteral("fake-preview-facade"));
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray source = R"PY(#!/usr/bin/python3
import json,os,sys

def arg(name):
    i=sys.argv.index(name)
    return int(sys.argv[i+1])
event=arg('--events-fd'); control=0 if '--control-stdin' in sys.argv else arg('--control-fd'); video=arg('--video-fd'); audio=arg('--audio-fd')
request='request:preview:gui-test'; session='session:preview:0123456789abcdef0123456789abcdef'
revision='sha256:'+'b'*64
preimage={'project_id':'project:gui-test','revision_id':revision,'content_id':'sha256:'+'c'*64}
provider={'role_id':'provider.preview','provider_id':'org.synapse.video.preview','version':'0.1.0-dev3','binary_sha256':'sha256:'+'d'*64,'build_id':'build:'+'d'*64,'engine':{'engine_id':'org.ffmpeg.ffmpeg','version':'n9.0','binary_sha256':'sha256:'+'a'*64,'configuration_sha256':'sha256:'+'b'*64,'runtime_closure_sha256':'sha256:'+'c'*64,'adapter_profile_ids':['ffmpeg.preview.decode-v1']}}
endpoints=[
 {'token':'preview-audio','class':'preview.endpoint','direction':'provider-to-client','transport':'pipe','media_kind':'audio-pcm','format':{'sample_format':'s16le','sample_rate':{'num':'8000','den':'1'},'channels':'1','channel_layout':'mono'},'expected_bytes':'2','session_max_bytes':'8'},
 {'token':'preview-video','class':'preview.endpoint','direction':'provider-to-client','transport':'pipe','media_kind':'video-frames','format':{'pixel_format':'rgb24','width':'1','height':'1','frame_rate':{'num':'1','den':'1'}},'expected_bytes':'3','session_max_bytes':'12'}]
def emit(value): os.write(event,(json.dumps(value,separators=(',',':'))+'\n').encode())
emit({'schema':'synapse.video.preview-open-result/v1','request_id':request,'sequence':'1','provider':provider,'session_id':session,'project_preimage':preimage,'accepted_range':{'domain':'container-time','start':{'num':'0','den':'1'},'end':{'num':'1','den':'1'}},'endpoints':endpoints,'deadline':{'wall_time_seconds':'10'}})
emit({'schema':'synapse.video.preview-event/v1','request_id':request,'session_id':session,'sequence':'2','event_kind':'state','state':'ready','position':{'domain':'container-time','value':{'num':'0','den':'1'}},'details':{'reason':'opened'}})
stream=os.fdopen(os.dup(control),'rb',buffering=0)
play=json.loads(stream.readline()); assert play['action']=='play'
emit({'schema':'synapse.video.preview-event/v1','request_id':request,'session_id':session,'sequence':'3','event_kind':'state','state':'playing','position':{'domain':'container-time','value':{'num':'0','den':'1'}},'details':{'reason':'play'}})
os.write(video,b'\x10\x20\x30'); os.write(audio,b'\x00\x00')
emit({'schema':'synapse.video.preview-event/v1','request_id':request,'session_id':session,'sequence':'4','event_kind':'end','state':'ended','position':{'domain':'container-time','value':{'num':'1','den':'1'}},'details':{'reason':'range-end'}})
close=json.loads(stream.readline()); assert close['action']=='close'
emit({'schema':'synapse.video.preview-event/v1','request_id':request,'session_id':session,'sequence':'5','event_kind':'state','state':'closing','position':{'domain':'container-time','value':{'num':'1','den':'1'}},'details':{'reason':'client-close'}})
receipt={'schema':'synapse.video.preview-close-receipt/v1','request_id':request,'provider':provider,'session_id':session,'project_preimage':preimage,'terminal_state':'closed','last_position':{'domain':'container-time','value':{'num':'1','den':'1'}},'events_summary':{'last_sequence':'5','state_events':'4','position_events':'0','cancel_acknowledged':False,'scheduled_endpoint_bytes':{'video':'3','audio':'2'},'session_max_bytes':{'video':'12','audio':'8'},'terminal_reason':'client-close'},'receipt_id':'sha256:'+'e'*64}
os.write(1,json.dumps(receipt,separators=(',',':')).encode())
)PY";
        QCOMPARE(script.write(source), source.size());
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                     | QFileDevice::ExeOwner));
        const QString lockPath = temporary.filePath(QStringLiteral("provider-lock.json"));
        QVERIFY(writePreviewLock(lockPath));

        PreviewSessionClient client(scriptPath, false);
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
        const QString revision = QStringLiteral("sha256:") + QString(64, QLatin1Char('b'));
        QVERIFY(client.openSession({QStringLiteral("preview"), QStringLiteral("playback"),
                                    QStringLiteral("--provider-lock"), lockPath}, revision));
        QTRY_COMPARE_WITH_TIMEOUT(closed.count(), 1, 10000);
        QCOMPARE(failed.count(), 0);
        QCOMPARE(opened.count(), 1);
        QVERIFY(events.count() >= 3);
        QCOMPARE(frames.count(), 1);
        const QImage frame = qvariant_cast<QImage>(frames.at(0).at(0));
        QCOMPARE(frame.size(), QSize(1, 1));
        QCOMPARE(client.lastArguments().at(0), QStringLiteral("preview"));
        QVERIFY(client.lastArguments().contains(QStringLiteral("--video-fd")));
    }
    void rejectsDuplicateMembersOnPreviewEventStream() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString scriptPath = temporary.filePath(QStringLiteral("fake-malformed-preview"));
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray source = R"PY(#!/usr/bin/python3
import os,sys

def arg(name):
    i=sys.argv.index(name)
    return int(sys.argv[i+1])
event=arg('--events-fd')
os.write(event,b'{"schema":"synapse.video.preview-open-result/v1","schema":"synapse.video.preview-open-result/v1"}\n')
)PY";
        QCOMPARE(script.write(source), source.size());
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                     | QFileDevice::ExeOwner));
        const QString lockPath = temporary.filePath(QStringLiteral("provider-lock.json"));
        QVERIFY(writePreviewLock(lockPath));
        PreviewSessionClient client(scriptPath, false);
        QSignalSpy failed(&client, &PreviewSessionClient::failed);
        const QString revision = QStringLiteral("sha256:") + QString(64, QLatin1Char('b'));
        QVERIFY(client.openSession({QStringLiteral("preview"), QStringLiteral("playback"),
                                    QStringLiteral("--provider-lock"), lockPath}, revision));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("provider.protocol-violation"));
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
