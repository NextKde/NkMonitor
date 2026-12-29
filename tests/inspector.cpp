#include "inspector.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

class InspectorChecks : public QObject {
    Q_OBJECT
    static QString named(const Monitor &m, const QString &name){
        for(int i=0;i<m.rowCount();++i)if(m.index(i).data().toString()==name)
            return m.index(i).data(Monitor::Key).toString();
        return {};
    }
private slots:
    void demoGuard(){
        Monitor m(true,false);
        Inspector sheet(m);
        m.start(Cpu,true);
        const auto count=m.rowCount();
        for(const auto &name:QStringList{"systemd","NkMonitor","NetworkManager"}){
            m.select(named(m,name));QVERIFY(sheet.open(true));
            QVERIFY(!sheet.permitted());
            QCOMPARE(sheet.reason(),name=="NetworkManager"?"denied":"protected");
            sheet.ask(true);sheet.confirm();sheet.dismiss();QCOMPARE(m.rowCount(),count);
        }
        const auto firefox=named(m,"Firefox");
        const auto mail=named(m,"NkMail");
        m.select(firefox);QVERIFY(sheet.open());
        QCOMPARE(sheet.values()["name"].toString(),"Firefox");
        QCOMPARE(sheet.mode(),"details");
        sheet.confirm();QCOMPARE(m.rowCount(),count);
        sheet.ask(false);QCOMPARE(sheet.mode(),"quit");sheet.dismiss();
        sheet.confirm();QCOMPARE(m.rowCount(),count);
        QVERIFY(sheet.open(true));sheet.ask(true);
        QCOMPARE(sheet.mode(),"force");
        m.select(mail);
        QVERIFY(!sheet.permitted());QCOMPARE(sheet.reason(),"gone");
        sheet.confirm();sheet.dismiss();QCOMPARE(m.rowCount(),count);
        m.select(firefox);
        QVERIFY(sheet.open(true));
        sheet.confirm();QCOMPARE(sheet.reason(),"demoQuit");
        sheet.confirm();sheet.dismiss();
        QCOMPARE(m.rowCount(),count-1);m.refresh();QVERIFY(named(m,"Firefox").isEmpty());
        m.select(mail);QVERIFY(sheet.open(true));
        sheet.ask(true);sheet.confirm();QCOMPARE(sheet.reason(),"demoForce");
        sheet.dismiss();
        m.switchPage(Memory);QCOMPARE(m.rowCount(),count-2);
        m.switchPage(Network);m.step(1);QVERIFY(!sheet.open(true));
        QCOMPARE(sheet.reads(),0);
    }
    void mineScope(){
        Monitor m(true,true);m.start(Cpu,true);auto count=m.rowCount();
        m.toggleMine();QVERIFY(m.rowCount()<count);QVERIFY(m.rowCount()>0);
        QVERIFY(named(m,"systemd").isEmpty());QVERIFY(!named(m,"NkMail").isEmpty());
        m.toggleMine();QCOMPARE(m.rowCount(),count);
        QTemporaryDir root;QDir d(root.path());QVERIFY(d.mkdir("701"));
        QFile stat(d.filePath("701/stat"));QVERIFY(stat.open(QIODevice::WriteOnly));
        stat.write("701 (sample) S 0 0 0 0 0 0 0 0 0 0 1 5 0 0 20 0 3 0 100 65536 7 0 0\n");stat.close();
        Sampler sampler(root.path().toUtf8());
        auto missing=sampler.take(Cpu,1000000000,true);
        QCOMPARE(missing.rows.size(),1);QVERIFY(!missing.rows.first().userConfirmed);
        QFile status(d.filePath("701/status"));QVERIFY(status.open(QIODevice::WriteOnly));
        status.write("Name:\tsample\nUid:\t2001\t2002\t2003\t2004\n");status.close();
        auto verified=sampler.take(Cpu,2000000000,true);
        QVERIFY(verified.rows.first().userConfirmed);QCOMPARE(verified.rows.first().uid,2002u);
        QVERIFY(!sampler.take(Cpu,3000000000,false).rows.first().userConfirmed);
    }
    void actualSelfCannotQuit(){
        Monitor m(false,false); Inspector sheet(m);
        Sampler s;
        for(int n=0;n<3;++n)m.publish(s.take(Cpu));
        QCOMPARE(sheet.reads(),0);
        for(int i=0;i<m.rowCount();++i)if(m.index(i).data(Monitor::Cells).toStringList().at(7).toInt()==::getpid())
            m.select(m.index(i).data(Monitor::Key).toString());
        QVERIFY(!m.selected().isEmpty());QVERIFY(sheet.open());
        QTRY_VERIFY_WITH_TIMEOUT(sheet.reason()!="loading",2500);
        QCOMPARE(sheet.reason(),"protected");QVERIFY(!sheet.permitted());
        QVERIFY(sheet.values()["started"].toString()!="—");
        QVERIFY(sheet.values()["rss"].toString()!="—");
        QVERIFY(sheet.values()["read"].toString()!="—");
        sheet.ask(true);sheet.confirm();sheet.dismiss();
        const int n=sheet.reads();m.publish(s.take(Cpu));QCOMPARE(sheet.reads(),n);
    }
    void ownedChild_data(){
        QTest::addColumn<bool>("force");
        QTest::newRow("request")<<false;QTest::newRow("force")<<true;
    }
    void ownedChild(){
        QFETCH(bool,force);
        // Only this freshly created, non-privileged fixture can be selected.
        QProcess child;
        child.start("/bin/sleep",{"4"});
        QVERIFY(child.waitForStarted(2500));
        const auto pid=child.processId();
        QVERIFY(pid>1 && pid!=::getpid());
        Sampler sampler;Snapshot s=sampler.take(Cpu);
        s.rows.removeIf([&](const Process &p){return p.pid!=pid;});
        QCOMPARE(s.rows.size(),1);
        const auto original=s.rows.first();
        QCOMPARE(original.pid,pid);QCOMPARE(original.name,"sleep");
        QVERIFY(child.state()==QProcess::Running);
        Monitor m(false,false);Inspector sheet(m);
        s.rows[0].start+=1;
        s.rows[0].key=QString::number(pid)+":"+QString::number(s.rows[0].start);
        m.publish(s);m.select(s.rows.first().key);QVERIFY(sheet.open(true));
        QTRY_VERIFY_WITH_TIMEOUT(sheet.reason()!="loading",1500);
        QCOMPARE(sheet.reason(),"gone");QVERIFY(!sheet.permitted());
        sheet.confirm();sheet.dismiss();QVERIFY(child.state()==QProcess::Running);
        s.rows[0]=original;
        m.publish(s);m.select(original.key);QVERIFY(sheet.open(true));
        QTRY_VERIFY_WITH_TIMEOUT(sheet.reason()!="loading",1500);
        if(!sheet.permitted()){
            QVERIFY(sheet.reason()=="unsupported" || sheet.reason()=="denied");
            sheet.confirm();QVERIFY(child.state()==QProcess::Running);
            QVERIFY(child.waitForFinished(6000));QCOMPARE(child.exitStatus(),QProcess::NormalExit);
            QSKIP("pidfd not available. Disabled state and natural child exit verified.");
        }
        sheet.dismiss();sheet.confirm();QVERIFY(child.state()==QProcess::Running);
        QVERIFY(sheet.open(true));QTRY_VERIFY_WITH_TIMEOUT(sheet.permitted(),1500);
        if(force)sheet.ask(true);
        QCOMPARE(sheet.mode(),force?"force":"quit");
        QCOMPARE(child.processId(),pid);
        QVERIFY(child.state()==QProcess::Running);
        sheet.confirm();sheet.confirm();
        QTRY_VERIFY_WITH_TIMEOUT(sheet.mode()=="result",1500);
        QCOMPARE(sheet.reason(),force?"forced":"sent");
        if(child.state()!=QProcess::NotRunning)QVERIFY(child.waitForFinished(1500));
        QCOMPARE(child.exitStatus(),QProcess::CrashExit);
        QCOMPARE(child.exitCode(),force?9:15);
    }
};
QTEST_GUILESS_MAIN(InspectorChecks)
#include "inspector.moc"
