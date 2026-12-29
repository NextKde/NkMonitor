#include "monitor.h"
#include "readerprotocol.h"
#include <QFile>
#include <QElapsedTimer>
#include <QLocale>
#include <QtConcurrentRun>
#include <algorithm>
#include <numeric>
#include <utility>
#include <unistd.h>

namespace {
constexpr int HistorySize=120;
enum Metric { Name, Percent, Elapsed, Threads, Resident, Nice, Status, Pid, Owner,
              Shared, Virtual, Incoming, Outgoing, Read, Written, Received, Sent, Unsupported };
constexpr Metric cols[][10]={
    {Name,Percent,Elapsed,Threads,Resident,Nice,Status,Pid,Owner},
    {Name,Resident,Shared,Virtual,Threads,Pid,Owner},
    {Name,Unsupported,Percent,Elapsed,Threads,Pid,Owner},
    {Name,Written,Read,Outgoing,Incoming,Pid,Owner},
    {Name,Incoming,Outgoing,Read,Written,Received,Sent}
};
constexpr int counts[]={9,7,7,7,7};
double number(const Process &p,Metric m) {
    switch(m){
    case Pid:return p.pid; case Percent:return p.cpu; case Threads:return p.threads;
    case Resident:return p.resident; case Shared:return p.shared; case Virtual:return p.virtualSize;
    case Nice:return p.nice; case Elapsed:return p.seconds; case Status:return p.state;
    case Incoming:return p.inRate; case Outgoing:return p.outRate;
    case Read:return p.read; case Written:return p.written;
    case Received:return p.rxPackets; case Sent:return p.txPackets;
    default:return -1;
    }
}
QString duration(double t) {
    const qint64 cs=qRound64(t*100);
    const auto minutes=cs/6000;
    return (minutes>=60?QString::number(minutes/60)+":":QString())
        +QString("%1:%2.%3").arg(minutes%60,2,10,QChar('0')).arg(cs/100%60,2,10,QChar('0')).arg(cs%100,2,10,QChar('0'));
}
QString state(char s,bool zh) {
    switch(s){
    case 'R':return zh?"运行":"Running"; case 'S':return zh?"睡眠":"Sleeping";
    case 'D':return zh?"等待 I/O":"I/O wait"; case 'Z':return zh?"僵尸":"Zombie";
    case 'I':return zh?"空闲":"Idle"; case 'T': case 't':return zh?"已停止":"Stopped";
    default:return QString(QChar(s));
    }
}
}

