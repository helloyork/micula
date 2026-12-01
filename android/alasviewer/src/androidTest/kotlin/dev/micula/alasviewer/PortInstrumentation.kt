package dev.micula.alasviewer

import android.app.Activity
import android.app.Instrumentation
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.os.SystemClock
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.view.MotionEvent
import android.view.InputDevice
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import dev.micula.CppProbe
import dev.micula.MiculaView
import java.io.File

/** Build with -Pmicula.applicationDir=<AlasViewer>/android/test. */
class PortInstrumentation:Instrumentation(){
    override fun onCreate(args:Bundle?){super.onCreate(args);start()}
    override fun onStart(){
        val result=Bundle();var activity:Activity?=null;var ui:MiculaView?=null
        val settings=File(targetContext.filesDir,"alasviewer.toml")
        val original=if(settings.exists())settings.readBytes() else null
        fun settle(){waitForIdleSync();SystemClock.sleep(400)}
        // Propagate assertions back to the instrumentation thread instead of
        // crashing Android's main looper and losing the useful error message.
        fun main(block:()->Unit){var error:Throwable?=null;runOnMainSync{try{block()}catch(ex:Throwable){error=ex}};error?.let{throw it}}
        fun find(view:View):MiculaView?=if(view is MiculaView)view else if(view is ViewGroup)(0 until view.childCount).firstNotNullOfOrNull{find(view.getChildAt(it))} else null
        try{
            activity=startActivitySync(Intent(targetContext,MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            settle();main{ui=find(activity!!.window.decorView)!!;ui!!.setApplication("AlasViewer.log-test")};settle()
            lateinit var log:EditText
            main{
                log=(0 until ui!!.childCount).map{ui!!.getChildAt(it)}.filterIsInstance<EditText>().single{it.visibility==View.VISIBLE}
                check(log.text.contains("[2000]")&&log.text.contains("中文 😀"))
                check(log.text.getSpans(0,log.length(),ForegroundColorSpan::class.java).size==2000)
                check(log.text.getSpans(0,log.length(),StyleSpan::class.java).isNotEmpty())
                check(log.keyListener==null&&log.isTextSelectable)
                val d=targetContext.resources.displayMetrics.density
                ui!!.layoutParams=ui!!.layoutParams.apply{width=(80*log.paint.measureText("0")+72*d+2).toInt()}
            };settle()
            main{
                check(log.layout.getLineEnd(0)==82){"Full-width top rule folded: end=${log.layout.getLineEnd(0)}"}
                var from=0
                repeat(6){
                    val end=log.text.indexOf("\r\n",from)
                    check(log.layout.getLineForOffset(from)==log.layout.getLineForOffset(end-1)){"Console heading row ${it+1} folded"}
                    from=end+2
                }
                for(title in listOf("COMMISSION SCAN","SCAN DAILY")){
                    val at=log.text.indexOf(title);check(at>=0)
                    val start=log.text.toString().lastIndexOf('\n',at)+1
                    val end=log.text.indexOf("\r\n",at)
                    check(log.layout.getLineForOffset(start)==log.layout.getLineForOffset(end-1)){
                        "Console rule wrapped: $title; zero=${log.paint.measureText("0")}, rule=${log.paint.measureText("═")}, width=${log.width-log.compoundPaddingLeft-log.compoundPaddingRight}, spans=${log.text.getSpans(start,end,android.text.style.ScaleXSpan::class.java).map{it.scaleX}}, first=${log.layout.getLineWidth(log.layout.getLineForOffset(start))}, breaks=${log.layout.getLineEnd(log.layout.getLineForOffset(start))-start}, size=${end-start}"
                    }
                }
                result.putString("metrics","zero=${log.paint.measureText("0")}; rule=${log.paint.measureText("═")}; line=${log.layout.getLineWidth(0)}; available=${log.width-log.compoundPaddingLeft-log.compoundPaddingRight}")
                log.setSelection(0);log.scrollTo(0,0)
                val bitmap=android.graphics.Bitmap.createBitmap(ui!!.width,ui!!.height,android.graphics.Bitmap.Config.ARGB_8888)
                ui!!.draw(android.graphics.Canvas(bitmap))
                File(targetContext.filesDir,"log-headings-fixed.png").outputStream().use{bitmap.compress(android.graphics.Bitmap.CompressFormat.PNG,100,it)}
                bitmap.recycle()
            }
            settle()
            lateinit var unwrapped:android.text.Layout
            main{
                unwrapped=log.layout
                check(unwrapped.lineCount==2000)
                val d=targetContext.resources.displayMetrics.density
                ui!!.layoutParams=ui!!.layoutParams.apply{width=(40*log.paint.measureText("0")+72*d+2).toInt()}
            };settle()
            main{
                check(log.layout===unwrapped){"Viewport shrink rebuilt a no-wrap log"}
                check(log.layout.lineCount==2000){"Narrow viewport wrapped a console line"}
                check(log.layout.getLineWidth(0)>log.width-log.compoundPaddingLeft-log.compoundPaddingRight)
                ui!!.layoutParams=ui!!.layoutParams.apply{width=-1}
            };settle()
            fun bottom()=(log.layout.height-log.height+log.compoundPaddingTop+log.compoundPaddingBottom).coerceAtLeast(0)
            var selected="";var scroll=0
            main{
                val at=log.text.indexOf("[1000]");log.setSelection(at,at+log.text.substring(at).indexOf("\r\n"))
                selected=log.text.subSequence(log.selectionStart,log.selectionEnd).toString()
                check(log.onTextContextMenuItem(android.R.id.copy))
                check((targetContext.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).primaryClip!!.getItemAt(0).text.toString()==selected)
                // Android copy may finish selection action mode and collapse it.
                log.setSelection(at,at+selected.length)
                log.scrollTo(0,log.lineHeight*900);scroll=log.scrollY
                CppProbe.activate(ui!!,"Append and trim")
            };settle()
            main{
                check(log.text.contains("[2001]")&&!log.text.startsWith("[1]"))
                check(log.text.subSequence(log.selectionStart,log.selectionEnd).toString()==selected){"Trim lost the selected logical line: ${log.selectionStart},${log.selectionEnd}; expected=$selected; actual=${log.text.subSequence(log.selectionStart,log.selectionEnd)}"}
                check(kotlin.math.abs(log.scrollY-scroll)<=2){"Append moved the reader: $scroll -> ${log.scrollY}"}
                val props=MotionEvent.PointerProperties().apply{id=0;toolType=MotionEvent.TOOL_TYPE_MOUSE}
                val coords=MotionEvent.PointerCoords().apply{this.x=log.width/2f;this.y=log.height/2f;setAxisValue(MotionEvent.AXIS_VSCROLL,-3f)}
                val now=SystemClock.uptimeMillis()
                val wheel=MotionEvent.obtain(now,now,MotionEvent.ACTION_SCROLL,1,arrayOf(props),arrayOf(coords),0,0,1f,1f,0,0,InputDevice.SOURCE_MOUSE,0)
                check(log.dispatchGenericMotionEvent(wheel));wheel.recycle()
                check(log.scrollY>scroll){"Native log wheel did not scroll"}
            }
            fun finger(action:Int,y:Float,down:Long){main{
                val props=MotionEvent.PointerProperties().apply{id=0;toolType=MotionEvent.TOOL_TYPE_FINGER}
                val coords=MotionEvent.PointerCoords().apply{this.x=log.width*.6f;this.y=y}
                val event=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,1,arrayOf(props),arrayOf(coords),0,0,1f,1f,0,0,InputDevice.SOURCE_TOUCHSCREEN,0)
                log.dispatchTouchEvent(event);event.recycle()
            }}
            val down=SystemClock.uptimeMillis();val y=log.height*.8f
            finger(MotionEvent.ACTION_DOWN,y,down)
            for(step in 1..5){SystemClock.sleep(15);finger(MotionEvent.ACTION_MOVE,y-step*16,down)}
            finger(MotionEvent.ACTION_UP,y-80,down)
            var released=0;main{released=log.scrollY};SystemClock.sleep(130);waitForIdleSync()
            main{check(log.scrollY>released+3){"Log stopped with finger: $released -> ${log.scrollY}"}}
            val stop=SystemClock.uptimeMillis();finger(MotionEvent.ACTION_DOWN,y,stop);finger(MotionEvent.ACTION_CANCEL,y,stop)
            var stopped=0;main{stopped=log.scrollY};SystemClock.sleep(100);waitForIdleSync()
            main{check(kotlin.math.abs(log.scrollY-stopped)<=1){"A new touch did not stop inertia"}
                log.setSelection(log.length());log.scrollTo(0,bottom())
                CppProbe.activate(ui!!,"Append and trim")
            };settle()
            main{
                check(log.text.contains("[2002]"))
                check(kotlin.math.abs(log.scrollY-bottom())<=2){"Tail follow missed bottom: ${log.scrollY} vs ${bottom()}"}
                ui!!.setApplication("AlasViewer",File(targetContext.filesDir,"resources"))
            };settle()
            main{
                val d=targetContext.resources.displayMetrics.density
                val now=SystemClock.uptimeMillis()
                for(action in listOf(MotionEvent.ACTION_DOWN,MotionEvent.ACTION_UP)){
                    val event=MotionEvent.obtain(now,now,action,24*d,ui!!.height-24*d,0);ui!!.dispatchTouchEvent(event);event.recycle()
                }
            };settle()
            lateinit var endpoint:EditText;lateinit var token:EditText
            main{
                val fields=(0 until ui!!.childCount).map{ui!!.getChildAt(it)}.filterIsInstance<EditText>().filter{it.visibility==View.VISIBLE&&it.keyListener!=null}
                check(fields.size==2){"Settings editors missing: ${fields.size}"}
                endpoint=fields.minBy{it.top};token=fields.maxBy{it.top}
                check(endpoint.width>200&&token.width>200)
                endpoint.requestFocus();endpoint.setText("http://127.");endpoint.append("0.0.1:22268")
                token.requestFocus();token.setText("");ui!!.dismissKeyboard()
            };settle();SystemClock.sleep(1000)
            main{check(endpoint.text.toString()=="http://127.0.0.1:22268"&&token.text.isEmpty());ui!!.resumeApplication(false)}
            check(settings.readText().contains("http://127.0.0.1:22268")){"C++ settings did not persist edits"}
            main{ui!!.resumeApplication(true);CppProbe.scrollSettingsEnd(ui!!)};settle()
            // Wait for the existing scroll/layout glide to settle; a fixed
            // 400ms sleep can still catch its last fraction of a dp at 30Hz.
            var bottomGap=0f;val deadline=SystemClock.uptimeMillis()+2000
            do{main{bottomGap=CppProbe.settingsBottomGap(ui!!)}
                if(bottomGap in 11.5f..12.5f)break
                SystemClock.sleep(50)
            }while(SystemClock.uptimeMillis()<deadline)
            check(bottomGap in 11.5f..12.5f){"Settings bottom inset=$bottomGap"}
            main{ui!!.close()}
            result.putString("result","PASS: 80-column rules/box/centered headings, 40-column viewport without reflow/wrapping, 2000 styled rows, copy/wheel, touch inertia/stop, trim retention/tail follow, Companion URL/blank-token editing/persistence/bottom inset")
            finish(Activity.RESULT_OK,result)
        }catch(ex:Throwable){result.putString("error",ex.stackTraceToString());finish(Activity.RESULT_CANCELED,result)}
        finally{
            main{ui?.close();activity?.finish()}
            if(original==null)settings.delete() else settings.writeBytes(original)
        }
    }
}
