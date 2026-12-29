#include "inspector.h"
#include "readerprotocol.h"
#include <QAbstractItemModelTester>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>
#include <unistd.h>

class ReaderChecks : public QObject {
    Q_OBJECT
private:
    QTemporaryDir session{"/tmp/nkmon-XXXXXX"};
    QByteArray previous;
    static Snapshot fixture(){
        Process p;
        p.name="example";p.pid=736;p.start=98457364672ull;p.key="736:98457364672";
        p.cpu=17.6;p.threads=18;p.uid=uint(geteuid());p.owner="tester";p.userConfirmed=true;
        p.state='S';p.nice=-5;p.resident=786975321;p.read=12345678909876LL;
        Snapshot s;s.rows={p};s.summary={{"count",1},{"user",32.5},{"system",20.0},{"idle",47.5}};
        s.lower=32.5;s.upper=20.;return s;
    }
private slots:
    void initTestCase(){
        QVERIFY(session.isValid());
        previous=qgetenv("XDG_RUNTIME_DIR");qputenv("XDG_RUNTIME_DIR",session.path().toLocal8Bit());
    }
    void cleanupTestCase(){
        if(previous.isNull())qunsetenv("XDG_RUNTIME_DIR");else qputenv("XDG_RUNTIME_DIR",previous);
    }
    void boundedMessages(){
        auto s=fixture();Snapshot out;
        const auto blob=Reader::encode(s);
        QVERIFY(!blob.isEmpty());QVERIFY(Reader::decode(blob,Cpu,out));
        QCOMPARE(out.rows,s.rows);QCOMPARE(out.summary["count"].toInt(),1);
        for(int i=0;i<blob.size();++i)QVERIFY(!Reader::decode(blob.first(i),Cpu,out));
        QVERIFY(!Reader::decode(blob+"!",Cpu,out));QVERIFY(!Reader::decode(blob,Memory,out));
        auto corrupt=blob;corrupt[0]=0;QVERIFY(!Reader::decode(corrupt,Cpu,out));
        QVERIFY(!Reader::decode(QByteArray(Reader::MaxPayload+1,'a'),Cpu,out));
        auto altered=s;altered.rows[0].key="736:1";QVERIFY(!Reader::decode(Reader::encode(altered),Cpu,out));
        altered=s;altered.rows<<s.rows[0];QVERIFY(!Reader::decode(Reader::encode(altered),Cpu,out));
        altered=s;altered.rows[0].name=QString(540,'x');QVERIFY(Reader::encode(altered).isEmpty());
        altered=s;altered.rows[0].name="bad\nname";QVERIFY(Reader::decode(Reader::encode(altered),Cpu,out));
        QVERIFY(!out.rows.first().name.contains('\n'));
        s.failed=true;QVERIFY(Reader::encode(s).isEmpty());
    }
    void linuxCounters(){
        Sampler input;
        for(int page:{Cpu,Memory,Disk,Network,Energy}){
            auto s=input.take(page,0,true);
            if(s.failed){QVERIFY(Reader::encode(s).isEmpty());continue;}
            Snapshot out;QVERIFY(Reader::decode(Reader::encode(s),page,out));
            QCOMPARE(out.page,page);QCOMPARE(out.rows.size(),s.rows.size());
            QCOMPARE(out.devices.size(),s.devices.size());
            for(int i=0;i<out.rows.size();++i){
                const auto &a=out.rows.at(i),&b=s.rows.at(i);
                QVERIFY(a.key==b.key && a.pid==b.pid && a.uid==b.uid && a.start==b.start);
                QVERIFY(a.read==b.read && a.written==b.written && a.resident==b.resident);
            }
        }
    }
    void cannotAddressLocalPid(){
        Monitor m(false,false,true);Inspector i(m);
        auto s=fixture();auto &p=s.rows[0];
        p.pid=getpid();p.key=QString::number(p.pid)+":"+QString::number(p.start);
        m.publish(s);m.select(p.key);
        QVERIFY(m.readOnly());QVERIFY(!i.open(true));QVERIFY(i.open());
        QCOMPARE(i.reads(),0);QCOMPARE(i.reason(),"readOnly");QVERIFY(!i.permitted());
        i.ask(true);i.confirm();QCOMPARE(i.mode(),"details");i.dismiss();
        Snapshot gone;gone.failed=true;
        m.publish(gone);QVERIFY(m.failed());QVERIFY(m.selected().isEmpty());QCOMPARE(m.rowCount(),0);
        QSignalSpy changed(&m,&Monitor::updated);m.publish(gone);QCOMPARE(changed.size(),0);
        QCOMPARE(m.periodMs(),10000);m.publish(s);QVERIFY(!m.failed());QCOMPARE(m.periodMs(),2000);
        m.setHostReader(false);QVERIFY(!m.hostReader());QCOMPARE(m.rowCount(),0);
        QVERIFY(m.history().isEmpty());QVERIFY(m.selected().isEmpty());
    }
    void noAutomaticFallback(){
        const auto s=Reader::sample(Cpu,false);QVERIFY(s.failed);QVERIFY(s.rows.isEmpty());
        Monitor m(false,true,true);m.start(Cpu,false);
        QTRY_VERIFY_WITH_TIMEOUT(m.failed(),3500);
        QCOMPARE(m.rowCount(),0);QVERIFY(m.hostReader());QVERIFY(m.readOnly());QVERIFY(m.history().isEmpty());
    }
    void socketRoundTrip(){
        QProcess reader;
        const auto path=QCoreApplication::applicationDirPath()+"/nkmonitor-reader";
        reader.start(path,{"--serve","--idle-exit=2"});QVERIFY(reader.waitForStarted(3000));
        const bool running=reader.waitForReadyRead(250);
        Q_UNUSED(running)
        QTRY_VERIFY_WITH_TIMEOUT(reader.state()==QProcess::NotRunning ||
            QFileInfo::exists(QString::fromLocal8Bit(Reader::endpoint())),2500);
        if(reader.state()==QProcess::NotRunning && reader.exitCode()==6 &&
           qEnvironmentVariableIsSet("NKMONITOR_LOCAL_SOCKET_UNAVAILABLE"))
            QSKIP("The isolated local environment denies AF_UNIX bind. CI requires the reader round trip.");
        QVERIFY(reader.state()==QProcess::Running);
        for(int page:{Cpu,Memory,Disk,Network}){
            auto s=Reader::sample(page,true);
            QVERIFY(!s.failed);QCOMPARE(s.page,page);QVERIFY(!s.rows.isEmpty());
            if(page==Cpu){
                QVERIFY(std::any_of(s.rows.cbegin(),s.rows.cend(),[](const Process &p){return p.pid==getpid();}));
            }
        }
        QVERIFY(reader.waitForFinished(4500));QCOMPARE(reader.exitCode(),0);
        QVERIFY(Reader::sample(Cpu,false).failed);
    }
};
QTEST_GUILESS_MAIN(ReaderChecks)
#include "reader.moc"