Monitor::Monitor(bool d,bool chinese,bool useHost,QObject *parent)
    : QAbstractListModel(parent),simulated(d),zh(chinese),sampler(std::make_shared<Sampler>()) {
#ifdef NKMONITOR_FLATPAK
    restricted=!d;
#else
    restricted=!d && QFile::exists("/.flatpak-info");
#endif
    useReader=!d && useHost;
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer,&QTimer::timeout,this,&Monitor::refresh);
    connect(&watcher,&QFutureWatcher<Snapshot>::finished,this,[this] {
        Snapshot s=watcher.result();
        busy=false;
        const bool apply=!discard && !background && s.page==current;
        if(apply)publish(std::move(s));
        emit sampled(apply);
        if (pending) { pending=false; refresh(); }
        else schedule();
    });
}
QString Monitor::sizeText(double n) {
    if (n<0 || !qIsFinite(n)) return "—";
    static const QStringList units{"B","KiB","MiB","GiB","TiB","PiB"};
    int i=0;
    while(n>=1024 && i<units.size()-1){n/=1024; ++i;}
    return QString::number(n,'f',i==0?0:(i>=3?2:1))+" "+units[i];
}
QString Monitor::cell(const Process &p, int page, int col) const {
    if(col<0 || col>=counts[page]) return {};
    const auto metric=cols[page][col];
    const double value=number(p,metric);
    switch(metric){
    case Name:return p.name;
    case Owner:return p.owner;
    case Status:return state(p.state,zh);
    case Percent:return value<0?"—":QString::number(value,'f',1);
    case Unsupported:return "—";
    case Received:case Sent:return QLocale(QLocale::English,QLocale::UnitedStates).toString(qint64(value));
    case Elapsed:return duration(value);
    case Incoming:case Outgoing:return value<0?"—":sizeText(value)+"/s";
    case Read:case Written:case Shared:case Resident:case Virtual:return sizeText(value);
    default:return QString::number(qint64(value));
    }
}
QStringList Monitor::display(const Process &p) const {
    QStringList out;
    out.reserve(counts[current]);
    for(int i=0;i<counts[current];++i)out<<cell(p,current,i);
    return out;
}
RankModel::RankModel(Monitor *parent):QAbstractListModel(parent),source(parent){}
QHash<int,QByteArray> RankModel::roleNames() const {
    QHash<int,QByteArray> roles{{Monitor::Key,"rowKey"},{Monitor::Icon,"glyph"}};
    roles.insert(Monitor::Cells,"cells");
    return roles;
}
QVariant RankModel::data(const QModelIndex &idx,int role) const {
    if(!idx.isValid()||idx.row()<0||idx.row()>=frame.size())return {};
    const auto &p=frame.at(idx.row());
    if(role==Monitor::Key)return p.key;
    if(role==Monitor::Icon)return p.icon;
    if(role==Qt::DisplayRole)return p.name;
    if(role==Monitor::Cells){
        const auto hit=formatted.constFind(p.key);
        if(hit!=formatted.cend() && hit->row==p)return hit->cells;
        auto value=source->display(p);
        if(formatted.size()>=128)formatted.clear();
        formatted.insert(p.key,Formatted{p,value});
        return value;
    }
    return {};
}
void RankModel::publish(const QList<Process> &next, int page, bool retranslate) {
    // The whole list is implicitly shared. Convert only the roles QML requests
    // for visible or buffered delegates. Never rebuild the view on a resort.
    if(retranslate || page!=current)formatted.clear();
    const int shared=qMin(frame.size(),next.size());
    const bool full=page!=current || retranslate;
    if(frame.size()>shared) {
        beginRemoveRows({},shared,frame.size()-1);
        frame.resize(shared);
        endRemoveRows();
    }
    const auto old=frame;
    if(next.size()>shared) {
        // During insertion existing indexes must still expose the old data.
        beginInsertRows({},shared,next.size()-1);
        if(!shared)frame=next;
        else {
            frame.reserve(next.size());
            for(int i=shared;i<next.size();++i)frame.append(next.at(i));
        }
        endInsertRows();
    }
    frame=next;
    current=page;
    int begin=0, mask=0;
    for(int i=0;i<=shared;++i) {
        int diff=0;
        if(i<shared){
            const auto &a=old.at(i),&b=next.at(i);
            if(full || a.key!=b.key)diff=-1;
            else if(a!=b) {
                if(a.icon!=b.icon)diff|=1;
                for(int c=0;c<counts[page];++c){
                    const auto metric=cols[page][c];
                    bool changed=metric==Name?a.name!=b.name:metric==Owner?a.owner!=b.owner:
                        number(a,metric)!=number(b,metric);
                    if(changed){diff|=c==0?2:4;break;}
                }
            }
        }
        if(mask==diff)continue;
        if(mask) {
            QList<int> roles;
            if(mask!=-1) {
                if(mask&1)roles<<Monitor::Icon;
                if(mask&2)roles<<Qt::DisplayRole;
                if(mask&~1)roles<<Monitor::Cells;
            }
            emit dataChanged(index(begin),index(i-1),roles);
        }
        mask=diff; begin=i;
    }
}
QHash<int,QByteArray> Monitor::roleNames() const {
    return {{Key,"rowKey"},{Cells,"cells"},{Icon,"glyph"}};
}
QVariant Monitor::data(const QModelIndex &idx,int role) const {
    if(!idx.isValid()||idx.row()<0||idx.row()>=rows.size())return {};
    const auto &p=rows.at(idx.row());
    if(role==Key)return p.key;
    if(role==Qt::DisplayRole)return p.name;
    if(role==Icon)return p.icon;
    if(role==Cells)return display(p);
    return {};
}
void Monitor::reconcile() {
    // Query edits reuse the last full ordering. Sort lightweight row indices,
    // never Process objects, and test membership only once per identity.
    if(order.size()!=all.size()){
        fullOrder.clear();
        order.resize(all.size());
        std::iota(order.begin(),order.end(),0);
        const auto metric=cols[current][column];
        std::sort(order.begin(),order.end(),[&](int i,int j){
            const auto &a=all.at(i), &b=all.at(j);
            int cmp=0;
            if(metric==Name || metric==Owner)
                cmp=QString::compare(metric==Name?a.name:a.owner,metric==Name?b.name:b.owner,Qt::CaseInsensitive);
            else {
                const auto x=number(a,metric), y=number(b,metric);
                if(metric!=Nice && (x<0)!=(y<0))return x>=0;
                cmp=(x>y)-(x<y);
            }
            return cmp ? (desc?cmp>0:cmp<0) : a.key<b.key;
        });
    }
    QList<Process> next;
    if(query.isEmpty() && !fullOrder.isEmpty())next=fullOrder;
    else {
        next.reserve(all.size());
        const uint uid=simulated?1000u:geteuid();
        const bool numeric=!query.isEmpty() && current!=Network &&
            std::all_of(query.cbegin(),query.cend(),[](QChar c){return c.isDigit();});
        for(int i:std::as_const(order)){
            const auto &p=all.at(i);
            if(ownOnly && current!=Network && (p.uid!=uid || (!simulated && !p.userConfirmed)))continue;
            if(!query.isEmpty() && !p.name.contains(query,Qt::CaseInsensitive)
               && !p.owner.contains(query,Qt::CaseInsensitive)
               && !(numeric && QString::number(p.pid).contains(query)))continue;
            next.append(p);
        }
        if(query.isEmpty())fullOrder=next;
    }
    const int oldCount=rows.size();
    const bool same=rows.size()==next.size() && std::equal(rows.cbegin(),rows.cend(),next.cbegin(),
        [](const Process &a,const Process &b){return a.key==b.key;});
    if(!same) {
        QHash<QString,int> positions;
        positions.reserve(next.size());
        for(int i=0;i<next.size();++i)positions.insert(next.at(i).key,i);
        QList<int> to;
        to.reserve(oldCount+next.size());
        QList<bool> existing(next.size(),false);
        int tail=next.size();
        bool moved=false;
        for(const auto &p:std::as_const(rows)){
            int pos=positions.value(p.key,-1);
            if(pos<0)pos=tail++;
            else existing[pos]=true;
            moved|=pos!=to.size();
            to.append(pos);
        }
        if(tail>oldCount) {
            beginInsertRows({},oldCount,tail-1);
            rows.reserve(tail);
            for(int i=0;i<next.size();++i)if(!existing.at(i)){
                moved|=i!=to.size();to.append(i);rows.append(next.at(i));
            }
            endInsertRows();
        }
        // One permutation collects retired identities at the end. Their
        // persistent indexes are invalidated by a single remove notification.
        if(moved) {
            emit layoutAboutToBeChanged({},VerticalSortHint);
            const auto before=persistentIndexList();
            QModelIndexList after;
            after.reserve(before.size());
            for(const auto &idx:before)after.append(index(to.at(idx.row())));
            QList<Process> ordered(tail);
            for(int i=0;i<tail;++i)ordered[to.at(i)]=rows.at(i);
            rows.swap(ordered);
            changePersistentIndexList(before,after);
            emit layoutChanged({},VerticalSortHint);
        }
        if(tail>next.size()){
            beginRemoveRows({},next.size(),tail-1);
            rows.resize(next.size());
            endRemoveRows();
        }
        if(!selection.isEmpty()&&!positions.contains(selection))select({});
    }
    const auto old=std::exchange(rows,std::move(next));
    int dirty=-1;
    for(int i=0;i<=rows.size();++i){
        if(i<rows.size() && rows.at(i)!=old.at(i)){
            if(dirty<0)dirty=i;
        }else if(dirty>=0){
            emit dataChanged(index(dirty),index(i-1),{Cells,Icon,Qt::DisplayRole});
            dirty=-1;
        }
    }
    view.publish(rows,current);
    if(oldCount!=rows.size())emit countUpdated();
}
void Monitor::addPoint(const Snapshot &s) {
    if(samples.size()>=HistorySize)samples.removeFirst();
    samples.append(QVariant(QVariantList{s.lower,s.upper}));
}
void Monitor::setDevices(const QList<Process> &list) {
    devices=list;
    QStringList updatedNames;
    updatedNames.reserve(devices.size());
    for(const auto &dev:std::as_const(devices))updatedNames<<dev.name;
    if(names!=updatedNames){names=std::move(updatedNames);emit sourcesChanged();}
}
void Monitor::setTrafficStats(int index) {
    if(index<0 || index>=devices.size())return;
    const auto &p=devices.at(index);
    auto &key=current==Disk?diskKey:netKey;
    if(!key.isEmpty() && key!=p.key)samples.clear();
    key=p.key;
    stats["device"]=p.name;stats["in"]=p.read;stats["out"]=p.written;
    stats["rx"]=p.rxPackets;stats["tx"]=p.txPackets;
    stats["inRate"]=p.inRate;stats["outRate"]=p.outRate;
    stats["eventsIn"]=p.eventsIn;stats["eventsOut"]=p.eventsOut;
    Snapshot point;
    point.lower=p.inRate;point.upper=p.outRate;
    addPoint(point);
}
void Monitor::chooseSource(int i) {
    if(i<0 || i>=devices.size() || (current!=Network && current!=Disk))return;
    if(stats.value("device").toString()==devices.at(i).name)return;
    setTrafficStats(i);
    if(current==Network){
        const auto &id=devices.at(i).key;
        bool inView=std::any_of(rows.cbegin(),rows.cend(),[&](const Process &row){return row.key==id;});
        select(inView?id:QString());
    }
    emit summaryChanged();emit updated();
}
void Monitor::publish(Snapshot s) {
    if(s.page!=current)return;
    if(simulated && current!=Network && !removed.isEmpty()){
        s.rows.removeIf([&](const Process &p){return removed.contains(p.key);});
        int threads=0,readable=0;
        for(const auto &p:std::as_const(s.rows)){threads+=p.threads;if(p.read>=0&&p.written>=0)++readable;}
        s.summary["count"]=s.rows.size();s.summary["threads"]=threads;
        if(current==Disk)s.summary["readable"]=readable;
    }
    QElapsedTimer t; t.start();
    if(error && s.failed && all.isEmpty() && devices.isEmpty()){
        emit measured(0,s.elapsedUs,0);
        return;
    }
    const auto oldSummary=stats;
    if(s.failed!=error)samples.clear();
    error=s.failed;
    stats=std::move(s.summary);
    all=std::move(s.rows);order.clear();fullOrder.clear();
    if(current==Disk || current==Network) {
        setDevices(s.devices);
        const auto &key=current==Disk?diskKey:netKey;
        int preferred=-1;
        // Keep the user's choice fixed across refreshes. If it disappears,
        // start a new chart on a non-loopback device with the most traffic.
        double best=-1;
        for(int i=0;i<devices.size();++i){
            const auto &p=devices.at(i);
            if(p.key==key){preferred=i;break;}
            if(p.name=="lo" && devices.size()>1)continue;
            const double total=double(p.read)+p.written;
            if(total>best){preferred=i;best=total;}
        }
        if(preferred<0)samples.clear();
        else setTrafficStats(preferred);
    }else if(!error)addPoint(s);
    view.invalidateCache();
    const auto pre=t.nsecsElapsed();
    reconcile();
    const auto merged=t.nsecsElapsed();
    if(oldSummary!=stats)emit summaryChanged();
    emit updated();
    const auto total=t.nsecsElapsed();
    emit measured(all.size(),s.elapsedUs,total/1000);
    if(qEnvironmentVariableIsSet("NKMONITOR_PROFILE"))
        qInfo("profile rows=%d merge_us=%lld bindings_us=%lld total_us=%lld",int(all.size()),(merged-pre)/1000,(total-merged)/1000,total/1000);
}
void Monitor::seedChart(){
    const auto &key=current==Disk?diskKey:netKey;
    for(int i=0;i<HistorySize-1;++i){
        auto point=example(current,i);
        for(const auto &p:std::as_const(point.devices)){
            if(p.key==key){point.lower=p.inRate;point.upper=p.outRate;break;}
        }
        addPoint(point);
    }
}
void Monitor::start(int initial, bool singleFrame){
    current=qBound(0,initial,4);
    column=current==Energy?2:1;
    if(simulated)seedChart();
    if(simulated && singleFrame){timer.stop();publish(example(current,frame));}
    else refresh();
    if(simulated && !rows.isEmpty())select(rows.at(current==Network?0:qMin(3,int(rows.size())-1)).key);
}
void Monitor::schedule(){if(!stopped)timer.start(periodMs());}
void Monitor::refresh(){
    timer.stop();
    if(simulated){if(!background)publish(example(current,frame++));emit sampled(!background);schedule();return;}
    if(busy){pending=true;return;}
    busy=true; discard=false;
    watcher.setFuture(QtConcurrent::run([worker=sampler,page=current,mine=ownOnly,remote=useReader]{
        return remote?Reader::sample(page,mine):worker->take(page,0,mine);
    }));
}
void Monitor::setHostReader(bool on){
    // The source changes only by an explicit user action. A lost connection
    // must never reinterpret a host PID as a local sandbox process.
    if(simulated || on==useReader)return;
    timer.stop();discard=busy;pending=false;
    useReader=on;error=false;
    sampler=std::make_shared<Sampler>();
    samples.clear();stats.clear();all.clear();order.clear();fullOrder.clear();
    netKey.clear();diskKey.clear();view.invalidateCache();
    select({});setDevices({});reconcile();emit settingsChanged();emit summaryChanged();emit updated();
    refresh();
}
void Monitor::switchPage(int n){
    if(n<0||n>4||n==current)return;
    current=n; column=n==Energy?2:1; desc=true; samples.clear();stats.clear();all.clear();fullOrder.clear();
    setDevices({});
    reconcile();emit pageChanged();emit sortingChanged();emit summaryChanged();emit updated();
    if(simulated){
        frame=HistorySize-1;
        seedChart();
    }
    refresh();
}
void Monitor::sortBy(int c){
    if(c<0 || c>=counts[current] || cols[current][c]==Unsupported)return;
    desc=column==c?!desc:(cols[current][c]!=Name && cols[current][c]!=Owner);
    column=c; order.clear();reconcile();emit sortingChanged();
}
void Monitor::filter(const QString &s){auto q=s.trimmed();if(query!=q){query=q;reconcile();}}
void Monitor::select(const QString &id){
    if(selection!=id){selection=id;emit selectionChanged();}
    if(current==Network && !id.isEmpty()){
        for(int i=0;i<devices.size();++i)if(devices.at(i).key==id){chooseSource(i);break;}
    }
}
int Monitor::step(int direction){
    if(rows.isEmpty())return -1;
    int i=0;
    while(i<rows.size() && rows.at(i).key!=selection)++i;
    i=i==rows.size()?0:qBound(0,i+direction,int(rows.size())-1);
    select(rows.at(i).key);return i;
}
QStringList Monitor::details() const {
    for(const auto &p:rows)if(p.key==selection)return display(p);
    return {};
}
void Monitor::setInterval(int v){
    if(v!=1 && v!=2 && v!=5)return;
    seconds=v;emit settingsChanged();schedule();
}
void Monitor::reduceFrequency(bool b){
    if(background==b)return;
    background=b;timer.stop();
    if(b){pending=false;schedule();}else if(!stopped)refresh();
}
void Monitor::toggleMine(){
    if(current==Network)return;
    ownOnly=!ownOnly;fullOrder.clear();reconcile();emit settingsChanged();
    if(!simulated && ownOnly)refresh();
}
Process Monitor::selectedProcess() const {
    for(const auto &p:rows)if(p.key==selection)return p;
    return {};
}
QString Monitor::statusText(char code) const {return state(code,zh);}
QString Monitor::elapsedText(double seconds){return duration(seconds);}
void Monitor::removeFixture(const QString &key){
    if(!simulated || key.isEmpty() || key!=selection || current==Network)return;
    removed.insert(key);
    publish(example(current,frame));
}
void Monitor::togglePause(){
    stopped=!stopped;timer.stop();pending=false;
    if(stopped)discard=busy;
    else refresh();
    emit settingsChanged();
}
void Monitor::toggleLanguage(){
    zh=!zh;emit languageChanged();view.publish(rows,current,true);
    if(!rows.isEmpty())emit dataChanged(index(0),index(rows.size()-1),{Cells});
}
