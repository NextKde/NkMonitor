#include "sampler.h"
#include <QtMath>
#include <unistd.h>

// A deterministic workstation. Never mix a demo row into a live sample.
namespace {
Process exampleDevice(const QString &name,int i,int frame,bool network) {
    Process p;
    p.key=(network?"net:":"disk:")+name;p.name=name;
    p.icon=(name=="lo"?"arrow_2_circlepath":name.startsWith("wl")?"wifi":
            name.startsWith("wg")?"link":"arrow_right_arrow_left");
    const double scale=(network?1950000.:7150000.)/(1+i*i*4);
    constexpr int cycle=60;
    qint64 in=0,out=0;
    for(int j=0;j<cycle;++j) {
        const double t=j+i*7;
        const qint64 read=scale*(.31+std::pow(std::cos(.21*t),4.)*.53+std::sin(1.7*t)*.19+(j%11==4?1.:0.));
        const qint64 write=scale*(.13+std::pow(std::cos(.36*t),6.)*.64+std::cos(2.4*t)*.1+(j%17==11?.8:0.));
        const auto repetitions=frame/cycle+(j<=frame%cycle?1:0);
        in+=2*read*repetitions;out+=2*write*repetitions;
        if(j==frame%cycle){p.inRate=read;p.outRate=write;}
    }
    p.read=in+(network?12891LL:63352LL)*1048576/(i+1);
    p.written=out+(network?1861LL:46571LL)*1048576/(i+1);
    p.rxPackets=p.read/(network?1140:19779);
    p.txPackets=p.written/(network?931:28301);
    p.eventsIn=p.inRate/(network?1140:19779);
    p.eventsOut=p.outRate/(network?931:28301);
    return p;
}
}
Snapshot example(int page, int frame) {
    struct Fixture { const char *name; int pid; double cpu, mib; int threads; };
    static constexpr Fixture fixture[] = {
        {"kwin_wayland",1274,17.6,238.5,21}, {"Firefox",3460,12.8,1450.4,93},
        {"Qt Creator",4125,8.4,1084.0,31},{"plasmashell",1368,6.2,415.2,29},
        {"NkMusic",2841,4.7,184.2,17},{"pipewire",1191,3.6,27.2,4},
        {"NkPhotos",6158,2.9,768.9,23},{"Web Content",3752,2.4,622.5,22},
        {"NkMail",2673,1.9,302.6,15},{"Dolphin",5008,1.5,137.4,12},
        {"Xwayland",1432,1.3,52.8,6},{"konsole",4596,1.1,73.1,7},
        {"Telegram",2684,0.9,394.7,26},{"NkNotes",4924,0.8,126.8,12},
        {"NetworkManager",771,0.7,22.4,4},{"Okular",5140,0.6,241.6,8},
        {"systemd",1,0.5,16.4,1},{"NkMonitor",7884,0.4,83.7,5},
        {"baloo_file",1381,0.3,82.8,3},{"kded6",1281,0.3,62.3,7},
        {"LibreOffice",3433,0.2,368.5,7},{"xdg-desktop-portal",1392,0.2,21.7,5},
        {"Calendar",3859,0.1,92.8,6},{"kactivitymanagerd",1393,0.1,17.7,3},
        {"Kate",5478,0.1,95.3,5},{"polkitd",787,0.0,12.2,3},
        {"bluetoothd",732,0.0,6.0,1},{"systemsettings",7408,0.0,129.6,9}
    };
    Snapshot s; s.page = page;
    int threads=0;
    constexpr qint64 mb=1024*1024, gb=1024*mb;
    if (page == Network) {
        const QStringList names={"wlp2s0","enp3s0","wg0","virbr0","docker0","lo"};
        for(int i=0;i<names.size();++i)s.rows<<exampleDevice(names.at(i),i,frame,true);
        s.devices=s.rows;
    } else {
        int i=0;
        for (const auto &f:fixture) {
            Process p;
            p.name=f.name; p.icon=iconFor(p.name); p.pid=f.pid; p.start=1731+i*23;
            p.uid=p.pid<1000?0:1000;p.userConfirmed=true; p.owner=p.pid<1000?"root":"alex";
            p.key=QString::number(p.pid)+":"+QString::number(p.start);
            p.state=(i==0 || i==3)?'R':'S';
            p.threads=f.threads; threads+=p.threads;
            p.cpu=f.cpu*(1+0.065*std::sin(i*1.2+frame*.33));
            p.seconds=1723.6/(i+1)+((p.pid*37)%69003)/100.+frame*f.cpu*.02;
            p.resident=qRound64(f.mib*mb); p.virtualSize=p.resident*3+3258*mb;
            p.shared=p.resident*(17+i%20)/100;
            p.read=(i*379%1523)*mb; p.written=(i*45%194)*mb;
            p.inRate=(i*17%64)*2130; p.outRate=(i*19%29)*1620;
            if(page==Disk){
                if(p.pid<1000){p.read=p.written=-1;p.inRate=p.outRate=-1;}
                else {p.read+=qRound64(p.inRate)*frame*2;p.written+=qRound64(p.outRate)*frame*2;}
            }
            s.rows<<p; ++i;
        }
    }
    double t=frame;
    const double spike=(frame%19==5?19:frame%23==9?9:0);
    s.lower=11.2+2.4*std::sin(.12*t)+1.9*std::sin(1.7*t)+spike;
    s.upper=4.8+1.1*std::cos(.37*t)+.7*std::sin(2*t)+spike*.4;
    s.summary={{"user",s.lower},{"system",s.upper},{"idle",100-s.lower-s.upper},{"threads",threads},
               {"count",s.rows.size()}};
    if (page==Memory) {
        s.lower=.84+.04*std::sin(.25*t)+.02*std::cos(1.2*t)+(frame%31==3?.14:0);
        s.upper=-1;
        s.summary={{"physical",16*gb},{"used",11028*mb},{"cached",3948*mb},{"swap",632*mb},
                   {"anonymous",7721*mb},{"slab",579*mb},{"shmem",322*mb},{"pressure",s.lower},
                   {"count",s.rows.size()}};
    } else if (page==Disk || page==Network) {
        if(page==Disk) {
            s.devices={exampleDevice("nvme0n1",0,frame,false),exampleDevice("sda",1,frame,false)};
        }
        int readable=0;
        for(const auto &p:std::as_const(s.rows))if(p.read>=0 && p.written>=0)++readable;
        s.lower=s.devices.first().inRate;s.upper=s.devices.first().outRate;
        s.summary={{"readable",readable},{"count",s.rows.size()}};
    }
    return s;
}
