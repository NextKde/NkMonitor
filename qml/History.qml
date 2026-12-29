import QtQuick
import Kos.Ui

Canvas {
    id: graph
    objectName: "sampleGraph"
    signal drew()
    readonly property bool canDraw: visible && Window.window && Window.window.visible
        && Window.window.visibility !== Window.Minimized
    required property int page
    required property var samples
    required property color blue
    required property color red
    property bool dark: AppTheme.dark
    readonly property bool pressure: page===1
    onSamplesChanged: if(canDraw)requestPaint()
    onCanDrawChanged: if(canDraw)requestPaint()
    onDarkChanged: if(canDraw)requestPaint()
    onPaint: {
        if(!canDraw)return
        drew()
        const ctx=getContext("2d")
        ctx.clearRect(0,0,width,height)
        const n=samples.length
        if(!n)return
        const traffic=page>=3
        let ceiling=pressure ? 2.5 : traffic ? 1 : 100
        if(pressure || traffic)for(const v of samples)ceiling=Math.max(ceiling,v[0]*1.2,v[1]*1.2)
        const pointX=i => (i+120-n)*(width-1)/119
        const base=height-1
        const paint=(second,color) => {
            let open=false,start=0,last=0
            for(let i=0;i<=n;++i){
                const v=i<n?samples[i]:[-1,-1]
                let value=v[second?1:0]
                if(second && !traffic && value>=0)value+=Math.max(0,v[0])
                if(value<0){
                    if(open){
                        ctx.lineWidth=1;ctx.strokeStyle=color;ctx.stroke()
                        ctx.lineTo(last,base);ctx.lineTo(start,base);ctx.closePath()
                        ctx.fillStyle=Qt.alpha(color,dark?.48:.33);ctx.fill()
                        open=false
                    }
                    continue
                }
                const x=pointX(i),y=base-(base-1)*Math.min(1,value/ceiling)
                if(!open){ctx.beginPath();ctx.moveTo(x,y);start=x;open=true}
                else ctx.lineTo(x,y)
                last=x
            }
        }
        if(!pressure)paint(true,red)
        const psi=samples[n-1][0]
        paint(false,pressure?(psi>=20?"#ea554c":psi>=5?"#de9f24":"#52b94a"):blue)
    }
}
