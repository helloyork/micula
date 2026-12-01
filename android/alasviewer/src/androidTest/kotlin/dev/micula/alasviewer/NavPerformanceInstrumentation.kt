package dev.micula.alasviewer
import android.app.Activity
import android.app.Instrumentation
import android.content.Intent
import android.os.Bundle
import android.os.SystemClock
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.text.Layout
import android.text.style.ForegroundColorSpan
import dev.micula.MiculaView
import dev.micula.CppProbe

/** 2000 styled rows: width-only resize, live updates, and arrival during motion. */
class NavPerformanceInstrumentation:Instrumentation(){
    override fun onCreate(args:Bundle?){super.onCreate(args);start()}
    override fun onStart(){
        val result=Bundle();var activity:Activity?=null;var ui:MiculaView?=null
        fun main(block:()->Unit){var error:Throwable?=null;runOnMainSync{try{block()}catch(ex:Throwable){error=ex}};error?.let{throw it}}
        fun find(view:View):MiculaView?=if(view is MiculaView)view else if(view is ViewGroup)(0 until view.childCount).firstNotNullOfOrNull{find(view.getChildAt(it))} else null
        val widthCpu=mutableListOf<Double>();val liveCpu=mutableListOf<Double>();val intervals=mutableListOf<Double>()
        var phase=0;var collecting=false;var previous=0L;var previousWidth=0
        var previousLayout:Layout?=null;var previousText:CharSequence?=null
        var resizeFrames=0;var liveModels=0;var injected=false;var arrivedDuringMotion=false;var frameError:Throwable?=null
        try{
            activity=startActivitySync(Intent(targetContext,MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            main{ui=find(activity!!.window.decorView)!!;ui!!.setApplication("AlasViewer.nav-perf")}
            SystemClock.sleep(800)
            lateinit var log:EditText
            main{
                log=(0 until ui!!.childCount).map{ui!!.getChildAt(it)}.filterIsInstance<EditText>().single{it.visibility==View.VISIBLE}
                CppProbe.activate(ui!!,"Pause updates")
            }
            SystemClock.sleep(200)
            main{ui!!.onFrameRendered={start,duration->if(collecting){
                if(phase==1)widthCpu.add(duration/1e6) else if(phase==2)liveCpu.add(duration/1e6)
                if(previous!=0L)intervals.add((start-previous)/1e6);previous=start
                try{
                    val bounds=CppProbe.fieldBounds(ui!!,log);val d=log.resources.displayMetrics.density
                    check(kotlin.math.abs(log.width-(bounds[2]-bounds[0])*d)<=2){"Editor width lagged behind animated frame"}
                    check(log.layout.lineCount==2000){"No-wrap log gained visual lines: ${log.layout.lineCount}"}
                    if(previousText===log.text&&previousLayout!=null)
                        check(log.layout===previousLayout){"Width-only change rebuilt the no-wrap text layout"}
                    else if(phase==2)liveModels++
                    val resized=previousWidth!=0&&log.width!=previousWidth
                    if(resized){
                        resizeFrames++
                        if(phase==3){
                            if(!injected){injected=true;CppProbe.activate(ui!!,"Final update")}
                            else if(log.text.endsWith("Final log update 中文 😀"))arrivedDuringMotion=true
                        }
                    }
                    previousWidth=log.width;previousText=log.text;previousLayout=log.layout
                }catch(ex:Throwable){frameError=ex}
            }}}
            fun toggles(count:Int){repeat(count){
                main{collecting=true;previous=0;previousWidth=log.width;CppProbe.activate(ui!!,"Toggle pane")}
                SystemClock.sleep(350);main{collecting=false};SystemClock.sleep(150)
            }}
            main{phase=1};toggles(4)
            main{log.requestFocus();log.setSelection(8,12);previousLayout=null;previousText=null};toggles(4)
            main{
                check(log.selectionStart==8&&log.selectionEnd==12){"Resize changed the selection"}
                ui!!.dismissKeyboard();phase=2;CppProbe.activate(ui!!,"Resume updates")
                previousLayout=null;previousText=null
            };toggles(8)
            main{phase=3;CppProbe.activate(ui!!,"Pause updates")};toggles(1)
            SystemClock.sleep(300)
            main{
                frameError?.let{throw it}
                check(resizeFrames>16){"Too few actual width changes: $resizeFrames"}
                check(liveModels>2){"Log model did not refresh: $liveModels"}
                check(injected&&arrivedDuringMotion){"Incoming log was not displayed during motion"}
                check(log.text.endsWith("Final log update 中文 😀"))
                check(log.text.getSpans(0,log.length(),ForegroundColorSpan::class.java).size==2000)
            }
            fun percentile(values:List<Double>,q:Double)=values.sorted()[((values.size-1)*q).toInt()]
            result.putString("result","PASS: nowrap layout identity across width changes/focus, live arrival during motion, 2000 logical rows/styles/selection; resized=$resizeFrames liveModels=$liveModels; width-only CPU median=${percentile(widthCpu,.5)} ms p95=${percentile(widthCpu,.95)} ms; live CPU median=${percentile(liveCpu,.5)} ms p95=${percentile(liveCpu,.95)} ms; draw interval median=${percentile(intervals,.5)} ms p95=${percentile(intervals,.95)} ms")
            finish(Activity.RESULT_OK,result)
        }catch(ex:Throwable){result.putString("error",ex.stackTraceToString());finish(Activity.RESULT_CANCELED,result)}
        finally{main{ui?.onFrameRendered=null;activity?.finish()}}
    }
}
