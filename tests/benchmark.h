// Compiled only for BUILD_TESTING. Use the production application and QML delegates.
#include <QSignalSpy>
#include <QAbstractItemModel>
#include <algorithm>
#include <vector>
static Snapshot generatedRows(int count, int tick, bool reorder) {
    auto s=example(Cpu, tick+119);
    const auto seed=s.rows;
    s.rows.clear();s.rows.reserve(count);
    int threads=0;
    for(int i=0;i<count;++i) {
        auto row=seed.at(i%seed.size());
        row.pid=32000+i;row.start=6720+i;
        row.name=QString(i%10 ? "Task %1":"Match %1").arg(i);
        row.key=QString::number(row.pid)+":"+QString::number(row.start);
        row.cpu=reorder?((i*7919+tick*1237+i*tick*43)%9973)*.01:100.-(i*.08)+tick*.005;
        row.seconds=100.+i*.25+tick*.1;
        threads+=row.threads;
        s.rows.push_back(std::move(row));
    }
    s.summary["count"]=count;
    s.summary["threads"]=threads;
    return s;
}
static qint64 highWaterKiB() {
    QFile f("/proc/self/status");
    if(f.open(QIODevice::ReadOnly))for(const auto &line:f.readAll().split('\n'))
        if(line.startsWith("VmHWM:"))return line.simplified().split(' ').value(1).toLongLong();
    return -1;
}
static bool runBenchmark(QQuickWindow *window,Monitor &model,int count) {
    if(!model.paused()) model.togglePause();
    QSignalSpy swaps(window,&QQuickWindow::frameSwapped);
    QSignalSpy resets(&model,&QAbstractItemModel::modelReset);
    auto drive=[&] {
        swaps.clear();window->update();
        return swaps.wait(2000);
    };
    model.publish(generatedRows(count,0,false));
    if(!drive() || model.rowCount()!=count)return false;
    const auto rss=rssKiB();
    const QString key=model.index(2).data(Monitor::Key).toString();
    model.select(key);
    for(int i=0;i<3;++i){model.publish(generatedRows(count,i,false));if(!drive())return false;}
    auto report=[&](const char *phase,int rounds,auto operation) {
        QList<qint64> blocking,finished,thread;
        auto cpuUs=[]{
            timespec ts{};clock_gettime(CLOCK_THREAD_CPUTIME_ID,&ts);
            return qint64(ts.tv_sec)*1000000+ts.tv_nsec/1000;
        };
        for(int i=0;i<rounds;++i){
            // Construct the synthetic sample outside the timed region.
            auto task=operation(i);
            const auto start=cpuUs();
            QElapsedTimer timer;timer.start();
            task();blocking.append(timer.nsecsElapsed()/1000);
            thread.append(cpuUs()-start);
            if(!drive())return false;
            finished.append(timer.nsecsElapsed()/1000);
        }
        std::sort(blocking.begin(),blocking.end());
        std::sort(finished.begin(),finished.end());
        std::sort(thread.begin(),thread.end());
        const int p95=qCeil(rounds*.95)-1;
        qInfo("synthetic rows=%d phase=%s n=%d p50_us=%lld p95_us=%lld max_us=%lld frame_p95_us=%lld rss_base_kib=%lld rss_kib=%lld peak_kib=%lld gui_cpu_p50_us=%lld gui_cpu_p95_us=%lld",
              count,phase,rounds,blocking[rounds/2],blocking[p95],blocking.last(),finished[p95],rss,rssKiB(),highWaterKiB(),thread[rounds/2],thread[p95]);
        return true;
    };
    auto update=[&](int i,bool shuffle){
        return [&,s=generatedRows(count,i+3,shuffle)]() mutable {model.publish(std::move(s));};
    };
    if(!report("steady",20,[&](int i){return update(i,false);}) ||
       !report("reorder",40,[&](int i){return update(i,true);}) || model.selected()!=key)return false;
    if(!report("sort",20,[&](int){return [&]{model.sortBy(1);};}) || model.selected()!=key)return false;
    if(!report("filter",20,[&](int i){return [&,i]{model.filter(i%2?"":"Match");};}))return false;
    // Stable linear congruential sequence. Replace a disjoint batch of 5%
    // of identities each tick; keep the selected first process alive.
    if(count>=100) {
        auto current=generatedRows(count,0,true);
        model.publish(current);
        const auto first=current.rows.first().key;
        model.select(first);
        quint32 seed=0x4e4b0003u;
        auto churn=[&](int turn) {
            const int batch=count/20;
            for(int i=0;i<batch;++i){
                const int pos=1+(turn*batch+i)%(count-1);
                auto &row=current.rows[pos];
                row.pid=100000+turn*batch+i;row.start+=500000;
                row.key=QString::number(row.pid)+":"+QString::number(row.start);
            }
            for(auto &row:current.rows){
                seed=1664525u*seed+1013904223u;
                row.cpu=double(seed%10000u)/100.;
            }
            return [&,s=current]() mutable {model.publish(std::move(s));};
        };
        if(!report("churn",20,churn) || model.selected()!=first)return false;
    }
    return resets.isEmpty() && model.rowCount()==count && model.history().size()<=120;
}
