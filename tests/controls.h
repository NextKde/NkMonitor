// Exercises real client buttons. The stub below only simulates protocol state.
static bool checkControls(QQuickWindow *w,QQmlApplicationEngine &engine) {
    auto fail=[&](int line){qWarning()<<"Window control check failed at line"<<line<<w->size()<<w->visibility()<<w->property("controlsOnLeft");return false;};
    auto find=[&](const char *name){return item(w->contentItem(),name);};
    auto *controls=find("windowControls"),*close=find("windowcloseButton");
    auto *search=find("searchField"),*title=find("windowTitle"),*segments=find("segments");
    if(!controls || !search || !title || !segments || !close)return fail(__LINE__);
    auto last=[](QQuickItem *p){return p->mapToScene(QPointF(p->width(),0)).x();};
    auto first=[](QQuickItem *p){return p->mapToScene(QPointF()).x();};
    auto buttons=[](QObject *o,const char *key) {
        auto value=o->property(key);
        return value.canConvert<QJSValue>()?value.value<QJSValue>().toVariant().toList():value.toList();
    };
    QQmlComponent stub(&engine);
    stub.setData("import QtQuick\nItem {property Item target;property var buttons;property bool supported:true;property bool active:false;property bool hoverGlyphs:false}",QUrl());
    if(stub.isError())return fail(__LINE__);
    w->setProperty("platformComponent",QVariant::fromValue(&stub));
    QTest::qWait(45);
    auto *slot=w->property("platformSlot").value<QObject *>();
    if(!slot || slot->property("target").value<QObject*>()!=controls || controls->property("externalDrawing").toBool())return fail(__LINE__);
    for(bool left:{false,true,false}){
        w->setProperty("controlsOnLeft",left);
        for(int width:{800,920,1100,1536}){
            w->resize(width,720);QTest::qWait(110);
            auto layout=buttons(slot,"buttons");
            qInfo()<<"layout"<<left<<width<<first(controls)<<title->width()<<last(search)<<layout.value(0).toMap()["action"];
            if(layout.size()!=3 || layout!=buttons(controls,"buttonLayout"))return fail(__LINE__);
            const QStringList actions=left?QStringList{"close","minimize","maximize"}:QStringList{"maximize","minimize","close"};
            for(int i=0;i<3;++i){
                const auto rect=layout.at(i).toMap();
                const auto xy=controls->mapToScene({rect["x"].toReal(),rect["y"].toReal()});
                if(rect["action"]!=actions[i] || rect["width"]!=14 || rect["height"]!=14 ||
                   qAbs(xy.x()-(left?14.5:width-84.5)-28*i)>.51 || qAbs(xy.y()-20)>.51)return fail(__LINE__);
            }
            if(!left && qAbs(first(controls)+4-last(search)-10)>.51)return fail(__LINE__);
            if(left && last(controls)>first(title))return fail(__LINE__);
            if(title->width()<75 || last(segments)>first(search) || last(title)>first(segments))return fail(__LINE__);
            if(!left && width==1100)qInfo()<<"Right controls (local logical rectangles)"<<layout<<"origin"<<first(controls);
        }
    }
    const auto width=controls->width();
    slot->setProperty("active",true);QTest::qWait(50);
    close=find("windowcloseButton");
    if(!close || close->opacity()!=0 || close->isEnabled() || controls->width()!=width)return fail(__LINE__);
    slot->setProperty("supported",false);QTest::qWait(45);
    if(close->opacity()!=1 || !close->isEnabled())return fail(__LINE__);
    slot->setProperty("supported",true);
    slot->setProperty("active",false);
    if(close->opacity()!=1 || !close->isEnabled() || controls->property("hoverGlyphs").toBool())return fail(__LINE__);
    slot->setProperty("active",true);
    w->setProperty("platformComponent",QVariant::fromValue<QQmlComponent*>(nullptr));QTest::qWait(50);
    if(controls->property("externalDrawing").toBool() || close->opacity()!=1 || !close->isEnabled())return fail(__LINE__);
    w->resize(1100,720);QTest::qWait(100);
    auto click=[&](const char *name){
        auto *p=find(name);if(!p || !p->isEnabled())return fail(__LINE__);
        const auto point=p->mapToScene({p->width()/2,p->height()/2}).toPoint();
        QTest::mouseClick(w,Qt::LeftButton,{},point);
        QTest::qWait(170);return true;
    };
    if(!click("windowfullscreenButton") || w->visibility()!=QWindow::Maximized)return fail(__LINE__);
    if(!click("windowfullscreenButton") || w->visibility()!=QWindow::Windowed)return fail(__LINE__);
    if(!click("windowminimizeButton") || w->visibility()!=QWindow::Minimized)return fail(__LINE__);
    w->showNormal();QTest::qWait(150);
    if(!click("windowcloseButton") || w->isVisible())return fail(__LINE__);
    qInfo()<<"Geometry, fallback actions and simulated takeover/release passed";
    return true;
}
