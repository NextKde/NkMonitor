#include "inspector.h"
#include <QtConcurrentRun>
#include <QDateTime>
#include <QFile>
#include <QTimeZone>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
QByteArray limitedRead(int directory,const char *leaf) {
    const int fd=::openat(directory,leaf,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return {};
    char bytes[8192];
    ssize_t n;
    do {n=::read(fd,bytes,sizeof bytes);}while(n<0 && errno==EINTR);
    ::close(fd);
    return n>0 ? QByteArray(bytes,n):QByteArray{};
}
QByteArray field(const QByteArray &data,const QByteArray &name) {
    for(const auto &line:data.split('\n'))if(line.startsWith(name+':'))
        return line.mid(name.size()+1).simplified();
    return {};
}
qint64 byteCount(const QByteArray &io,const char *name) {
    bool ok=false;
    const auto n=field(io,name).toLongLong(&ok);
    return ok && n>=0?n:-1;
}
QString failure(int error) {
    if(error==EPERM || error==EACCES)return "denied";
    if(error==ESRCH || error==ENOENT)return "gone";
    return "unsupported";
}
qint64 startEpoch(quint64 ticks) {
    const auto hz=sysconf(_SC_CLK_TCK);
    QFile f("/proc/stat");
    if(hz<=0 || !f.open(QIODevice::ReadOnly))return -1;
    const auto stats=f.read(2*1024*1024);
    const int at=stats.indexOf("\nbtime ");
    if(at<0)return -1;
    bool ok=false;
    const auto boot=QByteArrayView(stats).sliced(at+7).first(stats.indexOf('\n',at+7)>=0?
        stats.indexOf('\n',at+7)-at-7:stats.size()-at-7).toLongLong(&ok);
    return ok && boot>0 ? boot+qint64(ticks/hz) : -1;
}
QString clean(QString text) {
    for(auto &ch:text)if(ch.category()==QChar::Other_Control || ch.category()==QChar::Other_Format)
        ch=QChar(0xfffd);
    return text;
}
}

