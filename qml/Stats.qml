import QtQuick
import QtQuick.Controls
import Kos.Ui

Rectangle {
    id: footer
    readonly property int page: monitor.page
    readonly property var s: monitor.summary
    readonly property bool zh: monitor.chinese
    readonly property bool memory: page===1
    readonly property bool traffic: page>=3
    readonly property bool disk: page===3
    readonly property bool tall: memory || traffic
    readonly property string label: s.device ?? "—"
    readonly property bool canSelect: traffic && monitor.sources.length>1
    readonly property color separator: AppTheme.withAlpha(AppTheme.text,AppTheme.dark?.29:.23)
    readonly property color blue: AppTheme.dark?"#53bcff":"#189ce5"
    readonly property color red: AppTheme.dark?"#ff666b":"#ee4b52"
    color: AppTheme.contentSecondaryBackground
    function t(c,e){return zh?c:e}
    function human(n){return n===undefined||n<0 ? "—":monitor.sizeText(n)}
    function pct(n){return n===undefined||n<0?"—":Number(n).toFixed(2)+"%"}
    function rate(n){return n===undefined||n<0?"—":human(n)+"/s"}
    function count(n){return n===undefined||n<0 ? "—":Number(n).toLocaleString(Qt.locale("en_US"),"f",0)}
    function perSecond(n){return n===undefined||n<0 ? "—":Number(n).toLocaleString(Qt.locale("en_US"),"f",1)}
    readonly property var first: memory ?
        [[t("物理内存","Physical Memory"),human(s.physical)],
         [t("已使用内存","Memory Used"),human(s.used)],
         [t("缓存的文件","Cached Files"),human(s.cached)],
         [t("已用交换空间","Swap Used"),human(s.swap)]] : traffic ?
        [[disk?t("读取次数","Reads"):t("接收包数","Packets in"),count(s.rx)],
         [disk?t("每秒读取次数","Reads/sec"):t("每秒接收包数","Packets in/sec"),perSecond(s.eventsIn)],
         [disk?t("读取数据","Data read"):t("接收数据","Data received"),human(s.in)],
         [disk?t("读取速率","Read rate"):t("接收速率","Receive rate"),rate(s.inRate),blue]] :
        [[t("系统","System"),pct(s.system),red],[t("用户","User"),pct(s.user),blue],[t("空闲","Idle"),pct(s.idle)]]
    readonly property var last: memory ?
        [[t("匿名内存","Anonymous"),human(s.anonymous)],[t("内核 Slab","Kernel Slab"),human(s.slab)],
         [t("共享内存","Shared"),human(s.shmem)]] : traffic ?
        [[disk?t("写入次数","Writes"):t("发送包数","Packets out"),count(s.tx)],
         [disk?t("每秒写入次数","Writes/sec"):t("每秒发送包数","Packets out/sec"),perSecond(s.eventsOut)],
         [disk?t("写入数据","Data written"):t("发送数据","Data sent"),human(s.out)],
         [disk?t("写入速率","Write rate"):t("发送速率","Send rate"),rate(s.outRate),red]] :
        page===2 ? [[s.package ?? t("封装功率","Package power"),s.watts>=0?Number(s.watts).toFixed(2)+" W":"—"],
                     [t("线程","Threads"),s.threads??"—"],[t("进程","Processes"),s.count??"—"]] :
        [[t("线程","Threads"),s.threads??"—"],[t("进程","Processes"),s.count??"—"]]
    Rectangle { width: parent.width; height: 1; color: footer.separator }
    component Figures : Column {
        id: panel
        required property var entries
        anchors.verticalCenter: parent.verticalCenter
        Repeater {
            model: panel.entries.length
            Item {
                required property int index
                readonly property var modelData: panel.entries[index] ?? []
                width: parent.width; height: footer.tall?20:24
                Rectangle { width: parent.width-22; x: 11; height: 1; visible: parent.index>0; color: footer.separator }
                Text {
                    anchors.left: parent.left; anchors.leftMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    text: parent.modelData[0] ?? ""; font.pixelSize: 12; color: AppTheme.text
                }
                Rectangle {
                    anchors.right: value.left; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8; radius: 2; color: parent.modelData[2] || "transparent"
                }
                Text {
                    id: value
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    text: parent.modelData[1] ?? ""; color: AppTheme.text; font.pixelSize: 12; font.weight: Font.Medium
                }
            }
        }
    }
    Rectangle {
        id: box
        width: Math.min(parent.width-66, footer.memory?702:footer.traffic?754:654)
        height: footer.tall?91:84
        anchors.centerIn: parent; radius: 6
        border.width: 1; border.color: footer.separator
        color: AppTheme.contentBackground
        readonly property int unit: Math.floor(width/3)
        Rectangle { x: box.unit; height: parent.height; width: 1; color: footer.separator }
        Rectangle { x: box.unit*2; height: parent.height; width: 1; color: footer.separator }
        Figures { x: footer.memory?box.unit:0; width: box.unit; entries: footer.first }
        Figures { x: box.unit*2; width: box.unit; entries: footer.last }
        Item {
            x: footer.memory?0:box.unit
            width: box.unit; height: parent.height
            Text {
                id: heading
                anchors.horizontalCenter: parent.horizontalCenter; y: 6
                textFormat: footer.traffic?Text.PlainText:Text.AutoText
                width: footer.traffic?Math.min(implicitWidth,parent.width-40):implicitWidth
                elide: footer.traffic?Text.ElideRight:Text.ElideNone
                color: AppTheme.mutedText; font.pixelSize: 10; font.weight: Font.Bold
                text: footer.memory ? footer.t("内存压力","MEMORY PRESSURE")+" · PSI "+footer.pct(footer.s.pressure)
                    : footer.traffic ? (footer.disk?footer.t("整盘 I/O","DISK I/O"):footer.t("网络流量","NETWORK"))+" · "+footer.label
                    : footer.page===2 ? footer.t("CPU 负载 · 进程能耗不可用","CPU LOAD · PER-PROCESS ENERGY N/A")
                    : footer.t("CPU 负载","CPU LOAD")
            }
            VectorIcon {
                visible: footer.canSelect; size: 10; name: "chevron_down"
                color: AppTheme.mutedText
                anchors.left: heading.right; anchors.leftMargin: 4
                anchors.verticalCenter: heading.verticalCenter
            }
            AbstractButton {
                id: sourceButton
                objectName: "trafficSource";width: parent.width; height: 25
                visible: footer.traffic; enabled: footer.canSelect
                Accessible.name: footer.t("切换统计设备","Change source")+" · "+footer.label
                background: Rectangle {color: sourceButton.hovered ? AppTheme.withAlpha(AppTheme.text,0.045):"transparent";radius: 5}
                onClicked: sourceMenu.openAtAnchor()
                LiquidPopover {
                    id: sourceMenu
                    objectName: "deviceMenu"
                    anchorItem: sourceButton; sourceItem: footer.parent
                    width: 206
                    Repeater {
                        model: monitor.sources
                        LiquidPopoverItem {
                            required property int index
                            required property string modelData
                            objectName: "sourceOption"+index
                            iconName: modelData===footer.label ? "check":""
                            text: modelData
                            onTriggered: monitor.chooseSource(index)
                        }
                    }
                }
            }
            Rectangle { x: 13; width: parent.width-26; y: 24; height: 1; color: footer.separator }
            History {
                anchors.fill: parent; anchors.margins: 4; anchors.topMargin: 28
                page: footer.page; samples: monitor.history; blue: footer.blue; red: footer.red
            }
        }
    }
}
