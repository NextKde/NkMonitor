// This drives real window coordinates only with the deterministic fixture.
static bool processActions(QQuickWindow *w, Monitor &m, Inspector &sheet) {
    if (!m.demo() || m.page()!=Cpu || !sheet.mode().isEmpty())return false;
    if (!m.paused())m.togglePause();
    const auto original=m.rowCount();
    auto click=[w](const QString &id, bool twice=false) {
        auto target=item(w->contentItem(),id);
        if(!target || !target->isVisible() || !target->isEnabled()){
            qWarning()<<"Missing/disabled action"<<id;return false;
        }
        const auto at=target->mapToScene({target->width()/2,target->height()/2}).toPoint();
        if(!QRect(QPoint(),w->size()).contains(at))return false;
        if(twice)QTest::mouseDClick(w,Qt::LeftButton,{},at);
        else QTest::mouseClick(w,Qt::LeftButton,{},at);
        QTest::qWait(280);
        return true;
    };
    auto check=[&](const QString &mode) {
        if(sheet.mode()==mode)return true;
        qWarning()<<"Unexpected inspector mode"<<sheet.mode()<<"expected"<<mode;return false;
    };
    if(!click("entry1",true) || !check("details") || !sheet.permitted())return false;
    QTest::keyClick(w,Qt::Key_Tab,Qt::ControlModifier); QTest::qWait(90);
    if(m.page()!=Cpu || !click("requestQuit") || !check("quit") ||
       !click("requestForce") || !check("force") || !click("cancelInspector") ||
       !check("") || m.rowCount()!=original)return false;
    if(!click("infoAction") || !check("details"))return false;
    QTest::keyClick(w,Qt::Key_Escape); QTest::qWait(300);
    if(!check("") || !click("quitAction") || !check("quit") ||
       !click("confirmQuit") || !check("result") || sheet.reason()!="demoQuit" ||
       !click("cancelInspector") || !check(""))return false;
    if(m.rowCount()!=original-1 || !m.selected().isEmpty())return false;
    if(!click("moreAction") || !click("mineAction") || !m.mine()
       || m.rowCount()>=original-1 || !click("moreAction") ||
       !click("mineAction") || m.mine() || m.rowCount()!=original-1)return false;
    w->resize(800,428);QTest::qWait(180);
    if(!click("entry1") || !click("quitAction") || !check("quit") ||
       !click("requestForce") || !check("force") ||
       !click("confirmQuit") || !check("result") || sheet.reason()!="demoForce" ||
       !click("cancelInspector") || !check(""))return false;
    m.refresh();QTest::qWait(100);
    if(m.rowCount()!=original-2 || sheet.reads()!=0)return false;
    qInfo()<<"Double click, Info, modal keyboard guard, cancel, demo quit/force and owner filter passed";
    return true;
}
