// SPDX-License-Identifier: MIT
#include "contract_client.h"
#include "cut_review_model.h"
#include "localization.h"
#include "main_window.h"
#include "preview_session_client.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

namespace {
QJsonObject reviewPlan() {
    const auto hash = [](QChar value) {
        return QStringLiteral("sha256:") + QString(64, value);
    };
    const auto point = [](const QString &num) {
        return QJsonObject{{QStringLiteral("num"), num},
                           {QStringLiteral("den"), QStringLiteral("1")}};
    };
    const auto range = [&point](const QString &domain, const QString &start,
                                const QString &end) {
        return QJsonObject{{QStringLiteral("domain"), domain},
                           {QStringLiteral("start"), point(start)},
                           {QStringLiteral("end"), point(end)}};
    };
    const QJsonArray proposals{
        QJsonObject{
            {QStringLiteral("observation_id"), hash(QLatin1Char('b'))},
            {QStringLiteral("disposition"), QStringLiteral("include")},
            {QStringLiteral("observation_range"), range(QStringLiteral("source-time"), QStringLiteral("1"), QStringLiteral("2"))},
            {QStringLiteral("proposed_removal_range"), range(QStringLiteral("source-time"), QStringLiteral("1"), QStringLiteral("2"))},
            {QStringLiteral("preview_range"), range(QStringLiteral("container-time"), QStringLiteral("0"), QStringLiteral("3"))},
        },
        QJsonObject{
            {QStringLiteral("observation_id"), hash(QLatin1Char('a'))},
            {QStringLiteral("disposition"), QStringLiteral("include")},
            {QStringLiteral("observation_range"), range(QStringLiteral("source-time"), QStringLiteral("3"), QStringLiteral("4"))},
            {QStringLiteral("proposed_removal_range"), range(QStringLiteral("source-time"), QStringLiteral("3"), QStringLiteral("4"))},
            {QStringLiteral("preview_range"), range(QStringLiteral("container-time"), QStringLiteral("2"), QStringLiteral("5"))},
        },
    };
    const QJsonObject review{
        {QStringLiteral("schema"), QStringLiteral("synapse.video.silence-review-summary/v1")},
        {QStringLiteral("analysis_plan_id"), hash(QLatin1Char('c'))},
        {QStringLiteral("decision_id"), hash(QLatin1Char('d'))},
        {QStringLiteral("selection_policy"), QStringLiteral("explicit-all-observations")},
        {QStringLiteral("proposals"), proposals},
    };
    return {
        {QStringLiteral("schema"), QStringLiteral("synapse.video.timeline-edit-plan/v1")},
        {QStringLiteral("request_id"), QStringLiteral("request:test")},
        {QStringLiteral("plan_id"), hash(QLatin1Char('e'))},
        {QStringLiteral("plan"), QJsonObject{
            {QStringLiteral("review"), review},
            {QStringLiteral("project_preimage"), QJsonObject{
                {QStringLiteral("project_id"), QStringLiteral("project:test")},
                {QStringLiteral("revision_id"), hash(QLatin1Char('f'))},
                {QStringLiteral("content_id"), hash(QLatin1Char('0'))},
            }},
        }},
    };
}

bool writePreviewLock(const QString &path) {
    const QString providerHash = QStringLiteral("sha256:") + QString(64, QLatin1Char('d'));
    const QJsonObject engine{
        {QStringLiteral("engine_id"), QStringLiteral("org.ffmpeg.ffmpeg")},
        {QStringLiteral("version"), QStringLiteral("n9.0")},
        {QStringLiteral("binary_sha256"), QStringLiteral("sha256:") + QString(64, QLatin1Char('a'))},
        {QStringLiteral("configuration_sha256"), QStringLiteral("sha256:") + QString(64, QLatin1Char('b'))},
        {QStringLiteral("runtime_closure_sha256"), QStringLiteral("sha256:") + QString(64, QLatin1Char('c'))},
        {QStringLiteral("adapter_profile_ids"), QJsonArray{
            QStringLiteral("ffmpeg.preview.decode-v1"),
            QStringLiteral("ffmpeg.timeline-waveform.s16-peak-512-v1"),
        }},
    };
    const QJsonObject provider{
        {QStringLiteral("role_id"), QStringLiteral("provider.preview")},
        {QStringLiteral("provider_id"), QStringLiteral("org.synapse.video.preview")},
        {QStringLiteral("version"), QStringLiteral("0.1.0-dev3")},
        {QStringLiteral("binary_sha256"), providerHash},
        {QStringLiteral("build_id"), QStringLiteral("build:") + QString(64, QLatin1Char('d'))},
        {QStringLiteral("build_sha256"), providerHash},
        {QStringLiteral("capability_ids"), QJsonArray{
            QStringLiteral("preview.playback"), QStringLiteral("runtime.sandbox")}},
        {QStringLiteral("operation_ids"), QJsonArray{}},
        {QStringLiteral("request_schemas"), QJsonArray{QStringLiteral("synapse.video.preview-open-request/v1")}},
        {QStringLiteral("result_schemas"), QJsonArray{QStringLiteral("synapse.video.preview-close-receipt/v1")}},
        {QStringLiteral("binding_classes"), QJsonArray{QStringLiteral("preview.endpoint")}},
        {QStringLiteral("effective_limits"), QJsonObject{}},
        {QStringLiteral("engine"), engine},
        {QStringLiteral("qualification_record_ids"), QJsonArray{
            QStringLiteral("sha256:61174393c9f98e075f35c033633bc52239623eaf89a783a190ac829201fadb43"),
            QStringLiteral("sha256:c9c09f797fdb4d284bbc8c74baf576211c842c3c68022533b1615d41ca7d0eff")}},
    };
    const QJsonObject sandboxProfile{
        {QStringLiteral("major"), QStringLiteral("1")},
        {QStringLiteral("platform"), QStringLiteral("linux")},
        {QStringLiteral("cgroup_manager"), QStringLiteral("systemd-user-scope-v1")},
        {QStringLiteral("memory_max_bytes"), QStringLiteral("1073741824")},
        {QStringLiteral("memory_swap_max_bytes"), QStringLiteral("0")},
        {QStringLiteral("tasks_max"), QStringLiteral("64")},
        {QStringLiteral("cpu_quota_percent"), QStringLiteral("800")},
        {QStringLiteral("network"), QStringLiteral("private-namespace")},
        {QStringLiteral("root_filesystem"), QStringLiteral("host-read-only")},
        {QStringLiteral("writable_authority"), QStringLiteral("inherited-descriptors-only")},
        {QStringLiteral("temporary_filesystem"), QStringLiteral("private-tmpfs")},
        {QStringLiteral("runtime_filesystem"), QStringLiteral("private-tmpfs")},
        {QStringLiteral("namespaces"), QJsonArray{
            QStringLiteral("cgroup"), QStringLiteral("ipc"), QStringLiteral("mount"),
            QStringLiteral("network"), QStringLiteral("pid"), QStringLiteral("user"),
            QStringLiteral("uts")}},
        {QStringLiteral("capabilities"), QStringLiteral("drop-all")},
        {QStringLiteral("no_new_privileges"), true},
        {QStringLiteral("parent_death"), QStringLiteral("kill")},
        {QStringLiteral("scope_kill_mode"), QStringLiteral("control-group")},
    };
    const auto sandboxTool = [](const QString &id, QChar marker) {
        const QString digest = QStringLiteral("sha256:") + QString(64, marker);
        return QJsonObject{
            {QStringLiteral("tool_id"), id},
            {QStringLiteral("version"), QStringLiteral("test-version")},
            {QStringLiteral("binary_sha256"), digest},
            {QStringLiteral("version_text_sha256"), digest},
            {QStringLiteral("runtime_closure_sha256"), digest},
        };
    };
    const QJsonObject sandbox{
        {QStringLiteral("profile_id"), QStringLiteral("org.synapse.video.sandbox.provider-bounded-v1")},
        {QStringLiteral("profile_revision_id"), QStringLiteral("sha256:1568b2638d15ee08988f12d2acec5ae81b9ebf07996b17a4b9ff6685859e1f5d")},
        {QStringLiteral("profile"), sandboxProfile},
        {QStringLiteral("tools"), QJsonArray{
            sandboxTool(QStringLiteral("org.containers.bubblewrap"), QLatin1Char('3')),
            sandboxTool(QStringLiteral("org.freedesktop.systemd-run"), QLatin1Char('4'))}},
    };
    const QJsonObject payload{
        {QStringLiteral("profile_id"), QStringLiteral("org.synapse.video.profile.test")},
        {QStringLiteral("profile_revision_id"), QStringLiteral("sha256:") + QString(64, QLatin1Char('1'))},
        {QStringLiteral("platform"), QStringLiteral("linux")},
        {QStringLiteral("architecture"), QStringLiteral("x86_64")},
        {QStringLiteral("baseline"), QStringLiteral("x86-64-baseline")},
        {QStringLiteral("providers"), QJsonArray{provider}},
        {QStringLiteral("effective_budgets"), QJsonObject{}},
        {QStringLiteral("sandbox"), sandbox},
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
    void projectsExactReleaseRefusalRule() {
        QJsonObject document; QString code; QString message; bool reconcile = false;
        const QByteArray data = R"({"schema":"synapse.video.error/v1","code":"media.profile-unsupported","message":"Unsupported source","retry":"never","commit_state":"not-committed","details":[{"kind":"release-media-rule","value":"input.frame-rate"}]})";
        QVERIFY(!ContractClient::validateTerminal(
            data, QStringLiteral("synapse.video.media-inspect-result/v1"),
            &document, &code, &message, &reconcile));
        QCOMPARE(code, QStringLiteral("media.profile-unsupported"));
        QVERIFY(message.contains(QStringLiteral("input.frame-rate")));
        QVERIFY(!reconcile);
    }
    void rejectsMalformedProviderTimelineOverview() {
        TimelineOverviewWidget widget;
        const QJsonObject malformedOverview{{QStringLiteral("unexpected"), true}};
        const QString overviewId = QStringLiteral("sha256:")
            + QString::fromLatin1(QCryptographicHash::hash(
                QJsonDocument(malformedOverview).toJson(QJsonDocument::Compact),
                QCryptographicHash::Sha256).toHex());
        const QJsonObject document{
            {QStringLiteral("schema"), QStringLiteral("synapse.video.timeline-overview/v1")},
            {QStringLiteral("request_id"), QStringLiteral("request:overview-test")},
            {QStringLiteral("overview_id"), overviewId},
            {QStringLiteral("overview"), malformedOverview},
        };
        QString error;
        const QJsonObject projectPreimage{
            {QStringLiteral("project_id"), QStringLiteral("project:test")},
            {QStringLiteral("revision_id"),
             QStringLiteral("sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")},
            {QStringLiteral("content_id"),
             QStringLiteral("sha256:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")},
        };
        const QJsonObject sourcePreimage{
            {QStringLiteral("id"), QStringLiteral("source:test")},
            {QStringLiteral("content_sha256"),
             QStringLiteral("sha256:cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc")},
            {QStringLiteral("size_bytes"), QStringLiteral("1")},
        };
        QVERIFY(!widget.setOverview(document, projectPreimage, sourcePreimage, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!widget.ready());
        QCOMPARE(widget.property("overviewReady").toBool(), false);
    }
    void materializesBoundedReviewIntentWithoutOverwrite() {
        CutReviewModel model;
        QString error;
        QVERIFY(model.loadPlan(reviewPlan(), &error));
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(model.hasIncludedProposal());
        QVERIFY(!model.dirty());
        const QModelIndex second = model.index(1, CutReviewModel::Include);
        QVERIFY(model.setData(second, Qt::Unchecked, Qt::CheckStateRole));
        QVERIFY(model.dirty());
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString path = temporary.filePath(QStringLiteral("review-intent.json"));
        QVERIFY(model.writeIntent(path, &error));
        QVERIFY(!model.writeIntent(path, &error));
        QFile file(path);
        QCOMPARE(file.permissions() & (QFileDevice::ReadGroup | QFileDevice::WriteGroup
                                       | QFileDevice::ReadOther | QFileDevice::WriteOther),
                 QFileDevice::Permissions{});
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject intent;
        QVERIFY(ContractClient::parseStrictObject(file.readAll(), &intent, &error));
        QCOMPARE(intent.value(QStringLiteral("schema")).toString(),
                 QStringLiteral("synapse.video.silence-review-intent/v1"));
        const QJsonArray selections = intent.value(QStringLiteral("selections")).toArray();
        QCOMPARE(selections.size(), 2);
        QVERIFY(selections.at(0).toObject().value(QStringLiteral("observation_id")).toString()
                < selections.at(1).toObject().value(QStringLiteral("observation_id")).toString());
        const QSet<QString> dispositions{
            selections.at(0).toObject().value(QStringLiteral("disposition")).toString(),
            selections.at(1).toObject().value(QStringLiteral("disposition")).toString(),
        };
        const QSet<QString> expectedDispositions{
            QStringLiteral("include"), QStringLiteral("exclude"),
        };
        QCOMPARE(dispositions, expectedDispositions);
    }
    void consumesProgressAndSendsExactCancellation() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString scriptPath = temporary.filePath(QStringLiteral("fake-controlled-facade"));
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray source = R"PY(#!/usr/bin/python3
import json,os,sys

def value(name):
    index=sys.argv.index(name)
    return sys.argv[index+1]
events=int(value('--events-fd')); control=int(value('--control-fd')); request=value('--request-id')
def emit(document):
    os.write(events,(json.dumps(document,separators=(',',':'))+'\n').encode())
emit({'schema':'synapse.video.progress/v1','request_id':request,'sequence':'1','event_kind':'phase','phase':'fixture.wait'})
os.set_blocking(control,True)
record=json.loads(os.fdopen(os.dup(control),'rb',buffering=0).readline())
assert record['schema']=='synapse.video.cancel/v1' and record['request_id']==request
emit({'schema':'synapse.video.cancel-ack/v1','request_id':request,'cancel_id':record['cancel_id'],'sequence':'2','commit_phase':'before-commit'})
terminal={'schema':'synapse.video.error/v1','request_id':request,'apply_id':None,'provider':None,'code':'cancelled','category':'cancelled','message':'Cancelled','retry':'never','commit_state':'not-committed','details':[],'diagnostics_ref':None}
os.write(1,json.dumps(terminal,separators=(',',':')).encode())
raise SystemExit(8)
)PY";
        QCOMPARE(script.write(source), source.size());
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                     | QFileDevice::ExeOwner));
        ContractClient client(scriptPath);
        QSignalSpy progress(&client, &ContractClient::progressEvent);
        QSignalSpy acknowledged(&client, &ContractClient::cancellationAcknowledged);
        QSignalSpy failed(&client, &ContractClient::failed);
        connect(&client, &ContractClient::progressEvent, &client,
                [&client](const QJsonObject &) { QVERIFY(client.requestCancel()); });
        QVERIFY(client.invoke({QStringLiteral("capabilities"), QStringLiteral("--provider-lock"),
                               QStringLiteral("/unused")},
                              QStringLiteral("synapse.video.facade-capabilities/v1")));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
        QCOMPARE(progress.count(), 1);
        QCOMPARE(acknowledged.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("cancelled"));
        QVERIFY(!failed.at(0).at(2).toBool());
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
provider={'role_id':'provider.preview','provider_id':'org.synapse.video.preview','version':'0.1.0-dev3','binary_sha256':'sha256:'+'d'*64,'build_id':'build:'+'d'*64,'engine':{'engine_id':'org.ffmpeg.ffmpeg','version':'n9.0','binary_sha256':'sha256:'+'a'*64,'configuration_sha256':'sha256:'+'b'*64,'runtime_closure_sha256':'sha256:'+'c'*64,'adapter_profile_ids':['ffmpeg.preview.decode-v1','ffmpeg.timeline-waveform.s16-peak-512-v1']}}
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
    void rejectsUnrecognizedSandboxQualificationRecord() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString lockPath = temporary.filePath(QStringLiteral("provider-lock.json"));
        QVERIFY(writePreviewLock(lockPath));

