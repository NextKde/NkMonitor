#include "monitor.h"
#include <QAbstractItemModelTester>
#include <QDir>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>
#include <cerrno>

class Checks : public QObject {
    Q_OBJECT
    static QByteArray stat(int pid,int start, int ticks) {
        return QByteArray::number(pid)+" (a) child) S 0 0 0 0 0 0 0 0 0 0 "+QByteArray::number(ticks)
          +" 5 0 0 20 0 3 0 "+QByteArray::number(start)+" 65536 7 0 0\n";
    }
    static void write(const QString &path,const QByteArray &data){
        QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write(data),data.size());
    }
private slots:
    void statParsing() {
        Process p;
        QVERIFY(Sampler::parseStat(stat(72,123,10),p,4096));
        QCOMPARE(p.pid,72);QCOMPARE(p.start,123ULL);QCOMPARE(p.name,"a) child");
        QCOMPARE(p.threads,3);QCOMPARE(p.ticks,15ULL);QCOMPARE(p.resident,7*4096);
        QVERIFY(!Sampler::parseStat("72 (gone) R 1 2",p,4096));
        QVERIFY(!Sampler::parseStat("garbage",p,4096));
    }
    void lossAndReuse(){
        QTemporaryDir d;QVERIFY(d.isValid());
        QDir dir(d.path());QVERIFY(dir.mkdir("72"));QVERIFY(dir.mkdir("99"));
        write(dir.filePath("99/stat"),"truncated");
        write(dir.filePath("stat"),"cpu  70 0 10 20 0 0 0 0\n");
        auto path=dir.filePath("72/stat");write(path,stat(72,120,10));
        Sampler sampler(d.path().toUtf8());
        auto a=sampler.take(Cpu); QCOMPARE(a.rows.size(),1); QCOMPARE(a.rows[0].cpu,-1.);
        write(dir.filePath("stat"),"cpu  90 0 20 90 0 0 0 0\n");
        write(path,stat(72,120,14));
        auto b=sampler.take(Cpu); QCOMPARE(b.rows[0].key,a.rows[0].key);QVERIFY(b.rows[0].cpu>0);
        QCOMPARE(b.summary.value("system").toDouble(),10.0);
        QCOMPARE(b.summary.value("user").toDouble(),20.0);
        Monitor m(false,false); m.publish(a);m.select(a.rows[0].key);
        QPersistentModelIndex stable=m.index(0);
        write(path,stat(72,150,100));
        auto c=sampler.take(Cpu);
        QVERIFY(c.rows[0].key!=a.rows[0].key);QCOMPARE(c.rows[0].cpu,-1.);
        m.publish(c);QVERIFY(!stable.isValid());QVERIFY(m.selected().isEmpty());
        QVERIFY(QFile::remove(path));QVERIFY(sampler.take(Cpu).rows.empty());
        QVERIFY(Sampler(d.filePath("missing").toUtf8()).take(Cpu).failed);
    }
    void missingFieldsAndPressure(){
        QTemporaryDir d; QDir dir(d.path());QVERIFY(dir.mkdir("pressure"));
        write(dir.filePath("meminfo"),"MemTotal: 4096 kB\nMemAvailable: 1024 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n");
        Sampler s(d.path().toUtf8());auto frame=s.take(Memory);
        QCOMPARE(frame.summary["used"].toLongLong(),3072*1024);
        QCOMPARE(frame.summary["swap"].toLongLong(),0);
        QCOMPARE(frame.summary["cached"].toLongLong(),-1);
        QCOMPARE(frame.lower,-1.);
        write(dir.filePath("pressure/memory"),"some avg10=0.52 avg60=0.20 avg300=0.04 total=3500\n");
        QCOMPARE(s.take(Memory).lower,.52);
        QCOMPARE(Monitor::sizeText(-1),"—");
        QVERIFY(s.take(Network).failed);
    }
    void diskCountersAndPermissions() {
        QTemporaryDir tmp;QVERIFY(tmp.isValid());QDir d(tmp.path());
        QVERIFY(d.mkpath("72"));QVERIFY(d.mkpath("sys/dev/block/8:1"));
        write(d.filePath("sys/dev/block/8:1/partition"),"1\n");
        write(d.filePath("72/stat"),stat(72,120,10));
        auto disk=[&](int reads,int sectors){
            write(d.filePath("diskstats"),
                QByteArray("8 0 sda ")+QByteArray::number(reads)+" 0 "+QByteArray::number(sectors)+" 0 20 0 50 0 0 0 0\n"
                "8 1 sda1 10 0 50 0 50 0 400 0 0 0 0\n"
                "253 0 dm-0 2 0 900 0 300 0 750 0 0 0 0\n"
                "7 0 loop0 2 0 101 0 100 0 902 0 0 0 0\n"
                "259 1 nvme0n1p1 2 0 31 0 6 0 99 0 0 0 0\n"
                "259 0 nvme0n1 2 0 31 0 6 0 99 0 0 0 0\n"
                "8 16 sdb 2 0 -88 0 6 0 99 0 0 0 0\n"
                "8 32 sdc 2 0 9223372036854775807 0 6 0 99 0 0 0 0\n");
        };
        disk(3,40);
        Sampler sample(d.path().toUtf8(),d.filePath("sys").toUtf8());
        constexpr qint64 second=1000000000;
        auto a=sample.take(Disk,second);
        QCOMPARE(a.devices.size(),2);
        QCOMPARE(a.devices.last().name,"sda");
        QCOMPARE(a.devices.last().read,20480);
        QCOMPARE(a.devices.last().inRate,-1.);
        QCOMPARE(a.rows.size(),1);QCOMPARE(a.rows.first().read,-1);
        QCOMPARE(a.summary["readable"].toInt(),0);
        disk(7,48);
        write(d.filePath("72/io"),"read_bytes: 4096\nwrite_bytes: 8192\n");
        auto b=sample.take(Disk,3*second);
        QCOMPARE(b.devices.last().inRate,2048.);
        QCOMPARE(b.devices.last().eventsIn,2.);
        QCOMPARE(b.devices.last().outRate,0.);
        QCOMPARE(b.summary["readable"].toInt(),1);
        QCOMPARE(b.rows.first().inRate,-1.);
        write(d.filePath("72/io"),"read_bytes: 12288\nwrite_bytes: 10240\n");
        disk(1,0);
        auto c=sample.take(Disk,5*second);
        QCOMPARE(c.rows.first().inRate,4096.);QCOMPARE(c.rows.first().outRate,1024.);
        QCOMPARE(c.devices.last().inRate,-1.);
        QVERIFY(QFile::remove(d.filePath("72/io")));
        QVERIFY(QFile::remove(d.filePath("diskstats")));
        auto e=sample.take(Disk,7*second);
        QVERIFY(e.devices.isEmpty());QCOMPARE(e.rows.first().written,-1);
        QCOMPARE(e.rows.first().outRate,-1.);
    }
    void deniedNativeCounters() {
        if (::geteuid() == 0) QSKIP("Permission checks require an ordinary user.");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QDir d(tmp.path());
        QVERIFY(d.mkdir("72"));
        write(d.filePath("72/stat"),stat(72,120,10));
        auto io=d.filePath("72/io");
        write(io,"read_bytes: 4096\nwrite_bytes: 8192\n");
        const auto pkg=QStringLiteral("class/powercap/intel-rapl:0/");
        QVERIFY(d.mkpath(pkg));
        write(d.filePath(pkg+"name"),"package-0\n");
        const auto energy=d.filePath(pkg+"energy_uj");
        write(energy,"2000000\n");
        Sampler sampler(d.path().toUtf8(),d.path().toUtf8());
        constexpr qint64 second=1000000000;
        QCOMPARE(sampler.take(Disk,second).summary["readable"].toInt(),1);
        for (const auto &path : {io,energy}) {
            QVERIFY(QFile::setPermissions(path,QFileDevice::Permissions{}));
            const auto fileName=QFile::encodeName(path);
            const int result=::access(fileName.constData(),R_OK);
            const int error=errno;
            QCOMPARE(result,-1);
            QCOMPARE(error,EACCES);
        }
        const auto frame=sampler.take(Disk,2*second);
        QCOMPARE(frame.summary["readable"].toInt(),0);
        Monitor model(true,false);
        model.start(Disk,true);
        model.publish(frame);
        QCOMPARE(model.rowCount(),1);
        const auto cells=model.index(0).data(Monitor::Cells).toStringList();
        for(int col=1;col<=4;++col) QCOMPARE(cells.at(col),"—");
        QCOMPARE(sampler.take(Energy,3*second).summary.value("watts").toDouble(),-1.);
        QCOMPARE(sampler.take(Energy,4*second).summary.value("watts").toDouble(),-1.);
    }
    void interfaceCounters() {
        QTemporaryDir tmp;QDir d(tmp.path());
        QVERIFY(d.mkpath("net"));QVERIFY(d.mkpath("sys/class/net/eth0"));
        write(d.filePath("sys/class/net/eth0/ifindex"),"1\n");
        auto iface=[&](int value){
            write(d.filePath("net/dev"),QByteArray("eth0: ")+QByteArray::number(value)+
                " 25 0 0 0 0 0 0 2200 2 0 0 0 0 0 0\n"
                "  lo: 13000 10 0 0 0 0 0 0 18000 10 0 0 0 0 0 0\n"
                "  bad: -- 2 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n");
        };
        Sampler s(d.path().toUtf8(),d.filePath("sys").toUtf8());
        constexpr qint64 second=1000000000;
        iface(1000);auto a=s.take(Network,second);
        QCOMPARE(a.rows.size(),2);QCOMPARE(a.rows[0].inRate,-1.);
        iface(4000);auto b=s.take(Network,3*second);
        QCOMPARE(b.rows[0].inRate,1500.);QCOMPARE(b.rows[0].eventsIn,0.);
        Monitor m(true,false);m.start(Network,true);m.publish(b);
        QCOMPARE(m.summary()["device"].toString(),"eth0");
        QCOMPARE(m.summary()["in"].toInt(),4000);
        m.chooseSource(1);QCOMPARE(m.summary()["in"].toInt(),13000);
        QCOMPARE(m.history().size(),1);
        iface(10);auto c=s.take(Network,4*second);
        QCOMPARE(c.rows.first().inRate,-1.);
        write(d.filePath("sys/class/net/eth0/ifindex"),"7\n");
        iface(7000);auto reset=s.take(Network,5*second);
        QCOMPARE(reset.rows.first().inRate,-1.);
        QVERIFY(reset.rows[0].key!=a.rows[0].key);
        write(d.filePath("net/dev"),"eth0: 8000 30 0 0 0 0 0 0 3400 5 0 0 0 0 0 0\n");
        m.publish(s.take(Network,6*second));
        QCOMPARE(m.summary()["device"].toString(),"eth0");
        QCOMPARE(m.history().size(),1);
        QCOMPARE(m.summary()["eventsIn"].toDouble(),5.);
        QVERIFY(QFile::remove(d.filePath("net/dev")));
        auto missing=s.take(Network,7*second);
        m.publish(missing);QVERIFY(missing.failed);QVERIFY(m.history().isEmpty());
        QVERIFY(!m.summary().contains("device"));QVERIFY(m.sources().isEmpty());
    }
    void powerCounter(){
        QTemporaryDir tmp;QDir d(tmp.path());
        const auto path=QStringLiteral("class/powercap/intel-rapl:0/");
        QVERIFY(d.mkpath(path));
        write(d.filePath(path+"name"),"package-0\n");
        const auto energy=d.filePath(path+"energy_uj");
        constexpr qint64 second=1000000000;
        Sampler s(d.path().toUtf8(),d.path().toUtf8());
        QCOMPARE(s.take(Energy,second).summary.value("watts").toDouble(),-1.);
        write(energy,"2000000\n");
        QCOMPARE(s.take(Energy,2*second).summary.value("watts").toDouble(),-1.);
        write(energy,"26000000\n");
        QCOMPARE(s.take(Energy,4*second).summary.value("watts").toDouble(),12.);
        write(energy,"900000\n");
        QCOMPARE(s.take(Energy,5*second).summary.value("watts").toDouble(),-1.);
        auto cpu=s.take(Cpu,6*second);
        QVERIFY(!cpu.summary.contains("watts"));QVERIFY(cpu.devices.isEmpty());
        write(energy,"9000000\n");
        QCOMPARE(s.take(Energy,7*second).summary.value("watts").toDouble(),-1.);
    }
    void rankUpdates(){
        Monitor m(true,false);m.start(Cpu,true);
        auto *v=m.ranks();
        QAbstractItemModelTester tester(v,QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy layouts(v,&QAbstractItemModel::layoutChanged);
        QSignalSpy resets(v,&QAbstractItemModel::modelReset);
        QSignalSpy changes(v,&QAbstractItemModel::dataChanged);
        auto check=[&]{
            QCOMPARE(m.rowCount(),v->rowCount());
            for(int i=0;i<m.rowCount();++i)
                for(int role:{Monitor::Key,Monitor::Cells,Monitor::Icon})
                    QCOMPARE(v->index(i,0).data(role),m.index(i,0).data(role));
        };
        m.sortBy(1);check();m.filter("nk");check();m.filter("");check();
        m.toggleLanguage();check();
        auto frame=example(Cpu,9);
        frame.rows.removeFirst();m.publish(frame);check();
        changes.clear();m.publish(frame);QCOMPARE(changes.size(),0);
        for(int i=0;i<500;++i)m.publish(example(Cpu,i));
        check();QCOMPARE(m.history().size(),120);
        QCOMPARE(layouts.size(),0);QCOMPARE(resets.size(),0);
        m.switchPage(Memory);m.togglePause();check();
        changes.clear();auto memory=example(Memory,119);
        for(auto &p:memory.rows){p.cpu+=1;p.seconds+=1;}
        m.publish(memory);QCOMPARE(changes.size(),0);
    }
    void incrementalRows(){
        Monitor m(true,true);m.start(Cpu);m.togglePause();
        QAbstractItemModelTester tester(&m,QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&m,&QAbstractItemModel::modelReset);
        QSignalSpy changes(&m,&QAbstractItemModel::dataChanged);
        const auto original=m.selected();
        QPersistentModelIndex first=m.index(0);
        const auto key=first.data(Monitor::Key);
        m.sortBy(1);QVERIFY(!m.descending());QCOMPARE(first.data(Monitor::Key),key);
        QCOMPARE(m.selected(),original);
        m.filter("nKmAiL");QCOMPARE(m.rowCount(),1);QVERIFY(m.selected().isEmpty());
        m.filter("");QVERIFY(m.rowCount()>20);
        Snapshot s=example(Cpu,125);m.publish(s);
        changes.clear();m.publish(s);QCOMPARE(changes.count(),0);
        s.rows.removeFirst();m.publish(s);QCOMPARE(m.rowCount(),s.rows.size());
        QCOMPARE(m.history().size(),120);QCOMPARE(resets.count(),0);
    }
    void cadenceAndTabs(){
        Monitor m(true,false);m.start(Cpu);QCOMPARE(m.periodMs(),2000);
        m.setInterval(1);QCOMPARE(m.periodMs(),1000);
        m.setInterval(4);QCOMPARE(m.periodMs(),1000);
        m.reduceFrequency(true);QCOMPARE(m.periodMs(),10000);
        m.reduceFrequency(false);m.setInterval(5);QCOMPARE(m.periodMs(),5000);
        for(int page:{Memory,Energy,Disk,Network,Cpu}){
            m.switchPage(page);QCOMPARE(m.page(),page);QVERIFY(m.rowCount()>0);
            QCOMPARE(m.history().size(),120);
            if(page==Energy)QCOMPARE(m.data(m.index(0),Monitor::Cells).toStringList().at(1),"—");
        }
    }
};
QTEST_MAIN(Checks)
#include "core.moc"
