#include "monitor.h"
#include "inspector.h"
#include <QCommandLineParser>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSGRendererInterface>
#include <QElapsedTimer>
#include <QTimer>
#include <QLocale>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#ifdef NKMONITOR_TESTING
#include <QTest>
#include <QSignalSpy>
#include <QQmlComponent>
#include <QJSValue>
#include <algorithm>
#include <vector>
#endif

namespace {
qint64 rssKiB() {
    QFile f("/proc/self/status");
    if(f.open(QIODevice::ReadOnly))
        for(const auto &line:f.readAll().split('\n'))
            if(line.startsWith("VmRSS:"))return line.simplified().split(' ').value(1).toLongLong();
    return -1;
}
double cpuTime() {
    timespec ts{};clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec+ts.tv_nsec/1e9;
}
void measure(Monitor *model, int seconds) {
    QTimer::singleShot(2600,model,[model,seconds]{
        struct Run {
            QElapsedTimer clock;
            double start=cpuTime();
            qint64 rss=rssKiB(),rows=0;
            QList<int> scans,applies;
        };
        auto run=std::make_shared<Run>();run->clock.start();
        QObject::connect(model,&Monitor::measured,model,[run](int count,int us,int apply) {
            run->rows+=count;run->scans<<us;run->applies<<apply;
        });
        QTimer::singleShot(seconds*1000,Qt::PreciseTimer,model,[run,model] {
            const double duration=run->clock.nsecsElapsed()/1.e9, cpu=cpuTime()-run->start;
            const int n=run->scans.size();
            rusage r{};getrusage(RUSAGE_SELF,&r);
            auto p95=[](QList<int> &values){
                if(values.isEmpty())return -1;
                std::sort(values.begin(),values.end());
                return values.at(qCeil(values.size()*.95)-1);
            };
            qInfo("source=%s readOnly=%d sandboxed=%d page=%d failed=%d",
                  model->hostReader()?"reader":model->sandboxed()?"sandbox":"native",
                  model->readOnly(),model->sandboxed(),model->page(),model->failed());
            const auto endRss=rssKiB();
            const long observedPeak=qMax(long(r.ru_maxrss),long(qMax(endRss,run->rss)));
            qInfo("live interval=%ds duration=%.3fs samples=%d avg_rows=%.1f CPU_one_core=%.3f%% RSS_start=%lldKiB RSS_end=%lldKiB maxRSS=%ldKiB scan_p95=%dus apply_p95=%dus",
                   model->interval(),duration,n,n?double(run->rows)/n:0,100*cpu/duration,run->rss,endRss,
                   observedPeak,p95(run->scans),p95(run->applies));
            if(model->page()==Cpu && !model->hostReader() && !model->sandboxed()){
                // Report only aggregate scope, once per explicit measurement.
                const auto self=QString::number(QCoreApplication::applicationPid())+':';
                const auto parent=QString::number(::getppid())+':';
                int seen=0, launcher=0;
                for(int i=0;i<model->rowCount();++i){
                    const auto key=model->index(i).data(Monitor::Key).toString();
                    seen+=key.startsWith(self);
                    launcher+=key.startsWith(parent);
                }
                qInfo("native self=%d parent=%d other_rows=%d",seen,launcher,model->rowCount()-seen);
            }
            if(model->page()==Cpu)qInfo("cpu valid=%d",model->summary().contains("user")&&model->summary().contains("system"));
            if(model->page()==Memory)qInfo("memory valid=%d",model->summary().value("physical",-1).toLongLong()>0);
            if(model->page()==Disk || model->page()==Network) {
                auto stats=model->summary();
                qInfo("traffic page=%d devices=%d validReadRate=%d validWriteRate=%d readable=%d",model->page(),
                    int(model->sources().size()),stats.contains("inRate") && stats["inRate"].toDouble()>=0,
                    stats.contains("outRate") && stats["outRate"].toDouble()>=0,stats.value("readable",-1).toInt());
            }
            if(model->page()==Energy)qInfo("energy packageWattsAvailable=%d",model->summary().value("watts",-1).toDouble()>=0);
            QCoreApplication::exit(n && run->rows>0 && !model->failed()?0:1);
        });
    });
}
#ifdef NKMONITOR_TESTING
#include "../tests/benchmark.h"
QQuickItem *item(QQuickItem *root,const QString &name){
    if(root->objectName()==name)return root;
    for(auto child:root->childItems())if(auto found=item(child,name))return found;
    return nullptr;
}
#include "../tests/controls.h"
#include "../tests/processui.h"
bool scheduleTest(QQuickWindow *w,Monitor &m) {
    auto *graph=item(w->contentItem(),"sampleGraph");
    if(!graph)return false;
    QSignalSpy samples(&m,&Monitor::sampled);
    QSignalSpy published(&m,&Monitor::updated);
    QSignalSpy paints(graph,SIGNAL(drew()));
    if(!paints.isValid())return false;
    auto clear=[&]{samples.clear();published.clear();paints.clear();};
    auto record=[&](const char *phase){
        qInfo("schedule %s visibility=%d ms=%d samples=%d published=%d paints=%d history=%d",phase,int(w->visibility()),
            m.periodMs(),int(samples.size()),int(published.size()),int(paints.size()),int(m.history().size()));
    };
    m.setInterval(1);clear();
    QTest::qWait(2220);record("foreground");
    if(samples.size()<1 || paints.isEmpty() || published.isEmpty())return false;
    m.togglePause();QTest::qWait(130);clear();
    QTest::qWait(2200);record("paused");
    if(!samples.isEmpty() || !published.isEmpty() || !paints.isEmpty())return false;
    m.togglePause();QTest::qWait(300);
    for(bool minimize:{true,false}) {
        if(minimize)w->showMinimized();else w->hide();
        QTest::qWait(100);clear();
        const auto before=m.history();
        QTest::qWait(10500);
        record(minimize?"minimized":"hidden");
        if(w->visibility()!=(minimize?QWindow::Minimized:QWindow::Hidden)||m.periodMs()!=10000 ||
           samples.size()!=1 || samples.first().first().toBool() || !published.isEmpty() ||
           before!=m.history() || !paints.isEmpty())return false;
        clear();w->showNormal();QTest::qWait(650);record("restored");
        if(m.periodMs()!=1000 || published.isEmpty() || paints.isEmpty())return false;
    }
    return true;
}
bool exercise(QQuickWindow *w,Monitor &m) {
    auto click=[w](const QString &id,qreal fraction=.5) {
        auto target=item(w->contentItem(),id);
        if(!target||!target->isVisible()){qWarning()<<"Missing"<<id;return false;}
        QTest::mouseClick(w,Qt::LeftButton,{},target->mapToScene({target->width()*fraction,target->height()/2}).toPoint());
        QTest::qWait(85);return true;
    };
    const int n=m.rowCount();
    if(!click("sort1") || m.descending())return false;
    if(!click("sort1") || !m.descending())return false;
    if(!click("segments",.3)||m.page()!=Memory)return false;
    if(!click("searchField"))return false;
    for(auto key:{Qt::Key_N,Qt::Key_K,Qt::Key_M,Qt::Key_A,Qt::Key_I,Qt::Key_L})QTest::keyClick(w,key);
    QTest::qWait(180);
    if(m.rowCount()!=1 || m.data(m.index(0),Monitor::Cells).toStringList().first()!="NkMail")return false;
    QTest::keyClick(w,Qt::Key_Escape);QTest::qWait(170);
    if(m.rowCount()!=n||!click("entry0")||m.selected().isEmpty())return false;
    const auto selected=m.selected();
    m.refresh();
    if(m.selected()!=selected || !click("segments",.1)||m.page()!=Cpu)return false;
    if(!click("entry1") || !click("infoAction"))return false;
    QTest::qWait(230);
    auto *dialog=w->findChild<QObject*>("inspector");
    if(!dialog || !dialog->property("visible").toBool())return false;
    QTest::keyClick(w,Qt::Key_Escape);QTest::qWait(260);
    if(!click("moreAction"))return false;
    QTest::qWait(190);
    if(!click("pauseAction") || !m.paused())return false;
    QTest::qWait(220);
    if(!click("segments",.70)||m.page()!=Disk||m.sources().size()!=2)return false;
    const auto previous=m.summary().value("device");
    if(!click("trafficSource"))return false;
    QTest::qWait(200);
    if(!click("sourceOption1")||previous==m.summary().value("device") || m.history().size()!=1)return false;
    QTest::qWait(220);
    if(!click("sort2")||m.sortColumn()!=2 || !click("segments",.9)||m.page()!=Network)return false;
    if(!click("entry1")||m.summary().value("device")!=m.details().first())return false;
    if(!click("segments",.1)||m.page()!=Cpu)return false;
    m.publish(generatedRows(500,1,true));QTest::qWait(130);
    auto list=item(w->contentItem(),"processList");
    if(!list)return false;
    const auto id=m.index(250).data(Monitor::Key).toString();
    m.select(id);
    list->setProperty("contentY",6110);
    QTest::qWait(140);
    const auto initial=list->property("contentY").toDouble();
    m.publish(generatedRows(500,9,true));QTest::qWait(160);
    if(initial<5000 || qAbs(list->property("contentY").toDouble()-initial)>1 || m.selected()!=id)return false;
    qInfo()<<"UI sort, search, clear, selection, refresh, details, pause, disk picker, network and scroll passed";
    return true;
}
#endif
}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    QCoreApplication::setApplicationName("NkMonitor");
    QGuiApplication::setDesktopFileName("org.nextkde.NkMonitor");
    QGuiApplication::setWindowIcon(QIcon(":/nkmonitor/icon/org.nextkde.NkMonitor.svg"));
    QCoreApplication::setApplicationVersion(NKMONITOR_VERSION);
    QQuickStyle::setStyle("Basic");
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    QCommandLineParser parser; parser.addHelpOption();parser.addVersionOption();
    parser.addOptions({
        {"demo","Use a deterministic synthetic process list."},
#ifdef NKMONITOR_FLATPAK
        {"read-only-host","Connect to an explicitly started local nkmonitor-reader. Never enable process actions."},
#endif
        {"controls","Window controls on the right (default) or left.","side","right"},
        {"language","system, zh_CN or en","code","system"},
        {"theme","system, light or dark","name","system"},
        {"page","cpu, memory, energy, disk or network","name","cpu"},
        {"interval","Refresh every 1, 2 or 5 seconds.","seconds","2"},
        {"scene","Choose main, details, quit or force for a synthetic screenshot.","name","main"},
        {"screenshot","Capture only this synthetic demo window, then quit.","file"},
        {"measure","Measure this live process after warm-up and print aggregate metrics.","seconds"},
        {"reduce-transparency","Use the solid accessibility fallback."}
    });