        QFile file(lockPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject outer = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QJsonObject lock = outer.value(QStringLiteral("lock")).toObject();
        QJsonArray providers = lock.value(QStringLiteral("providers")).toArray();
        QCOMPARE(providers.size(), 1);
        QJsonObject provider = providers.at(0).toObject();
        QJsonArray qualifications =
            provider.value(QStringLiteral("qualification_record_ids")).toArray();
        QCOMPARE(qualifications.size(), 2);
        qualifications[0] = QStringLiteral("sha256:") + QString(64, QLatin1Char('f'));
        provider.insert(QStringLiteral("qualification_record_ids"), qualifications);
        providers[0] = provider;
        lock.insert(QStringLiteral("providers"), providers);
        outer.insert(QStringLiteral("lock"), lock);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(file.write(QJsonDocument(outer).toJson(QJsonDocument::Compact)) > 0);
        file.close();

        PreviewSessionClient client(QStringLiteral("/usr/bin/false"), false);
        const QString revision = QStringLiteral("sha256:") + QString(64, QLatin1Char('b'));
        QVERIFY(!client.openSession({QStringLiteral("preview"), QStringLiteral("playback"),
                                     QStringLiteral("--provider-lock"), lockPath}, revision));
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
    void drivesGuidedReviewAndProviderSideReplan() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString sourcePath = temporary.filePath(QStringLiteral("source.mkv"));
        const QString lockPath = temporary.filePath(QStringLiteral("provider-lock.json"));
        const QString projectPath = temporary.filePath(QStringLiteral("project"));
        QVERIFY(QDir().mkdir(projectPath));
        for (const QString &path : {sourcePath, lockPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QVERIFY(file.write("fixture") > 0);
        }
        const QString planPath = temporary.filePath(QStringLiteral("plan.json"));
        QFile planFile(planPath);
        QVERIFY(planFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(planFile.write(QJsonDocument(reviewPlan()).toJson(QJsonDocument::Compact)) > 0);
        planFile.close();

        const QString scriptPath = temporary.filePath(QStringLiteral("fake-guided-facade"));
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray fake = R"PY(#!/usr/bin/python3
import json,os,sys

def value(name):
    index=sys.argv.index(name)
    return sys.argv[index+1]
request=value('--request-id'); events=int(value('--events-fd'))
def emit(sequence,phase):
    value={'schema':'synapse.video.progress/v1','request_id':request,'sequence':str(sequence),'event_kind':'phase','phase':phase}
    os.write(events,(json.dumps(value,separators=(',',':'))+'\n').encode())
emit(1,'facade.start')
if sys.argv[1:3] == ['project','init']:
    source_hash='f16d05ec6b29248d2c61adb1e9263f78e4f7bace1b955014a2d17872cfe4064d'
    terminal={'schema':'synapse.video.project-init-receipt/v1','request_id':request,'project_id':'project:video','revision_id':'sha256:'+'f'*64,'content_id':'sha256:'+'e'*64,'source_preimage':{'id':'source:'+source_hash,'content_sha256':'sha256:'+source_hash,'size_bytes':'7'}}
elif sys.argv[1:3] in (['silence-cut','plan'],['silence-cut','replan']):
    with open(os.path.join(os.path.dirname(__file__),'plan.json'),'r',encoding='utf-8') as stream:
        terminal=json.load(stream)
    terminal['request_id']=request
else:
    raise SystemExit(9)
emit(2,'facade.complete')
os.write(1,json.dumps(terminal,separators=(',',':')).encode())
)PY";
        QCOMPARE(script.write(fake), fake.size());
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                     | QFileDevice::ExeOwner));

