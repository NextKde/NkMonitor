import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Kos.Ui

ApplicationWindow {
    id: win
    required property string appearance
    required property bool reduceGlass
    required property bool controlsOnLeft
    property Component platformComponent: Qt.createComponent("qrc:/nkmonitor/platform/NativeWindowControls.qml")
    readonly property var platformSlot: adapter.item
    readonly property bool connectedSlot: !!platformSlot && platformSlot.supported===true
    readonly property bool zh: monitor.chinese
    readonly property bool dark: AppTheme.dark
    readonly property bool solid: reduceGlass || scene.GraphicsInfo.api === GraphicsInfo.Software
    readonly property bool lensSampling: segments.sampling
    readonly property int tab: monitor.page
    readonly property string appTitle: zh ? "活动监视器" : "Activity Monitor"
    readonly property string scope: monitor.hostReader ? (zh ? "主机 · 只读" : "Host · Read-only") :
          monitor.sandboxed ? (zh ? "仅沙箱" : "Sandbox only") : tab === 4 ? (zh ? "网络接口" : "Interfaces") : monitor.mine
          ? (zh ? "我的进程" : "My Processes") : (zh ? "所有进程" : "All Processes")
    readonly property string readable: tab===3 && monitor.summary.readable!==undefined ?
        (zh ? " · 可读 " : " · readable ")+monitor.summary.readable+"/"+monitor.summary.count : ""
    width: 1100; height: 720; minimumWidth: 800; minimumHeight: 428
    title: appTitle + " · NkMonitor"
    visible: true
    flags: Qt.Window | Qt.FramelessWindowHint
    color: AppTheme.contentBackground
    font.family: "sans-serif"
    font.pixelSize: 13
    Component.onCompleted: {
        AppTheme.compactDesign = true
        AppTheme.appearanceMode = appearance
        AppTheme.reduceTransparency = reduceGlass
        LiquidStyle.intensityLevel = "light"
    }
    function showInfo() {
        if(!monitor.selected.length || info.visible || networkInfo.visible)return
        if(tab===4)networkInfo.open()
        else info.inspect(false)
    }
    function demoSheet(kind) {
        if(!monitor.demo || win.tab===4)return
        if(kind==="details")showInfo()
        else {
            info.inspect(true)
            if(kind==="force")processInspector.ask(true)
        }
    }
    Shortcut { enabled: !info.visible && !networkInfo.visible; sequence: StandardKey.Find; onActivated: { search.forceActiveFocus(); search.selectAll() } }
    Shortcut { enabled: !info.visible && !networkInfo.visible; sequence: StandardKey.Refresh; onActivated: monitor.refresh() }
    Shortcut { enabled: !info.visible && !networkInfo.visible; sequence: "Ctrl+I"; onActivated: win.showInfo() }
    Shortcut { enabled: !info.visible && !networkInfo.visible; sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { enabled: !info.visible && !networkInfo.visible; sequence: "Ctrl+Tab"; onActivated: monitor.switchPage((win.tab+1)%5) }
    Shortcut { enabled: !info.visible && !networkInfo.visible; sequence: "Ctrl+Shift+Tab"; onActivated: monitor.switchPage((win.tab+4)%5) }
    // The dialog samples this item. Include the opaque table canvas so
    // unpainted row pixels cannot reveal the sharp text beneath the lens.
    Rectangle {
        id: scene
        color: win.color
        anchors.fill: parent
        Rectangle {
            id: chrome
            width: parent.width; height: 54
            color: AppTheme.contentBackground
            MouseArea {
                anchors.fill: parent
                anchors.rightMargin: win.controlsOnLeft?0:controls.width+22
                anchors.leftMargin: win.controlsOnLeft?controls.width+22:0
                property point origin
                onPressed: mouse => origin = Qt.point(mouse.x, mouse.y)
                onPositionChanged: mouse => {
                    if (pressed && Math.hypot(mouse.x-origin.x,mouse.y-origin.y)>4) win.startSystemMove()
                }
                onDoubleClicked: win.visibility === Window.Maximized ? win.showNormal() : win.showMaximized()
            }
        }
        LiquidBackdrop {
            id: chromeCapture
            sourceItem: chrome
            active: !win.solid && win.visible && win.visibility !== Window.Minimized
            registerAsDefault: false
        }
        // Optional WindowControlSlot v2 receives the shared control's real
        // local button geometry and maps it into wl_surface coordinates.
        Loader {
            id: adapter
            active: !!win.platformComponent && win.platformComponent.status===Component.Ready
            sourceComponent: active?win.platformComponent:null
            onLoaded: {
                item.target=controls
                item.buttons=Qt.binding(() => controls.buttonLayout)
                item.enabled=Qt.binding(() => controls.maximizeMode)
            }
        }
        KosWindowControls {
            id: controls
            // A single position binding also works when the side changes
            // during a resize, without briefly stretching the Row.
            x: win.controlsOnLeft?10.5:parent.width-width-10.5
            anchors.verticalCenter: chrome.verticalCenter
            targetWindow: win
            actions: win.controlsOnLeft?["close","minimize","maximize"]:["maximize","minimize","close"]
            maximizeMode: true
            buttonWidth: 22; buttonHeight: 22; circleSize: 14; spacing: 6
            externalDrawing: win.connectedSlot && win.platformSlot.active===true
            hoverGlyphs: !win.connectedSlot || win.platformSlot.hoverGlyphs!==false
        }
        Column {
            objectName: "windowTitle"
            x: win.controlsOnLeft?controls.x+controls.width+15:20
            anchors.verticalCenter: chrome.verticalCenter
            width: actions.x - x - 8
            spacing: 0
            Text {
                width: parent.width; text: win.appTitle
                color: AppTheme.text; font.pixelSize: 14; font.weight: Font.Bold
                elide: Text.ElideRight
            }
            Text {
                width: parent.width; color: AppTheme.mutedText; font.pixelSize: 11
                text: win.scope + win.readable + (monitor.paused ? (win.zh?" · 已暂停":" · Paused") : monitor.demo ? (win.zh?" · 演示":" · Demo") : "")
                elide: Text.ElideRight
            }
        }
        LiquidActionButtonGroup {
            id: actions
            anchors.right: more.left; anchors.rightMargin: 9
            anchors.verticalCenter: chrome.verticalCenter
            icons: ["xmark_octagon","info","refreshRounded"]
            labels: win.zh ? ["退出进程…","查看信息","立即刷新"] : ["Quit process…","Inspect","Refresh now"]
            objectNames: ["quitAction","infoAction","refreshAction"]
            enabledActions: [!monitor.readOnly && win.tab!==4 && monitor.selected.length>0, monitor.selected.length>0, true]
            showDividers: false
            buttonSize: 32; iconSize: 17
            materialForm: win.solid; backdrop: chromeCapture
            onTriggered: i => { if(i===0)info.inspect(true); else if(i===1)win.showInfo(); else monitor.refresh() }
        }
        LiquidActionButton {
            id: more; objectName: "moreAction"
            anchors.right: segments.left; anchors.rightMargin: 9
            anchors.verticalCenter: chrome.verticalCenter
            toolbarAction: true; iconOnly: true; iconName: "ellipsis_circle"; hasMenu: true
            width: 48; height: 32; iconSize: 18
            materialForm: win.solid; backdrop: chromeCapture
            Accessible.name: win.zh ? "显示与刷新选项" : "View and update options"
            KosToolTip { target: more; text: more.Accessible.name }
            onClicked: menu.openAtAnchor()
        }
        LiquidSegmentedControl {
            id: segments; objectName: "segments"
            width: Math.min(392, Math.max(290, win.width * .36)); height: 34
            anchors.right: search.left; anchors.rightMargin: 10
            anchors.verticalCenter: chrome.verticalCenter
            labels: win.zh ? ["CPU","内存","能耗","磁盘","网络"] : ["CPU","Memory","Energy","Disk","Network"]
            currentIndex: win.tab
            materialForm: win.solid; backdrop: chromeCapture
            mutedTextColor: AppTheme.text
            selectedFontWeight: Font.DemiBold
            onSelectionRequested: i => monitor.switchPage(i)
        }
        LiquidTextField {
            id: search; objectName: "searchField"
            width: Math.max(124,Math.min(212,win.width*.193-Math.max(0,920-win.width)*.22)); height: 32
            anchors.right: win.controlsOnLeft?parent.right:controls.left
            anchors.rightMargin: win.controlsOnLeft?14:6
            anchors.verticalCenter: chrome.verticalCenter
            materialForm: win.solid; backdrop: chromeCapture; liquidFinish: true
            leftPadding: 30; rightPadding: 26
            placeholderText: win.zh ? "搜索" : "Search"
            Accessible.name: win.zh ? "查找名称、用户或 PID" : "Search names, users or PIDs"
            onTextChanged: searchDelay.restart()
            Keys.onEscapePressed: { clear(); table.forceActiveFocus() }
            Keys.onReturnPressed: { table.forceActiveFocus(); table.move(1) }
            Timer { id: searchDelay; interval: 95; onTriggered: monitor.filter(search.text) }
            VectorIcon {
                anchors.left: parent.left; anchors.leftMargin: 9
                anchors.verticalCenter: parent.verticalCenter
                size: 15; color: AppTheme.mutedText; name: "search"
            }
            ToolButton {
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22; visible: search.text.length>0
                Accessible.name: win.zh ? "清除搜索" : "Clear search"
                background: Item {}
                contentItem: VectorIcon { name: "xmark_circle_fill"; size: 14; color: AppTheme.mutedText }
                onClicked: { search.clear(); search.forceActiveFocus() }
            }
        }
        Rectangle {
            id: scopeBar
            objectName: "scopeNotice"
            anchors.top: chrome.bottom
            width: parent.width; height: visible ? 29:0
            visible: monitor.readOnly
            color: AppTheme.withAlpha(AppTheme.accent,win.dark?.15:.065)
            Text {
                anchors.left: parent.left; anchors.leftMargin: 20
                anchors.right: toggleSource.left; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                color: AppTheme.text; font.pixelSize: 12
                elide: Text.ElideRight; textFormat: Text.PlainText
                text: monitor.hostReader ? (monitor.failed ?
                    (win.zh?"未连接。请在主机运行 nkmonitor-reader --serve，应用会自动重试。":
                            "Disconnected. Run nkmonitor-reader --serve on the host. Retrying automatically.") :
                    (win.zh?"主机助手提供只读数据，无法在此退出进程。":
                            "Read-only host data. Process actions are disabled.")) :
                    win.tab===4 ? (win.zh?"仅显示沙箱网络接口。":"Only sandbox network interfaces are visible.") :
                    (win.zh?"仅列出沙箱进程。底部系统计数器可能包含沙箱外的活动。":
                            "Only sandbox processes are listed. System counters may include activity outside the sandbox.")
            }
            Button {
                id: toggleSource
                objectName: "toggleSource"
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                height: 26; flat: true; font.pixelSize: 12
                text: monitor.hostReader ? (monitor.sandboxed?
                    (win.zh?"返回沙箱":"Use sandbox"):(win.zh?"返回本机":"Use local data")):
                    (win.zh?"连接只读助手":"Connect reader")
                contentItem: Text {
                    text: toggleSource.text; font.pixelSize: 12; font.weight: Font.DemiBold
                    color: AppTheme.accent; verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle { radius: 6; color: toggleSource.hovered||toggleSource.activeFocus ?
                                AppTheme.withAlpha(AppTheme.accent,.14):"transparent" }
                onClicked: monitor.setHostReader(!monitor.hostReader)
            }
        }
        ProcessTable {
            id: table
            anchors.top: scopeBar.bottom; anchors.bottom: footer.top
            width: scene.width
            onInspect: win.showInfo()
        }
        Stats {
            id: footer
            anchors.bottom: parent.bottom; width: scene.width; height: 113
        }
    }
    LiquidPopover {
        id: menu
        sourceItem: scene; anchorItem: more; width: 214
        LiquidPopoverItem {
            objectName: "mineAction"; visible: win.tab !== 4; height: visible ? 30 : 0
            text: monitor.mine ? (win.zh?"显示所有进程":"Show all processes") : (win.zh?"仅显示我的进程":"Only my processes")
            iconName: "person"; onTriggered: monitor.toggleMine()
        }
        LiquidPopoverItem {
            objectName: "pauseAction"
            text: monitor.paused ? (win.zh?"恢复刷新":"Resume") : (win.zh?"暂停刷新":"Pause updates")
            iconName: monitor.paused ? "play_fill":"pause"; onTriggered: monitor.togglePause()
        }
        Repeater {
            model: [1,2,5]
            LiquidPopoverItem {
                required property int modelData
                iconName: monitor.interval===modelData ? "check":"clock"
                text: win.zh ? "每 "+modelData+" 秒刷新" : "Every "+modelData+(modelData===1?" second":" seconds")
                onTriggered: monitor.setInterval(modelData)
            }
        }
        LiquidPopoverItem {
            iconName: win.dark?"sun_max":"moon"
            text: win.dark ? (win.zh?"浅色外观":"Light appearance") : (win.zh?"深色外观":"Dark appearance")
            onTriggered: AppTheme.appearanceMode = win.dark?"light":"dark"
        }
        LiquidPopoverItem { iconName: "globe"; text: win.zh?"English":"简体中文"; onTriggered: monitor.toggleLanguage() }
    }
    ProcessDialog {
        id: info
        sourceItem: scene
        reduceTransparency: win.solid
    }
    LiquidDialog {
        id: networkInfo; objectName: "networkInfo"
        sourceItem: scene; width: 370
        title: win.tab===4 ? (win.zh?"网络接口":"Interface") : (win.zh?"进程信息":"Process information")
        standardButtons: Dialog.Close; closeText: win.zh?"关闭":"Close"
        property var values: []
        onAboutToShow: values=monitor.details()
        Connections {
            target: monitor
            function onUpdated(){if(networkInfo.visible)networkInfo.values=monitor.details()}
            function onSelectionChanged(){if(networkInfo.visible && monitor.selected==="")networkInfo.close()}
        }
        contentItem: Column {
            spacing: 8
            Repeater {
                model: networkInfo.values
                Row {
                    required property int index; required property string modelData
                    spacing: 8
                    Text { width: 117; color: AppTheme.mutedText; font.pixelSize: 13; text: table.headings[parent.index]||"" }
                    Text { width: 186; color: AppTheme.text; font.pixelSize: 13; text: parent.modelData; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                }
            }
        }
    }
    KosWindowResizeHandles { targetWindow: win }
}
