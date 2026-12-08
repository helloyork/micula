package dev.micula.demo

import android.app.Activity
import android.app.Instrumentation
import android.content.Intent
import android.os.Bundle
import android.os.SystemClock
import dev.micula.LayerProbeChecks
import dev.micula.MiculaView

/** Run with micula.applicationDir=demo/src/androidTest/native. */
class LayerInstrumentation:Instrumentation(){
    override fun onCreate(args:Bundle?){super.onCreate(args);start()}
    override fun onStart(){
        val result=Bundle();var activity:Activity?=null;var ui:MiculaView?=null
        try{
            activity=startActivitySync(Intent(targetContext,MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            runOnMainSync{
                ui=MiculaView(activity);activity.setContentView(ui);ui!!.setApplication("micula.layer-probe")
            }
            var status=""
            val until=SystemClock.uptimeMillis()+10000
            do{
                SystemClock.sleep(100)
                runOnMainSync{status=LayerProbeChecks.status()}
            }while(status.startsWith("WAIT:")&&SystemClock.uptimeMillis()<until)
            check(status.startsWith("PASS:")){status}
            result.putString("result",status);finish(Activity.RESULT_OK,result)
        }catch(ex:Throwable){result.putString("error",ex.stackTraceToString());finish(Activity.RESULT_CANCELED,result)}
        finally{runOnMainSync{ui?.close();activity?.finish()}}
    }
}