        MainWindow window(scriptPath);
        window.findChild<QLineEdit *>(QStringLiteral("sourcePath"))->setText(sourcePath);
        window.findChild<QLineEdit *>(QStringLiteral("projectRoot"))->setText(projectPath);
        window.findChild<QLineEdit *>(QStringLiteral("providerLock"))->setText(lockPath);
        auto *mediaProfile = window.findChild<QComboBox *>(QStringLiteral("mediaProfile"));
        QVERIFY(mediaProfile);
        mediaProfile->setCurrentIndex(mediaProfile->findData(QStringLiteral("development")));
        auto *initialize = window.findChild<QPushButton *>(QStringLiteral("initializeProject"));
        auto *plan = window.findChild<QPushButton *>(QStringLiteral("planSilenceCut"));
        auto *replan = window.findChild<QPushButton *>(QStringLiteral("replanSelection"));
        auto *apply = window.findChild<QPushButton *>(QStringLiteral("applyTimeline"));
        auto *table = window.findChild<QTableView *>(QStringLiteral("cutReviewTable"));
        QVERIFY(initialize && plan && replan && apply && table);
        QTest::mouseClick(initialize, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(plan->isEnabled(), 10000);
        QTest::mouseClick(plan, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 2, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 10000);
        const QModelIndex decision = table->model()->index(0, CutReviewModel::Include);
        QVERIFY(table->model()->setData(decision, Qt::Unchecked, Qt::CheckStateRole));
        QVERIFY(!apply->isEnabled());
        QVERIFY(replan->isEnabled());
        QTest::mouseClick(replan, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 10000);
        QVERIFY(!replan->isEnabled());
    }
    void qualifiesReleaseProfileBeforeProjectInitialization() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString sourcePath = temporary.filePath(QStringLiteral("source.mp4"));
        const QString lockPath = temporary.filePath(QStringLiteral("provider-lock.json"));
        const QString projectPath = temporary.filePath(QStringLiteral("project"));
        QVERIFY(QDir().mkdir(projectPath));
        for (const QString &path : {sourcePath, lockPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QVERIFY(file.write("fixture") > 0);
        }
        const QString scriptPath = temporary.filePath(QStringLiteral("fake-release-facade"));
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray fake = R"PY(#!/usr/bin/python3
import json,os,sys

def value(name):
    return sys.argv[sys.argv.index(name)+1]
request=value('--request-id')
preimage={'id':'source:'+'a'*64,'content_sha256':'sha256:'+'a'*64,'size_bytes':'7'}
if sys.argv[1:3] == ['source','inspect']:
    assert value('--media-profile') == 'release-v1'
    terminal={'schema':'synapse.video.media-inspect-result/v1','request_id':request,'inspection_id':'sha256:'+'b'*64,'source_preimage':preimage,'media_profile':{'profile_id':'org.synapse.video.media-profile.silence-cut-release','profile_revision_id':'sha256:e55b87ad4bd136bbcf2d8161ef593e31c2a2a1ec8d13e2e662415e10b716c10e','combination_id':'input.mp4-h264-aac-cfr-v1'}}
elif sys.argv[1:3] == ['project','init']:
    assert value('--media-profile') == 'release-v1'
    terminal={'schema':'synapse.video.project-init-receipt/v1','request_id':request,'project_id':'project:video','revision_id':'sha256:'+'c'*64,'content_id':'sha256:'+'d'*64,'source_preimage':preimage,'commit_state':'committed','durability':'verified'}
else:
    raise SystemExit(9)
os.write(1,json.dumps(terminal,separators=(',',':')).encode())
)PY";
        QCOMPARE(script.write(fake), fake.size());
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                     | QFileDevice::ExeOwner));

        MainWindow window(scriptPath);
        window.findChild<QLineEdit *>(QStringLiteral("sourcePath"))->setText(sourcePath);
        window.findChild<QLineEdit *>(QStringLiteral("projectRoot"))->setText(projectPath);
        window.findChild<QLineEdit *>(QStringLiteral("providerLock"))->setText(lockPath);
        auto *profile = window.findChild<QComboBox *>(QStringLiteral("mediaProfile"));
        auto *status = window.findChild<QLabel *>(QStringLiteral("mediaProfileStatus"));
        auto *initialize = window.findChild<QPushButton *>(QStringLiteral("initializeProject"));
        auto *plan = window.findChild<QPushButton *>(QStringLiteral("planSilenceCut"));
        QVERIFY(profile && status && initialize && plan);
        QCOMPARE(profile->currentData().toString(), QStringLiteral("release-v1"));
        QTest::mouseClick(initialize, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(plan->isEnabled(), 10000);
        QVERIFY(!profile->isEnabled());
        QVERIFY(status->text().contains(QStringLiteral(
            "sha256:e55b87ad4bd136bbcf2d8161ef593e31c2a2a1ec8d13e2e662415e10b716c10e")));
    }
    void constructsWindowWithoutMediaAuthority() {
        MainWindow window(QStringLiteral("/bin/true"));
        QVERIFY(window.smokeReady());
        QVERIFY(window.findChild<QObject *>(QStringLiteral("planSilenceCut")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("loadTimelineOverview")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("timelineOverview")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("replanSelection")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("previewProposal")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("cancelOperation")));
        QVERIFY(window.findChild<QObject *>(QStringLiteral("reconcileWrite")));
        const auto *source = window.findChild<QLineEdit *>(QStringLiteral("sourcePath"));
        const auto *review = window.findChild<QTableView *>(QStringLiteral("cutReviewTable"));
        const auto *overview = window.findChild<QWidget *>(QStringLiteral("timelineOverview"));
        const auto *profile = window.findChild<QComboBox *>(QStringLiteral("mediaProfile"));
        const auto *lossConsent = window.findChild<QCheckBox *>(QStringLiteral("lossConsent"));
        QVERIFY(source);
        QVERIFY(review);
        QVERIFY(overview);
        QVERIFY(profile);
        QVERIFY(lossConsent);
        QCOMPARE(profile->currentData().toString(), QStringLiteral("release-v1"));
        QVERIFY(!source->accessibleName().isEmpty());
        QVERIFY(!review->accessibleName().isEmpty());
        QVERIFY(!review->accessibleDescription().isEmpty());
        QVERIFY(!overview->accessibleName().isEmpty());
        QVERIFY(!overview->accessibleDescription().isEmpty());
        QVERIFY(!lossConsent->accessibleName().isEmpty());
        QVERIFY(!lossConsent->isEnabled());
    }
    void projectsArabicAsRightToLeftWithoutChangingAuthority() {
        Localization localization;
        QVERIFY(localization.install(*qApp, QStringLiteral("ar")));
        QCOMPARE(localization.activeLocale(), QStringLiteral("ar"));
        QCOMPARE(qApp->layoutDirection(), Qt::RightToLeft);
        MainWindow window(QStringLiteral("/bin/true"));
        QCOMPARE(window.layoutDirection(), Qt::RightToLeft);
        qApp->setLayoutDirection(Qt::LeftToRight);
    }
};

QTEST_MAIN(ContractClientTest)
#include "test_contract_client.moc"
