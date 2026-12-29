#include "sampler.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>

namespace {
QByteArray readFile(const QString &path, int limit=256) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes=file.read(limit+1);
    return bytes.size()>limit ? QByteArray{} : bytes.trimmed();
}
qint64 counter(QByteArrayView value) {
    bool ok=false;
    const auto count=value.toLongLong(&ok);
    return ok && count>=0 ? count : -1;
}
qint64 sectors(qint64 n) {
    // Linux diskstats always reports 512-byte sectors, also for 4Kn drives.
    return n>=0 && n<=INT64_MAX/512 ? n*512 : -1;
}
double delta(qint64 cur, qint64 last, double seconds) {
    return last>=0 && cur>=last && seconds>0 ? (cur-last)/seconds : -1;
}
bool wholeDrive(const QString &name, const QString &path) {
    if(name.isEmpty() || name.contains('/') || name.startsWith("ram") || name.startsWith("zram")
       || name.startsWith("loop") || name.startsWith("dm-") || name.startsWith("md")
       || QFile::exists(path+"/partition"))return false;
    // Prefer a leaf device. When sysfs is unavailable, recognize only known
    // whole-device names; never include a partition or guess a stack total.
    if(QFile::exists(path+"/device")) {
        const QDir slaves(path+"/slaves");
        if(!slaves.exists() || slaves.entryList(QDir::Dirs|QDir::NoDotAndDotDot).isEmpty())return true;
        return false;
    }
    static const QRegularExpression disk("^(?:(?:sd|hd|vd|xvd)[a-z]+|nvme[0-9]+n[0-9]+|mmcblk[0-9]+|pmem[0-9]+)$");
    return disk.match(name).hasMatch();
}
}
void Sampler::traffic(Snapshot &s, qint64 now) {
    const bool net=s.page==Network;
    const QString sysfs=QString::fromLocal8Bit(sys);
    const auto data=readFile(QString::fromLocal8Bit(root)+(net?"/net/dev":"/diskstats"),2097152);
    const double dt=(now-deviceStamp)/1.e9;
    QHash<QString,Process> next;
    for (const auto &line:data.split('\n')) {
        Process p;
        if(net){
            const auto sep=line.lastIndexOf(':');
            if(sep<1)continue;
            p.name=QString::fromLocal8Bit(line.left(sep).trimmed());
            if(p.name.isEmpty() || p.name.contains('/') || p.name=="." || p.name=="..")continue;
            const auto f=line.mid(sep+1).simplified().split(' ');
            if(f.size()<16)continue;
            p.read=counter(f[0]);p.written=counter(f[8]);
            p.rxPackets=counter(f[1]);p.txPackets=counter(f[9]);
            p.icon=p.name=="lo"?"arrow_2_circlepath":p.name.startsWith('w')?"wifi":"arrow_right_arrow_left";
            auto idx=readFile(sysfs+"/class/net/"+p.name+"/ifindex");
            p.key="net:"+p.name+":"+QString::fromLatin1(idx);
        }else{
            const auto f=line.simplified().split(' ');
            if(f.size()<14 || counter(f[0])<0 || counter(f[1])<0)continue;
            p.name=QString::fromLocal8Bit(f[2]);
            const auto id=QString::fromLatin1(f[0])+":"+QString::fromLatin1(f[1]);
            const auto path=sysfs+"/dev/block/"+id;
            if(!wholeDrive(p.name,path))continue;
            p.key="disk:"+id+":"+p.name+":"+QString::fromLatin1(readFile(path+"/diskseq"));
            p.read=sectors(counter(f[5]));p.written=sectors(counter(f[9]));
            p.rxPackets=counter(f[3]);p.txPackets=counter(f[7]); // completed requests
        }
        if(p.read<0 || p.written<0 || p.rxPackets<0 || p.txPackets<0 || next.contains(p.key))continue;
        const auto prev=previousDevices.constFind(p.key);
        if(prev!=previousDevices.cend() && s.page==lastPage && dt>0) {
            p.inRate=delta(p.read,prev->read,dt);
            p.outRate=delta(p.written,prev->written,dt);
            if(p.rxPackets>=prev->rxPackets && p.txPackets>=prev->txPackets) {
                p.eventsIn=(p.rxPackets-prev->rxPackets)/dt;
                p.eventsOut=(p.txPackets-prev->txPackets)/dt;
            }
        }
        next.insert(p.key,p);
        s.devices.append(p);
    }
    previousDevices.swap(next);
    deviceStamp=now;
    std::sort(s.devices.begin(),s.devices.end(),[](const Process &a,const Process &b){
        if((a.name=="lo")!=(b.name=="lo"))return b.name=="lo";
        return a.name<b.name;
    });
    if(net){s.rows=s.devices;s.failed=s.rows.isEmpty();}
}
void Sampler::power(Snapshot &s, qint64 now) {
    // A package energy counter provides a package average in watts. It gives
    // no information about per-process energy, so those cells remain blank.
    const auto base=QString::fromLocal8Bit(sys)+"/class/powercap";
    const QDir zones(base);
    static const QRegularExpression zone("^(?:intel|amd)-rapl:[0-9]+$");
    static const QRegularExpression package("^package-[0-9]+$");
    s.summary["watts"]=-1.0;
    const auto entries=zones.entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name);
    for(const auto &entry:entries){
        if(!zone.match(entry).hasMatch())continue;
        const auto dir=base+"/"+entry;
        const auto label=QString::fromLatin1(readFile(dir+"/name"));
        if(!package.match(label).hasMatch())continue;
        const auto energy=counter(readFile(dir+"/energy_uj"));
        if(energy<0)continue;
        const auto key=dir+"/"+label;
        if(lastPage==Energy && powerPath==key && previousEnergy>=0 && energy>=previousEnergy && now>energyStamp)
            s.summary["watts"]=(energy-previousEnergy)*1000.0/(now-energyStamp);
        // A drop could indicate a reset or wrap. Skip that interval.
        s.summary["package"]=label;
        previousEnergy=energy;energyStamp=now;powerPath=key;
        return;
    }
    previousEnergy=-1;powerPath.clear();
}
