package dev.micula.demo

import android.app.Activity
import android.app.Instrumentation
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.Bundle
import android.os.SystemClock
import android.view.MotionEvent
import android.view.InputDevice
import android.view.View
import android.widget.EditText
import dev.micula.*

/** Platform-only integration checks: real input across Kotlin/JNI/C++/Canvas. */
class SmokeInstrumentation : Instrumentation() {
    override fun onCreate(arguments: Bundle?) { super.onCreate(arguments); start() }
    override fun onStart() {
        val result=Bundle()
        var activity: Activity?=null
        var view: MiculaView?=null
        try {
            activity=startActivitySync(Intent(targetContext,MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            dev.micula.CanvasBackendChecks.run(java.io.File(targetContext.filesDir,"SegoeFluentIcons.ttf"))
            lateinit var toggle: MiculaToggle
            lateinit var slider: MiculaValue
            lateinit var field: EditText
            var typed=""
            var changes=0;var commits=0
            runOnMainSync {
                view=MiculaView(activity)
                activity.setContentView(view)
                view!!.setContent {
                    label("中文 · Android · 😀")
                    toggle=toggle("Integration toggle") { changes++ }
                    slider=slider(.2f,onCommit={commits++}) {}
                    field=textField(hint="Native input") {typed=it}
                }
            }
            waitForIdleSync();SystemClock.sleep(100)
            var x=0f;var y=0f
            fun position(node: MiculaNode,fraction: Float=.5f) {
                runOnMainSync {val b=node.bounds;check(b.width()>0&&b.height()>0);x=b.left+b.width()*fraction;y=b.centerY()}
                val origin=IntArray(2);runOnMainSync {view!!.getLocationOnScreen(origin)};x+=origin[0];y+=origin[1]
            }
            fun event(action: Int,down: Long,precise: Boolean=false) {
                val ev=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,x,y,0)
                if(precise)runOnMainSync {
                    val origin=IntArray(2);view!!.getLocationOnScreen(origin)
                    ev.offsetLocation(-origin[0].toFloat(),-origin[1].toFloat())
                    view!!.dispatchTouchEvent(ev)
                }else sendPointerSync(ev)
                ev.recycle()
            }
            position(toggle);var down=SystemClock.uptimeMillis();event(MotionEvent.ACTION_DOWN,down);event(MotionEvent.ACTION_UP,down)
            waitForIdleSync();runOnMainSync {check(toggle.checked&&changes==1)}
            // A touch tap generally includes MOVE packets, even without deliberate
            // dragging. Exercise the knob, rather than the label/empty track.
            // Deliver exact threshold coordinates at the View boundary: API 36's
            // input resampling can extrapolate an injected 3px MOVE beyond 4px.
            for(initial in listOf(false,true)) for(travel in listOf(0f,.5f,3f,6f,16f)) {
                runOnMainSync {toggle.checked=initial}
                waitForIdleSync();SystemClock.sleep(350)
                var before=0
                val d=targetContext.resources.displayMetrics.density
                runOnMainSync {
                    before=changes
                    val b=toggle.bounds;val origin=IntArray(2);view!!.getLocationOnScreen(origin)
                    x=origin[0]+b.right-(if(initial)10f else 30f)*d;y=origin[1]+b.centerY()
                }
                down=SystemClock.uptimeMillis();event(MotionEvent.ACTION_DOWN,down,true)
                x+=(if(initial)-travel else travel)*d
                event(MotionEvent.ACTION_MOVE,down,true);event(MotionEvent.ACTION_UP,down,true)
                waitForIdleSync()
                runOnMainSync {
                    val flips=travel<=4f || travel>=12f
                    check(toggle.checked==(if(flips)!initial else initial) && changes==before+(if(flips)1 else 0)) {
                        "Knob tap/drag failed: initial=$initial travel=$travel changes=${changes-before}"
                    }
                }
            }
            var beforeDisabled=0
            runOnMainSync {beforeDisabled=changes;toggle.enabled=false}
            down=SystemClock.uptimeMillis();event(MotionEvent.ACTION_DOWN,down);event(MotionEvent.ACTION_UP,down)
            waitForIdleSync();runOnMainSync {check(changes==beforeDisabled)}
            position(slider,.2f);down=SystemClock.uptimeMillis();event(MotionEvent.ACTION_DOWN,down)
            position(slider,.8f);event(MotionEvent.ACTION_MOVE,down);event(MotionEvent.ACTION_UP,down)
            waitForIdleSync();runOnMainSync {check(slider.value>.65f&&commits==1)}
            runOnMainSync {
                val origin=IntArray(2);field.getLocationOnScreen(origin)
                x=origin[0]+field.width/2f;y=origin[1]+field.height/2f
            }
            down=SystemClock.uptimeMillis();event(MotionEvent.ACTION_DOWN,down);event(MotionEvent.ACTION_UP,down)
            waitForIdleSync();sendStringSync("MiculaTablet");waitForIdleSync()
            runOnMainSync {
                check(field.hasFocus() && typed=="MiculaTablet") {"Native text entry did not reach Kotlin: $typed"}
                field.setText("中文 😀");check(typed=="中文 😀")
                view!!.dismissKeyboard();check(!field.hasFocus())
            }
            lateinit var navigation: MiculaNavigation
            lateinit var retainedField: EditText
            var navigations=0
            runOnMainSync {
                view!!.setContent {
                    navigation=navigationView(paneOpen=false,onSelect={navigations++}) {
                        page("First",NavigationIcon.Settings) {card {retainedField=textField("Retained")}}
                        page("Second",NavigationIcon.Calendar) {card {label("Second page")}}
                        page("About",NavigationIcon.Info,footer=true) {label("Footer")}
                    }
                }
            }
            waitForIdleSync();SystemClock.sleep(100)
            runOnMainSync {
                val b=navigation.bounds
                check(b.width()>0 && b.height()>0)
                check(retainedField.visibility==View.VISIBLE)
                retainedField.requestFocus();navigation.selected=1
            }
            waitForIdleSync();SystemClock.sleep(100)
            runOnMainSync {
                check(retainedField.visibility==View.INVISIBLE && !retainedField.hasFocus())
                navigation.selected=2;check(navigation.selected==2)
                navigation.selected=0;navigation.paneOpen=true
            }
            waitForIdleSync();SystemClock.sleep(100)
            runOnMainSync {
                check(retainedField.visibility==View.VISIBLE && retainedField.text.toString()=="Retained")
                check(navigation.paneOpen && navigations==0) {"Property updates echoed callbacks"}
            }
            lateinit var wheelAnchor: MiculaText
            lateinit var wheelChoice: MiculaNode
            var wheelSelections=0
            runOnMainSync {
                view!!.setContent {
                    wheelAnchor=label("Wheel anchor")
                    wheelChoice=dropDown((1..80).map {"Option $it"}) {wheelSelections++}
                    repeat(60) {card("Scrollable row $it")}
                }
            }
            waitForIdleSync();SystemClock.sleep(350)
            fun wheelAt(wx: Float,wy: Float,notches: Float,shift: Boolean=false) {
                val properties=MotionEvent.PointerProperties().apply {id=0;toolType=MotionEvent.TOOL_TYPE_MOUSE}
                val coordinates=MotionEvent.PointerCoords().apply {this.x=wx;this.y=wy;setAxisValue(MotionEvent.AXIS_VSCROLL,notches)}
                val now=SystemClock.uptimeMillis()
                val motion=MotionEvent.obtain(now,now,MotionEvent.ACTION_SCROLL,1,arrayOf(properties),arrayOf(coordinates),
                    if(shift)android.view.KeyEvent.META_SHIFT_ON else 0,0,1f,1f,0,0,InputDevice.SOURCE_MOUSE,0)
                runOnMainSync {check(view!!.dispatchGenericMotionEvent(motion))};motion.recycle()
                waitForIdleSync();SystemClock.sleep(350)
            }
            var wheelX=0f;var wheelY=0f;var anchorTop=0f
            runOnMainSync {
                anchorTop=wheelAnchor.bounds.top
                wheelX=wheelAnchor.bounds.centerX();wheelY=wheelAnchor.bounds.centerY()
            }
            wheelAt(wheelX,wheelY,-1f)
            runOnMainSync {check(wheelAnchor.bounds.top<anchorTop) {"Page wheel did not scroll"}}
            wheelAt(wheelX,wheelY,100f)
            runOnMainSync {
                check(kotlin.math.abs(wheelAnchor.bounds.top-anchorTop)<1f)
                val b=wheelChoice.bounds;wheelX=b.centerX();wheelY=b.centerY()
                val now=SystemClock.uptimeMillis()
                for(action in listOf(MotionEvent.ACTION_DOWN,MotionEvent.ACTION_UP)) {
                    val motion=MotionEvent.obtain(now,now,action,wheelX,wheelY,0)
                    view!!.dispatchTouchEvent(motion);motion.recycle()
                }
            }
            waitForIdleSync();SystemClock.sleep(350)
            // The first selected popup row is aligned to the closed control.
            // Sample its empty right side, away from the text and scrollbar.
            var popupInkX=0f
            runOnMainSync {popupInkX=wheelChoice.bounds.right-20*targetContext.resources.displayMetrics.density}
            fun popupInk(): Int {
                var color=0
                runOnMainSync {
                    val bitmap=Bitmap.createBitmap(view!!.width,view!!.height,Bitmap.Config.ARGB_8888)
                    view!!.draw(Canvas(bitmap));color=bitmap.getPixel(popupInkX.toInt(),wheelY.toInt());bitmap.recycle()
                }
                return color
            }
            val popupIdle=popupInk()
            runOnMainSync {
                val now=SystemClock.uptimeMillis()
                val motion=MotionEvent.obtain(now,now,MotionEvent.ACTION_DOWN,wheelX,wheelY,0)
                view!!.dispatchTouchEvent(motion);motion.recycle()
            }
            waitForIdleSync()
            check(popupInk()!=popupIdle && wheelSelections==0) {"Held popup row had no feedback before selection"}
            runOnMainSync {
                val now=SystemClock.uptimeMillis()
                val motion=MotionEvent.obtain(now,now,MotionEvent.ACTION_CANCEL,wheelX,wheelY,0)
                view!!.dispatchTouchEvent(motion);motion.recycle()
            }
            waitForIdleSync()
            check(popupInk()==popupIdle && wheelSelections==0) {"Cancelled popup press remained highlighted or selected"}
            wheelAt(wheelX,wheelY,-1f)
            runOnMainSync {
                check(wheelSelections==1) {"Popup wheel did not step the selection exactly once: callbacks=$wheelSelections, point=($wheelX,$wheelY), bounds=${wheelChoice.bounds}"}
                check(kotlin.math.abs(wheelAnchor.bounds.top-anchorTop)<1f) {"Popup wheel leaked to the page"}
            }
            wheelAt(wheelX,wheelY,-1f,shift=true)
            runOnMainSync {check(wheelSelections==1) {"Shift + wheel changed the selection"}}
            wheelAt(wheelX,wheelY,1f)
            runOnMainSync {check(wheelSelections==2) {"Shift remained latched after the wheel event"}}
            for(tool in listOf(MotionEvent.TOOL_TYPE_STYLUS,MotionEvent.TOOL_TYPE_MOUSE)) {
                lateinit var hoverButton: MiculaNode
                var hoverClicks=0
                runOnMainSync {
                    view!!.setDarkTheme(false)
                    view!!.setContent {hoverButton=button("Hover",ButtonStyle.Subtle) {hoverClicks++}}
                }
                waitForIdleSync();SystemClock.sleep(200)
                var hx=0f;var hy=0f
                runOnMainSync {val b=hoverButton.bounds;hx=b.left+5;hy=b.centerY()}
                fun sample(): Int {
                    var color=0
                    runOnMainSync {
                        val bitmap=Bitmap.createBitmap(view!!.width,view!!.height,Bitmap.Config.ARGB_8888)
                        view!!.draw(Canvas(bitmap));color=bitmap.getPixel(hx.toInt(),hy.toInt());bitmap.recycle()
                    }
                    return color
                }
                fun hoverEvent(action: Int) {
                    val properties=MotionEvent.PointerProperties().apply {id=0;toolType=tool}
                    val coordinates=MotionEvent.PointerCoords().apply {this.x=hx;this.y=hy}
                    val now=SystemClock.uptimeMillis()
                    val motion=MotionEvent.obtain(now,now,action,1,arrayOf(properties),arrayOf(coordinates),
                        0,0,1f,1f,0,0,if(tool==MotionEvent.TOOL_TYPE_STYLUS)InputDevice.SOURCE_STYLUS else InputDevice.SOURCE_MOUSE,0)
                    runOnMainSync {check(view!!.dispatchGenericMotionEvent(motion))};motion.recycle()
                    waitForIdleSync();SystemClock.sleep(200)
                }
                val idle=sample()
                hoverEvent(MotionEvent.ACTION_HOVER_ENTER);hoverEvent(MotionEvent.ACTION_HOVER_MOVE)
                val hovering=sample()
                check(hovering!=idle && hoverClicks==0) {"Pen/mouse hover did not render independently of selection"}
                runOnMainSync {
                    val now=SystemClock.uptimeMillis()
                    val motion=MotionEvent.obtain(now,now,MotionEvent.ACTION_DOWN,hx,hy,0)
                    view!!.dispatchTouchEvent(motion);motion.recycle()
                }
                waitForIdleSync();SystemClock.sleep(200)
                check(sample()!=hovering && hoverClicks==0) {"Press had no distinct feedback"}
                runOnMainSync {
                    val now=SystemClock.uptimeMillis()
                    val motion=MotionEvent.obtain(now,now,MotionEvent.ACTION_UP,hx,hy,0)
                    view!!.dispatchTouchEvent(motion);motion.recycle();check(hoverClicks==1)
                }
                hoverEvent(MotionEvent.ACTION_HOVER_EXIT)
                check(sample()==idle) {"Hover/press highlight remained after exit"}
            }
            runOnMainSync {
                view!!.setContent {label("Replacement tree")}
                var rejected=false
                try {toggle.checked=false} catch(ex: IllegalStateException) {rejected=true}
                check(rejected) {"A stale node was accepted"}
                rejected=false
                try {navigation.selected=1} catch(ex: IllegalStateException) {rejected=true}
                check(rejected) {"A stale NavigationView was accepted"}
                view!!.close();view!!.close()
                rejected=false
                try {view!!.setContent {label("Closed")}} catch(ex: IllegalStateException) {rejected=true}
                check(rejected)
            }
            result.putString("result","PASS: icon alignment, pen/mouse hover/press/exit, toggle knob tap/jitter/drag/callback, disabled input, slider commit, native text input, focus dismissal, retained navigation/footer, stale handles, close lifecycle")
            finish(Activity.RESULT_OK,result)
        } catch(ex: Throwable) {
            result.putString("error",ex.stackTraceToString());finish(Activity.RESULT_CANCELED,result)
        } finally {
            runOnMainSync {view?.close();activity?.finish()}
        }
    }
}
