#include "readerprotocol.h"
#include <QDataStream>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtEndian>
#include <QIODevice>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>

namespace Reader {
namespace {
constexpr quint32 Header=0x4e4b4d31; // NKM1, big endian.
constexpr int MaxString=512;
constexpr int MaxSummary=4096;
struct Fd {
    int fd;
    explicit Fd(int n):fd(n){}
    ~Fd(){if(fd>=0)::close(fd);}
    Fd(const Fd &)=delete;
    Fd &operator=(const Fd &)=delete;
};
bool directory(const QByteArray &name,bool create,bool privateDir){
    if(create && ::mkdir(name.constData(),0700)!=0 && errno!=EEXIST)return false;
    struct stat st{};
    return ::lstat(name.constData(),&st)==0 && S_ISDIR(st.st_mode) &&
        st.st_uid==::geteuid() && (st.st_mode & (privateDir?0077:0022))==0;
}
bool safePeer(int fd){
    ucred peer{};
    socklen_t len=sizeof(peer);
    return ::getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len)==0 &&
           len==sizeof(peer) && peer.uid==::geteuid();
}
bool transfer(int fd,char *cursor,int length,bool writing,QDeadlineTimer &limit){
    pollfd p{fd,short(writing?POLLOUT:POLLIN),0};
    while(length>0 && !limit.hasExpired()){
        const int available=::poll(&p,1,int(limit.remainingTime()));
        if(available<0 && errno==EINTR)continue;
        if(available<=0 || !(p.revents&p.events))return false;
        const auto n=writing?::send(fd,cursor,length,MSG_NOSIGNAL|MSG_DONTWAIT):
                             ::recv(fd,cursor,length,MSG_DONTWAIT);
        if(n<0 && (errno==EINTR || errno==EAGAIN))continue;
        if(n<=0)return false;
        cursor+=n;length-=int(n);
    }
    return length==0;
}
bool put(QDataStream &d,const QByteArray &b,int max){
    if(b.size()>max)return false;
    d<<quint16(b.size());
    return d.writeRawData(b.constData(),int(b.size()))==b.size();
}
bool get(QDataStream &d,QByteArray &b,int max){
    quint16 n=0;d>>n;
    if(d.status()!=QDataStream::Ok || n>max)return false;
    b.resize(n);
    return d.readRawData(b.data(),n)==n;
}
QString plain(const QByteArray &b) {
    QString out=QString::fromUtf8(b);
    for(auto &c:out)
        if(c.category()==QChar::Other_Format || c.category()==QChar::Other_Control)c=QChar(0xfffd);
    return out;
}
bool readRows(QDataStream &d,QList<Process> &rows,bool devices){
    quint32 count=0;d>>count;
    if(d.status()!=QDataStream::Ok || count>quint32(devices?MaxDevices:MaxRows))return false;
    QSet<QString> keys;
    rows.reserve(qMin(count,4096u));
    for(quint32 i=0;i<count;++i){
        Process p;
        quint8 state=0,ownerVerified=0;
        QByteArray name,user,key;
        d>>p.pid>>p.start>>p.uid>>ownerVerified>>state>>p.threads>>p.nice>>p.seconds>>p.cpu;
        d>>p.resident>>p.shared>>p.virtualSize>>p.read>>p.written>>p.rxPackets>>p.txPackets;
        d>>p.inRate>>p.outRate>>p.eventsIn>>p.eventsOut;
        if(!get(d,name,MaxString) || !get(d,user,MaxString) || !get(d,key,MaxString))return false;
        p.name=plain(name);p.owner=plain(user);p.key=plain(key);
        p.state=char(state);p.userConfirmed=ownerVerified;
        if(keys.contains(p.key) || p.key.isEmpty() || p.threads<0 || ownerVerified>1 ||
           p.seconds<0 || p.seconds>1.e13 || p.resident< -1 || p.shared< -1 ||
           p.virtualSize< -1 || p.read< -1 || p.written< -1)return false;
        for(double v:{p.seconds,p.cpu,p.inRate,p.outRate,p.eventsIn,p.eventsOut})
            if(!qIsFinite(v) || v< -1)return false;
        if(devices){
            if(p.pid || !(p.key.startsWith("disk:") || p.key.startsWith("net:")))return false;
            p.icon=p.name=="lo"?"arrow_2_circlepath":p.name.startsWith('w')?"wifi":"arrow_right_arrow_left";
        }else{
            if(p.pid<=0 || p.key!=QString::number(p.pid)+":"+QString::number(p.start))return false;
            p.icon=iconFor(p.name);
        }
        keys.insert(p.key);
        rows.push_back(std::move(p));
    }
    return true;
}
bool writeRows(QDataStream &d,const QList<Process> &rows,int max){
    if(rows.size()>max)return false;
    d<<quint32(rows.size());
    for(const auto &p:rows){
        d<<p.pid<<p.start<<p.uid<<quint8(p.userConfirmed)<<quint8(p.state)<<p.threads<<p.nice<<p.seconds<<p.cpu;
        d<<p.resident<<p.shared<<p.virtualSize<<p.read<<p.written<<p.rxPackets<<p.txPackets;
        d<<p.inRate<<p.outRate<<p.eventsIn<<p.eventsOut;
        if(!put(d,p.name.toUtf8(),MaxString) || !put(d,p.owner.toUtf8(),MaxString) ||
           !put(d,p.key.toUtf8(),MaxString) || d.device()->pos()>MaxPayload)return false;
    }
    return true;
}
sockaddr_un address(const QByteArray &path){
    sockaddr_un a{};a.sun_family=AF_UNIX;
    std::memcpy(a.sun_path,path.constData(),size_t(path.size()));
    return a;
}
}
QByteArray endpoint(bool create){
    const QByteArray base=qgetenv("XDG_RUNTIME_DIR");
    if(!base.startsWith('/') || base.contains("/../") || ::getuid()!=::geteuid())return {};
    const auto app=base+"/app";
    const auto dir=app+"/org.nextkde.NkMonitor";
    // In Flatpak, $XDG_RUNTIME_DIR/app is itself a symlink into /run/flatpak.
    // Only the native helper creates directories and binds the socket.
    if(create && (!directory(base,false,true) || !directory(app,true,false)))return {};
    if(!directory(dir,create,true))return {};
    const auto path=dir+"/reader-v1.sock";
    return path.size()<qsizetype(sizeof(sockaddr_un::sun_path))?path:QByteArray{};
}
QByteArray encode(const Snapshot &s) {
    if(s.page<Cpu || s.page>Network || s.failed)return {};
    QByteArray wire;
    QDataStream d(&wire,QIODevice::WriteOnly);
    d.setVersion(QDataStream::Qt_6_0);
    d<<Header<<quint8(s.page)<<s.lower<<s.upper;
    if(!put(d,QJsonDocument::fromVariant(s.summary).toJson(QJsonDocument::Compact),MaxSummary) ||
       !writeRows(d,s.page==Network?QList<Process>{}:s.rows,MaxRows) ||
       !writeRows(d,s.devices,MaxDevices) || d.status()!=QDataStream::Ok)return {};
    return wire;
}
bool decode(const QByteArray &wire,int expectedPage,Snapshot &s){
    if(expectedPage<Cpu || expectedPage>Network || wire.isEmpty() || wire.size()>MaxPayload)return false;
    QDataStream d(wire);d.setVersion(QDataStream::Qt_6_0);
    Snapshot result;quint8 page=0;quint32 header=0;QByteArray summary;
    d>>header>>page>>result.lower>>result.upper;
    if(header!=Header || page!=expectedPage || !qIsFinite(result.lower) || !qIsFinite(result.upper) ||
       !get(d,summary,MaxSummary))return false;
    const auto doc=QJsonDocument::fromJson(summary);
    if(!doc.isObject())return false;
    const auto fields=doc.object();
    for(auto it=fields.constBegin();it!=fields.constEnd();++it){
        if(it.key()=="package"){
            if(!it.value().isString() || !it.value().toString().startsWith("package-") ||
               it.value().toString().size()>32)return false;
            result.summary[it.key()]=plain(it.value().toString().toUtf8());
        }else{
            if(!it.value().isDouble() || !qIsFinite(it.value().toDouble()))return false;
            result.summary[it.key()]=it.value().toVariant();
        }
    }
    if(!readRows(d,result.rows,false) || !readRows(d,result.devices,true) ||
       d.status()!=QDataStream::Ok || !d.atEnd())return false;
    if((page!=Disk && page!=Network && !result.devices.isEmpty()) ||
       (page==Network && !result.rows.isEmpty()))return false;
    for(const auto &dev:std::as_const(result.devices))
        if(!dev.key.startsWith(page==Network?"net:":"disk:"))return false;
    result.page=page;
    if(page==Network)result.rows=result.devices;
    s=std::move(result);
    return true;
}
Snapshot sample(int page,bool verifyOwner){
    QElapsedTimer t;t.start();
    Snapshot s;s.failed=true;s.page=page;
    auto done=[&]{s.elapsedUs=int(t.nsecsElapsed()/1000);return s;};
    const auto path=endpoint();
    if(page<Cpu || page>Network || path.isEmpty())return done();
    Fd channel(::socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0));
    const auto a=address(path);
    if(channel.fd<0 || ::connect(channel.fd,reinterpret_cast<const sockaddr*>(&a),sizeof(a))<0 ||
       !safePeer(channel.fd))return done();
    QDeadlineTimer timeout(TimeoutMs);
    char request[6]={'N','K','M','1',char(page),char(verifyOwner)};
    quint32 size=0;
    if(!transfer(channel.fd,request,6,true,timeout) ||
       !transfer(channel.fd,reinterpret_cast<char*>(&size),4,false,timeout))return done();
    size=qFromBigEndian(size);
    if(!size || size>MaxPayload)return done();
    QByteArray wire(size,Qt::Uninitialized);
    if(!transfer(channel.fd,wire.data(),int(size),false,timeout) || !decode(wire,page,s))return done();
    return done();
}
}
#ifdef NKMONITOR_READER_SERVER
namespace Reader {
namespace {
volatile sig_atomic_t stopped=0;
void stop(int){stopped=1;}
}
int serve(int idleSeconds){
    // Foreground, unprivileged, explicitly invoked, local user only.
    if(getuid()==0 || getuid()!=geteuid() || getgid()!=getegid() || access("/.flatpak-info",F_OK)==0)return 2;
    ::umask(0077);
    const auto path=endpoint(true);
    if(path.isEmpty())return 3;
    const auto lock=path+".lock";
    Fd singleton(::open(lock.constData(),O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600));
    struct stat st{};
    if(singleton.fd<0 || ::fstat(singleton.fd,&st) || !S_ISREG(st.st_mode) ||
       st.st_uid!=geteuid() || st.st_nlink!=1 || ::flock(singleton.fd,LOCK_EX|LOCK_NB))return 4;
    if(!::lstat(path.constData(),&st)){
        if(!S_ISSOCK(st.st_mode) || st.st_uid!=geteuid() || ::unlink(path.constData()))return 5;
    }else if(errno!=ENOENT)return 5;
    Fd listener(::socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0));
    const auto a=address(path);
    if(listener.fd<0 || ::bind(listener.fd,reinterpret_cast<const sockaddr*>(&a),sizeof(a)) ||
       ::listen(listener.fd,4) || ::lstat(path.constData(),&st))return 6;
    struct sigaction action{};action.sa_handler=stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM,&action,nullptr);sigaction(SIGINT,&action,nullptr);
    qInfo("NkMonitor read-only host reader ready. Stop with Ctrl+C.");
    QElapsedTimer idle,rate;idle.start();
    Sampler sampler;
    while(!stopped && (!idleSeconds || idle.elapsed()<idleSeconds*1000)){
        pollfd p{listener.fd,POLLIN,0};
        const auto ready=::poll(&p,1,250);
        if(ready<0 && errno!=EINTR)break;
        if(ready<=0 || !(p.revents&POLLIN))continue;
        Fd channel(::accept4(listener.fd,nullptr,nullptr,SOCK_CLOEXEC|SOCK_NONBLOCK));
        if(channel.fd<0 || !safePeer(channel.fd))continue;
        char request[6]{};
        QDeadlineTimer receive(400);
        if(!transfer(channel.fd,request,6,false,receive) || std::memcmp(request,"NKM1",4) ||
           quint8(request[4])>Network || quint8(request[5])>1)continue;
        // Bound even a misbehaving same-user client to 5 snapshots/second.
        const int waitMs=rate.isValid()?int(200-rate.elapsed()):0;
        if(waitMs>0)::poll(nullptr,0,waitMs);
        if(stopped)break;
        idle.restart();rate.start();
        auto s=sampler.take(int(request[4]),0,bool(request[5]));
        auto wire=encode(s);
        quint32 size=qToBigEndian(quint32(wire.size()));
        QDeadlineTimer send(TimeoutMs);
        if(transfer(channel.fd,reinterpret_cast<char*>(&size),4,true,send) && size)
            transfer(channel.fd,wire.data(),wire.size(),true,send);
    }
    struct stat now{};
    if(!::lstat(path.constData(),&now) && S_ISSOCK(now.st_mode) &&
       now.st_dev==st.st_dev && now.st_ino==st.st_ino)::unlink(path.constData());
    return 0;
}
}
#endif