#ifdef NKMONITOR_TESTING
    parser.addOption({"check-actions","Exercise only demo process actions and filters."});
    parser.addOption({"check-controls","Verify window actions, geometry and the optional adapter contract."});
    parser.addOption({"check-scheduling","Test pause, minimization, hide and restore in a live window."});
    parser.addOption({"benchmark","Time synthetic rows in the real CPU window (4, 100, 500 or 1000).","rows"});
    parser.addOption({"self-test","Run the demo-only UI smoke test."});
#endif
    parser.process(app);
    const QString theme=parser.value("theme"), lang=parser.value("language"), path=parser.value("screenshot");
    const bool demo=parser.isSet("demo");
    const QString scene=parser.value("scene");
    const int page=QStringList{"cpu","memory","energy","disk","network"}.indexOf(parser.value("page"));
    const int interval=parser.value("interval").toInt(), duration=parser.value("measure").toInt();
#ifdef NKMONITOR_FLATPAK
    const bool useReader=parser.isSet("read-only-host");
#else
    constexpr bool useReader=false;
#endif
    if((demo && useReader) || !QStringList{"main","details","quit","force"}.contains(scene)
       || (scene!="main" && (!demo || path.isEmpty() || page==Network))
       || !QStringList{"left","right"}.contains(parser.value("controls")) || page<0 || !QStringList{"light","dark","system"}.contains(theme)
       || !QStringList{"zh_CN","en","system"}.contains(lang) || !QList{1,2,5}.contains(interval)
       || (parser.isSet("screenshot")&&(!demo||path.isEmpty()||QFile::exists(path)))
       || (parser.isSet("measure")&&(demo||duration<5||duration>3600)))parser.showHelp(2);
    const bool zh=lang=="zh_CN"||(lang=="system"&&QLocale::system().language()==QLocale::Chinese);
    Monitor model(demo,zh,useReader);model.setInterval(interval);model.start(page,!path.isEmpty());
    Inspector inspector(model);
    if(demo && !path.isEmpty() && page!=Network){
        for(int i=0;i<model.rowCount();++i)if(model.index(i).data().toString()=="Firefox"){
            model.select(model.index(i).data(Monitor::Key).toString());break;
        }
    }
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("processInspector",&inspector);
    engine.rootContext()->setContextProperty("monitor",&model);
    engine.setInitialProperties({{"appearance",theme},{"reduceGlass",parser.isSet("reduce-transparency")},{"controlsOnLeft",parser.value("controls")=="left"}});
    engine.loadFromModule("NextKde.Monitor","Main");
    if(engine.rootObjects().isEmpty())return 2;
    auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if(!window)return 2;
    QObject::connect(window,&QWindow::visibilityChanged,&model,[&model](QWindow::Visibility state){
        model.reduceFrequency(state==QWindow::Minimized||state==QWindow::Hidden);
    });
    if(duration)measure(&model,duration);
    if(scene!="main")QTimer::singleShot(420,window,[window,scene]{
        if(!QMetaObject::invokeMethod(window,"demoSheet",Q_ARG(QVariant,scene)))QCoreApplication::exit(5);
    });
    if(!path.isEmpty())QTimer::singleShot(1470,window,[window,path,&inspector,scene]{
        if(scene!="main" && inspector.mode()!=scene){QCoreApplication::exit(5);return;}
        const auto screenshot=window->grabWindow();
        qInfo()<<"Demo window"<<screenshot.size()<<window->rendererInterface()->graphicsApi()
               <<"shared lens sampling"<<window->property("lensSampling").toBool();
        QCoreApplication::exit(!screenshot.isNull()&&screenshot.save(path,"PNG")?0:3);
    });
