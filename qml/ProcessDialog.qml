import QtQuick
import QtQuick.Controls
import Kos.Ui
import "ProcessAppearance.js" as ProcessAppearance

LiquidDialog {
    id: sheet
    objectName: "inspector"
    readonly property var v: processInspector.values
    readonly property string mode: processInspector.mode
    readonly property bool details: mode==="details"
    readonly property bool force: mode==="force"
    readonly property bool hasOutcome: mode==="result"
    readonly property bool confirming: mode==="quit" || force
    readonly property bool zh: monitor.chinese
    readonly property string why: processInspector.reason
    readonly property bool allowed: processInspector.permitted
    readonly property bool sending: processInspector.sending
    readonly property color line: AppTheme.withAlpha(AppTheme.text,AppTheme.dark?.2:.14)
    readonly property string unavailable: {
        switch(why) {
        case "readOnly":return t("当前数据源为只读。要退出进程，请使用原生版本。","Read-only source. Process actions require the native application.")
        case "protected": return t("为保护当前会话，不能退出这个进程。","This process is protected.")
        case "denied": return t("权限不足，无法退出此进程。","You don’t have permission to quit this process.")
        case "unsupported": return t("系统无法安全定位此进程，已禁用退出。","Safe process targeting is unavailable. Quit is disabled.")
        case "gone": return t("进程已结束或身份已变化，操作已取消。","The process exited or its identity changed. Action cancelled.")
        case "loading": return t("正在核对进程身份…","Checking process identity…")
        case "sent": return t("已发送退出请求。进程可能需要一些时间才能关闭。","Quit requested. The process may take a moment to close.")
        case "forced": return t("已发送强制退出信号。","Force quit signal sent.")
        case "demoQuit": case "demoForce": return t("已从演示列表移除该条目，未操作系统进程。","Removed from the demo list. No system process was affected.")
        default:return ""
        }
    }
    function t(c,e){return zh?c:e}
    function inspect(quit) {
        if(!visible && processInspector.open(quit))open()
    }
    width: Math.min(details?462:430,parent ? parent.width-32:462)
    height: Math.min(parent?parent.height-28:480,header.implicitHeight+body.implicitHeight+footer.implicitHeight)
    topPadding: 0; bottomPadding: 0
    standardButtons: Dialog.NoButton
    closePolicy: sending?Popup.NoAutoClose:Popup.CloseOnEscape
    onClosed: processInspector.dismiss()
    onOpened: cancel.forceActiveFocus()
    onModeChanged: if(visible) { view.contentY=0; cancel.forceActiveFocus() }
    header: Item {
        implicitHeight: 82
        Rectangle {
            id: badge
            x: 24; y: 21; width: 42; height: 42; radius: 11
            color: sheet.force?AppTheme.withAlpha(AppTheme.destructive,.13):ProcessAppearance.colorFor(sheet.v.icon??"")
            VectorIcon {
                anchors.centerIn: parent
                name: sheet.force?"exclamationmark_triangle":sheet.v.icon||"gear"
                size: 27; color: sheet.force?AppTheme.destructive:"white"
            }
        }
        Column {
            x: 80; width: parent.width-x-22; spacing: 2
            anchors.verticalCenter: badge.verticalCenter
            Text {
                width: parent.width; elide: Text.ElideMiddle; textFormat: Text.PlainText
                text: sheet.v.name??"—"; font.pixelSize: 19; font.weight: Font.DemiBold; color: AppTheme.text
            }
            Text {
                width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText
                color: AppTheme.mutedText; font.pixelSize: 12
                text: "PID "+(sheet.v.pid??"—")+"   ·   "+(sheet.v.user??"—")+(monitor.demo?sheet.t("   ·   演示","   ·   Demo"):"")
            }
        }
    }
    contentItem: Flickable {
        id: view
        clip: true; contentHeight: body.implicitHeight; contentWidth: width
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight>height
        ScrollBar.vertical: ScrollBar { policy: view.interactive?ScrollBar.AsNeeded:ScrollBar.AlwaysOff }
        Column {
            id: body
            width: view.width
            Rectangle { width: parent.width; height: 1; color: sheet.line }
            Item {
                width: parent.width; height: 70; visible: sheet.details
                Repeater {
                    model: 3
                    Item {
                        required property int index
                        width: parent.width/3; height: parent.height; x: index*width
                        Rectangle { visible: parent.index>0; width: 1; height: 34; y: 18; color: sheet.line }
                        Column {
                            anchors.centerIn: parent; spacing: 4
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                font.pixelSize: 11; color: AppTheme.mutedText
                                text: ["CPU",sheet.t("内存","Memory"),sheet.t("线程","Threads")][parent.parent.index]
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                font.pixelSize: 17; font.weight: Font.DemiBold; color: AppTheme.text
                                text: [sheet.v.cpu,sheet.v.rss,sheet.v.threads][parent.parent.index]??"—"
                            }
                        }
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: sheet.line; visible: sheet.details }
            Item { width: parent.width; height: 9; visible: sheet.details }
            Repeater {
                model: sheet.details?6:0
                Item {
                    required property int index
                    width: parent.width; height: 27
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        font.pixelSize: 12; color: AppTheme.mutedText
                        text: (sheet.zh?["状态","启动时间","CPU 时间","已读取","已写入","可执行文件"]:
                            ["State","Started","CPU time","Bytes read","Bytes written","Executable"])[parent.index]
                    }
                    Text {
                        x: 96; width: parent.width-96; anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText
                        font.pixelSize: 12; font.weight: Font.Medium; color: AppTheme.text; elide: Text.ElideMiddle
                        text: sheet.v[["state","started","time","read","written","path"][parent.index]]??"—"
                        HoverHandler {id: hover}
                        ToolTip.visible: truncated && hover.hovered
                        ToolTip.text: text.replace(/&/g,"&amp;").replace(/</g,"&lt;")
                    }
                }
            }
            Item { width: parent.width; height: 16; visible: !sheet.details }
            Text {
                width: parent.width; visible: !sheet.details
                font.pixelSize: 16; font.weight: Font.DemiBold; color: AppTheme.text
                text: sheet.hasOutcome ? sheet.t("操作结果","Action result") :
                      !sheet.allowed ? sheet.t("退出进程","Quit process") :
                      sheet.force?sheet.t("要强制退出此进程吗？","Force quit this process?"):
                                  sheet.t("要退出此进程吗？","Quit this process?")
            }
            Text {
                visible: !sheet.details || sheet.unavailable!==""
                topPadding: 8; bottomPadding: 3
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.25
                textFormat: Text.PlainText; font.pixelSize: 13; color: AppTheme.text
                text: sheet.sending?sheet.t("正在发送…","Sending…"):
                      sheet.unavailable || (sheet.force?
                      sheet.t("进程将被立即终止，未保存的更改可能丢失。","The process will stop immediately. Unsaved changes may be lost."):
                      sheet.t("将请求进程自行关闭。如果没有响应，可选择强制退出。","Quit asks the process to close. If it doesn’t respond, you can try Force Quit."))
            }
            Text {
                topPadding: 8; width: parent.width; wrapMode: Text.Wrap
                visible: monitor.demo && sheet.confirming && sheet.allowed
                text: sheet.t("演示模式只会移除示例条目。","Demo mode only removes the sample entry.")
                font.pixelSize: 12; color: AppTheme.mutedText
            }
        }
    }
    footer: Item {
        implicitHeight: 71
        LiquidDialogButton {
            id: request
            objectName: "requestQuit";visible: sheet.details
            x: 24; y: 17; height: 30
            text: sheet.t("退出进程…","Quit Process…")
            enabled: sheet.allowed
            onClicked: processInspector.ask(false)
        }
        LiquidDialogButton {
            objectName: "requestForce"
            visible: sheet.mode==="quit" && sheet.allowed
            x: 24; y: 17; height: 30; destructive: true
            text: sheet.t("强制退出…","Force Quit…")
            onClicked: processInspector.ask(true)
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 24; y: 17; spacing: 9
            LiquidDialogButton {
                id: cancel; objectName: "cancelInspector"
                height: 30; width: Math.max(76,implicitWidth)
                enabled: !sheet.sending
                primaryAction: true
                text: sheet.confirming&&sheet.allowed?sheet.t("取消","Cancel"):sheet.t("完成","Done")
                onClicked: sheet.close()
            }
            LiquidDialogButton {
                objectName: "confirmQuit"
                visible: sheet.confirming && (sheet.allowed || sheet.sending)
                enabled: sheet.allowed && !sheet.sending
                height: 30; width: Math.max(76,implicitWidth)
                destructive: true
                text: sheet.force?sheet.t("强制退出","Force Quit"):sheet.t("退出","Quit")
                onClicked: processInspector.confirm()
            }
        }
    }
}