struct Inspector::Target {
    int directory=-1, pidfd=-1;
    qint64 epoch=-1;
    QString unavailable;
    explicit Target(const Process &p) {
        if(p.pid<=0){unavailable="gone";return;}
        const auto proc="/proc/"+QByteArray::number(p.pid);
        directory=::open(proc.constData(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        if(directory<0){unavailable=failure(errno);return;}
        epoch=startEpoch(p.start);
        if(p.pid==1 || p.pid==::getpid()){unavailable="protected";return;}
        if(getuid()==0 || p.uid!=geteuid() || getuid()!=geteuid()){unavailable="denied";return;}
#if !defined(NKMONITOR_FLATPAK) && defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
        pidfd=int(::syscall(SYS_pidfd_open,p.pid,0));
        if(pidfd<0){unavailable=failure(errno);return;}
        // Bind the pidfd and procfs directory to the same namespace identity.
        const auto info="/proc/self/fdinfo/"+QByteArray::number(pidfd);
        const auto recorded=field(limitedRead(AT_FDCWD,info.constData()),"Pid");
        if(recorded!=QByteArray::number(p.pid))unavailable="unsupported";
#else
        unavailable="unsupported";
#endif
    }
    Target(const Target &)=delete;
    Target &operator=(const Target &)=delete;
    ~Target(){if(directory>=0)::close(directory);if(pidfd>=0)::close(pidfd);}

    QString verify(const Process &p,Process &now) const {
        if(directory<0)return unavailable;
        const auto stat=limitedRead(directory,"stat");
        if(!Sampler::parseStat(stat,now,sysconf(_SC_PAGESIZE)) || now.pid!=p.pid ||
           now.start!=p.start || now.name!=p.name || now.state=='Z' || now.state=='X')return "gone";
        if(p.pid<=1 || p.pid==::getpid())return "protected";
        if(!unavailable.isEmpty())return unavailable;
        if(pidfd<0)return "unsupported";
        pollfd poller{pidfd,POLLIN,0};
        if(::poll(&poller,1,0)!=0)return "gone";
        const auto status=limitedRead(directory,"status");
        const auto ids=field(status,"Uid").split(' ');
        if(field(status,"Tgid")!=QByteArray::number(p.pid) || ids.size()!=4 ||
           getuid()!=geteuid() || p.uid!=geteuid())return "denied";
        const auto own=QByteArray::number(geteuid());
        for(const auto &id:ids)if(id!=own)return "denied";
        return {};
    }
    QString send(int signal) const {
#if !defined(NKMONITOR_FLATPAK) && defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
        if(pidfd<0 || !unavailable.isEmpty())return "unsupported";
        if(::syscall(SYS_pidfd_send_signal,pidfd,signal,nullptr,0)==0)return {};
        return failure(errno);
#else
        Q_UNUSED(signal)
        return "unsupported";
#endif
    }
};

Inspector::Check Inspector::inspect(const Process &p,bool demo,std::shared_ptr<Target> handle) {
    Check check;
    check.process=p;
    if(demo){
        check.reason=p.pid<=1 || p.name=="NkMonitor" ? "protected":p.uid!=1000 ? "denied":"";
        check.epoch=1775030400+(p.pid*13)%24000;
        check.path="/usr/bin/"+p.name.toLower().replace(' ','-');
        return check;
    }
    check.handle=handle?handle:std::make_shared<Target>(p);
    auto &t=*check.handle;
    Process fresh;
    check.reason=t.verify(p,fresh);
    if(check.reason=="gone" || t.directory<0)return check;
    if(fresh.pid==p.pid){
        check.process.state=fresh.state;
        check.process.resident=fresh.resident;
        check.process.threads=fresh.threads;
        check.process.seconds=double(fresh.ticks)/sysconf(_SC_CLK_TCK);
    }
    check.epoch=t.epoch;
    const auto io=limitedRead(t.directory,"io");
    check.process.read=byteCount(io,"read_bytes");
    check.process.written=byteCount(io,"write_bytes");
    char path[4096];
    const auto n=::readlinkat(t.directory,"exe",path,sizeof(path));
    if(n>0 && n<ssize_t(sizeof(path)))check.path=clean(QString::fromLocal8Bit(path,n));
    if(check.reason.isEmpty())check.reason=t.send(0); // Linux permission probe only.
    return check;
}
QString Inspector::deliver(const std::shared_ptr<Target> &pin,const Process &p,bool force) {
    if(!pin)return "unsupported";
    Process fresh;
    const auto why=pin->verify(p,fresh);
    if(!why.isEmpty())return why;
    // No numeric-PID fallback, privilege escalation, retry or automatic escalation.
    return pin->send(force?SIGKILL:SIGTERM);
}

Inspector::Inspector(Monitor &model):monitor(model) {
    connect(&monitor,&Monitor::selectionChanged,this,[this]{
        if(!screen.isEmpty() && screen!="result" && !inFlight && monitor.selected()!=bound.key)invalidate();
    });
    connect(&monitor,&Monitor::updated,this,&Inspector::refresh);
}
bool Inspector::permitted() const {
    return !monitor.readOnly() && allowed && !inFlight && !screen.isEmpty() && screen!="result" &&
           monitor.selected()==bound.key && monitor.page()!=Network;
}
bool Inspector::open(bool requestQuit) {
    if((requestQuit && monitor.readOnly()) || inFlight || monitor.page()==Network || !screen.isEmpty())return false;
    const auto selected=monitor.selectedProcess();
    if(selected.key.isEmpty() || selected.pid<=0)return false;
    bound=selected;
    ++revision;
    screen=requestQuit?"quit":"details";message="loading";allowed=false;
    fields={{"name",clean(bound.name)},{"pid",bound.pid},{"icon",bound.icon}};
    emit changed();
    refresh();
    return true;
}
void Inspector::invalidate(){
    ++revision;allowed=false;loading=false;target.reset();message="gone";emit changed();
}
void Inspector::refresh(){
    if(screen.isEmpty() || screen=="result" || inFlight || loading || message=="gone")return;
    const auto row=monitor.selectedProcess();
    if(row.key!=bound.key || row.name!=bound.name || row.uid!=bound.uid || row.start!=bound.start ||
       row.pid!=bound.pid || monitor.page()==Network){invalidate();return;}
    if(monitor.demo()){present(inspect(row,true,{}));return;}
    if(monitor.readOnly()){
        // In particular, never open /proc/<host-pid> inside a private namespace.
        Check report;report.process=row;report.reason="readOnly";present(report);return;
    }
    const auto token=revision;
    loading=true;
    ++lookups;
    auto *watcher=new QFutureWatcher<Check>(this);
    connect(watcher,&QFutureWatcher<Check>::finished,this,[this,watcher,token]{
        watcher->deleteLater();
        if(token!=revision || inFlight)return;
        loading=false;
        present(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([row,pin=target]{return inspect(row,false,pin);}));
}
void Inspector::present(const Check &report) {
    if(bound.key!=report.process.key || monitor.selected()!=bound.key){invalidate();return;}
    target=report.handle;message=report.reason;
    allowed=message.isEmpty() && (monitor.demo() || bool(target));
    auto &p=report.process;
    const QString missing="—";
    fields={{"name",clean(p.name)},{"pid",p.pid},{"icon",p.icon},{"user",clean(p.owner)},
            {"state",monitor.statusText(p.state)},{"threads",p.threads},
            {"started",report.epoch<0?missing:QDateTime::fromSecsSinceEpoch(report.epoch,
                monitor.demo()?QTimeZone::UTC:QTimeZone::LocalTime).toString("yyyy-MM-dd HH:mm:ss")},
            {"cpu",p.cpu<0?missing:QString::number(p.cpu,'f',1)+"%"},
            {"time",Monitor::elapsedText(p.seconds)},{"rss",Monitor::sizeText(p.resident)},
            {"read",Monitor::sizeText(p.read)},{"written",Monitor::sizeText(p.written)},
            {"path",report.path.isEmpty()?missing:report.path}};
    emit changed();
}
void Inspector::ask(bool force){
    if(!permitted() || (screen!="details" && screen!="quit"))return;
    screen=force?"force":"quit";emit changed();
}
void Inspector::confirm(){
    if(!permitted() || (screen!="quit" && screen!="force"))return;
    const auto selected=monitor.selectedProcess();
    if(selected.key!=bound.key || selected.pid!=bound.pid || selected.name!=bound.name ||
       selected.start!=bound.start || selected.uid!=bound.uid){invalidate();return;}
    const bool force=screen=="force";
    ++revision;allowed=false;loading=false;
    if(monitor.demo()){
        screen="result";message=force?"demoForce":"demoQuit";
        monitor.removeFixture(bound.key);
        emit changed();return;
    }
    inFlight=true;emit changed();
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,force]{
        watcher->deleteLater();target.reset();inFlight=false;
        const auto why=watcher->result();
        message=why.isEmpty()?(force?"forced":"sent"):why;
        screen="result";emit changed();
        if(!monitor.paused())monitor.refresh();
    });
    watcher->setFuture(QtConcurrent::run([pin=target,p=bound,force]{return deliver(pin,p,force);}));
}
void Inspector::dismiss(){
    if(inFlight)return;
    ++revision;
    target.reset();fields.clear();screen.clear();message.clear();bound={};
    allowed=loading=false;
    emit changed();
}
