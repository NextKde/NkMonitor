import QtQuick
import QtQuick.Controls
import Kos.Ui
import "ProcessAppearance.js" as ProcessAppearance

FocusScope {
    id: table
    signal inspect()
    readonly property bool zh: monitor.chinese
    readonly property int page: monitor.page
    readonly property color separator: AppTheme.withAlpha(AppTheme.text, AppTheme.dark ? .17:.13)
    readonly property color stripe: AppTheme.dark ? "#272729" : "#f3f3f5"
    readonly property var headings: (zh ? [
        ["进程名称","% CPU","CPU 时间","线程","内存","Nice","状态","PID","用户"],
        ["进程名称","内存","共享内存","虚拟内存","线程","PID","用户"],
        ["进程名称","能耗","% CPU","CPU 时间","线程","PID","用户"],
        ["进程名称","写入字节","读取字节","写入速率","读取速率","PID","用户"],
        ["网络接口","接收速率","发送速率","接收字节","发送字节","接收包数","发送包数"]
    ] : [
        ["Process Name","% CPU","CPU Time","Threads","Memory","Nice","State","PID","User"],
        ["Process Name","Memory","Shared","Virtual Size","Threads","PID","User"],
        ["Process Name","Energy","% CPU","CPU Time","Threads","PID","User"],
        ["Process Name","Written","Read","Write Rate","Read Rate","PID","User"],
        ["Interface","Receive Rate","Send Rate","Received","Sent","Packets In","Packets Out"]
    ])[page]
    readonly property var proportions: [[.245,.092,.108,.079,.116,.068,.101,.073,.118],
        [.346,.13,.129,.123,.082,.076,.114],[.35,.116,.10,.122,.091,.083,.138],
        [.249,.135,.135,.147,.147,.077,.11],[.196,.141,.141,.14,.14,.121,.121]][page]
    readonly property var geometry: {
        const end = [0]
        let sum=0
        for(const f of proportions){ sum+=f;end.push(Math.round(sum*(width-12))) }
        return end
    }
    readonly property int lineHeight: 25
    function leftAlign(i){return i===0 || (i===headings.length-1 && page!==4)}
    function move(d) {
        const i=monitor.step(d)
        if(i>=0)list.positionViewAtIndex(i,ListView.Contain)
    }
    Keys.onDownPressed: move(1)
    Keys.onUpPressed: move(-1)
    Keys.onReturnPressed: inspect()
    Keys.onEnterPressed: inspect()
    Keys.onEscapePressed: monitor.select("")
    onPageChanged: list.positionViewAtBeginning()
    Item {
        id: head
        x: 6; height: 28; width: parent.width-12
        Repeater {
            model: table.headings
            delegate: AbstractButton {
                id: hdr
                required property int index
                required property string modelData
                objectName: "sort"+index
                readonly property bool sorted: monitor.sortColumn===index
                x: table.geometry[index] ?? 0; width: (table.geometry[index+1] ?? x)-x
                height: parent.height; hoverEnabled: true
                enabled: !(table.page===2 && index===1)
                Accessible.name: modelData
                onClicked: { monitor.sortBy(index); list.positionViewAtBeginning() }
                background: Rectangle {
                    radius: 4; color: hdr.hovered?table.stripe:"transparent"
                    Rectangle { width: 1; height: 16; anchors.verticalCenter: parent.verticalCenter; visible: hdr.index>0; color: table.separator }
                }
                contentItem: Item {
                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: hdr.index===0 ? 16 : 7
                        anchors.rightMargin: hdr.sorted ? 23 : 11
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: table.leftAlign(hdr.index)?Text.AlignLeft:Text.AlignRight
                        text: hdr.modelData; font.pixelSize: 11
                        font.weight: hdr.sorted ? Font.Bold:Font.Medium
                        elide: Text.ElideRight
                        color: hdr.sorted ? AppTheme.text:AppTheme.withAlpha(AppTheme.text,.8)
                    }
                    VectorIcon {
                        visible: hdr.sorted; name: monitor.descending?"chevron_down":"chevron_up"
                        size: 10; color: AppTheme.mutedText
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right; anchors.rightMargin: 7
                    }
                }
            }
        }
    }
    Rectangle { y: head.height-1; width: parent.width; height: 1; color: table.separator }
    Item {
        // Continue the table background through empty interface rows.
        x: list.x; y: list.y; width: list.width; height: list.height; clip: true
        visible: table.page===4 && list.count>0
        Repeater {
            model: parent.visible ? Math.max(0,Math.ceil(parent.height/(2*table.lineHeight))-Math.floor(list.count/2)) : 0
            Rectangle {
                required property int index
                y: (Math.floor(list.count/2)*2 + 1 + 2*index)*table.lineHeight
                width: parent.width; height: table.lineHeight; color: table.stripe; radius: 5
            }
        }
    }
    ListView {
        id: list
        objectName: "processList"
        anchors.top: head.bottom; anchors.bottom: parent.bottom
        x: 6; width: parent.width-12; clip: true; reuseItems: true; cacheBuffer: 75
        boundsBehavior: Flickable.StopAtBounds
        model: monitor.ranks; currentIndex: -1
        ScrollBar.vertical: ScrollBar { width: 7; policy: ScrollBar.AsNeeded }
        delegate: Rectangle {
            id: row
            required property int index
            required property string rowKey
            required property var cells
            required property string glyph
            readonly property bool chosen: monitor.selected===rowKey
            objectName: "entry"+index
            width: list.width; height: table.lineHeight; radius: 5
            color: chosen ? AppTheme.accent : (index%2 ? table.stripe:"transparent")
            Accessible.role: Accessible.ListItem
            Accessible.name: cells.join(", ")
            Accessible.selected: chosen
            Rectangle {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 16; height: 16; radius: 4
                visible: row.glyph!==""
                color: ProcessAppearance.colorFor(row.glyph)
                VectorIcon {
                    anchors.centerIn: parent; size: 12; color: row.glyph==="waveform"?"#58eeee":"white"
                    name: row.glyph || "gear"
                }
            }
            Repeater {
                model: table.headings.length
                Text {
                    required property int index
                    x: (table.geometry[index] ?? 0)+(index===0?42:7)
                    width: Math.max(0,(table.geometry[index+1] ?? x)-x-11)
                    height: row.height
                    text: row.cells[index] || ""
                    textFormat: Text.PlainText
                    color: row.chosen?"white":AppTheme.text
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: table.leftAlign(index)?Text.AlignLeft:Text.AlignRight
                }
            }
            MouseArea {
                anchors.fill: parent
                onClicked: { table.forceActiveFocus(); monitor.select(row.rowKey) }
                onDoubleClicked: { monitor.select(row.rowKey); table.inspect() }
            }
        }
    }
    Label {
        anchors.centerIn: list; color: AppTheme.mutedText
        visible: monitor.count===0
        text: monitor.failed && monitor.hostReader ? (table.zh?"只读助手未连接":"Host reader disconnected") : monitor.failed ? (table.zh?"无法读取系统数据":"System data unavailable")
            : (table.zh?"没有匹配的项目":"No matching items")
    }
}
