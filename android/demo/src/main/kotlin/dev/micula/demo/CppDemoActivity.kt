package dev.micula.demo

import android.app.Activity
import android.os.Bundle
import dev.micula.MiculaView

class CppDemoActivity:Activity(){
    private lateinit var ui:MiculaView
    override fun onCreate(state:Bundle?){
        super.onCreate(state)
        ui=MiculaView(this).apply {fitsSystemWindows=true}
        setContentView(ui);ui.setApplication("micula.cpp-demo")
    }
    override fun onResume(){super.onResume();ui.resumeApplication(true)}
    override fun onPause(){ui.resumeApplication(false);super.onPause()}
    override fun onDestroy(){ui.close();super.onDestroy()}
}
