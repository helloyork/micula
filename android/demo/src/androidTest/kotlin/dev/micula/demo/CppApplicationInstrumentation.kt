package dev.micula.demo

import android.app.Activity
import android.app.Instrumentation
import android.content.Intent
import android.os.Bundle
import android.os.SystemClock
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.widget.EditText
import dev.micula.MiculaView

/** Device regression for the shared C++ application host. */
class CppApplicationInstrumentation:Instrumentation(){
    override fun onCreate(args:Bundle?){super.onCreate(args);start()}
    override fun onStart(){
        val result=Bundle();var activity:Activity?=null
        try{
            activity=startActivitySync(Intent(targetContext,CppDemoActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            waitForIdleSync();SystemClock.sleep(500)
            runOnMainSync{
                val ui=activity.findViewById<android.view.ViewGroup>(android.R.id.content).getChildAt(0) as MiculaView
                val log=(0 until ui.childCount).map {ui.getChildAt(it)}.filterIsInstance<EditText>().single()
                check(log.text.contains("[2000]")&&log.text.contains("中文 😀"))
                check(log.text.getSpans(0,log.text.length,ForegroundColorSpan::class.java).size==2000)
                check(log.text.getSpans(0,log.text.length,StyleSpan::class.java).isNotEmpty())
                check(log.keyListener==null&&log.isTextSelectable)
                val emoji=log.text.indexOf("😀")
                log.setSelection(emoji,emoji+2)
                check(log.text.subSequence(log.selectionStart,log.selectionEnd).toString()=="😀")
                ui.resumeApplication(false);ui.resumeApplication(true)
                ui.setContent {label("Replacement")}
                check(ui.childCount==0)
                ui.close();ui.close()
            }
            result.putString("result","PASS: C++ application, 2000 styled rows, emoji selection, lifecycle, replacement and close")
            finish(Activity.RESULT_OK,result)
        }catch(ex:Throwable){result.putString("error",ex.stackTraceToString());finish(Activity.RESULT_CANCELED,result)}
        finally{runOnMainSync{activity?.finish()}}
    }
}