#ifdef NKMONITOR_TESTING
    if(parser.isSet("check-actions")){
        if(!demo || !path.isEmpty() || page!=Cpu || parser.isSet("self-test") ||
           parser.isSet("benchmark") || parser.isSet("check-controls"))return 2;
        QTimer::singleShot(450,window,[window,&model,&inspector]{
            QCoreApplication::exit(processActions(window,model,inspector)?0:9);
        });
    }
    if(parser.isSet("check-controls")){
        if(!demo || !path.isEmpty() || parser.isSet("self-test") || parser.isSet("benchmark"))return 2;
        QGuiApplication::setQuitOnLastWindowClosed(false);
        QTimer::singleShot(400,window,[window,&engine]{QCoreApplication::exit(checkControls(window,engine)?0:8);});
    }
    if(parser.isSet("check-scheduling")){
        if(demo || duration || parser.isSet("self-test") || page!=Cpu)return 2;
        QGuiApplication::setQuitOnLastWindowClosed(false);
        QTimer::singleShot(650,window,[window,&model]{QCoreApplication::exit(scheduleTest(window,model)?0:7);});
    }
    if(parser.isSet("benchmark")){
        int n=parser.value("benchmark").toInt();
        if(!demo || !path.isEmpty() || page!=Cpu || !QList{4,100,500,1000}.contains(n) || parser.isSet("self-test"))return 2;
        QTimer::singleShot(400,window,[window,&model,n]{QCoreApplication::exit(runBenchmark(window,model,n)?0:6);});
    }
    if(parser.isSet("self-test")){
        if(!demo || !path.isEmpty())return 2;
        QTimer::singleShot(450,window,[window,&model]{QCoreApplication::exit(exercise(window,model)?0:4);});
    }
#endif
    return app.exec();
}
