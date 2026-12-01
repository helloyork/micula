package dev.micula.alasviewer

import android.app.Activity
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.graphics.Color
import android.graphics.Typeface
import android.widget.FrameLayout
import android.widget.TextView
import dev.micula.MiculaView
import java.io.File
import java.util.Locale

/** Thin Android shell; pages, settings and the ALAS client remain C++. */
class MainActivity:Activity(){
    private external fun registerTailnetActivity()
    private lateinit var ui:MiculaView
    private lateinit var meter:TextView
    private var start=0L;private var frames=0;private var cpu=0L
    private val update=object:Runnable{override fun run(){
        val now=System.nanoTime();val seconds=(now-start)/1e9
        meter.text=String.format(Locale.ROOT,"FPS %.1f · draw %.1f ms",if(seconds>0)frames/seconds else 0.0,if(frames>0)cpu/1e6/frames else 0.0)
        start=now;frames=0;cpu=0;meter.postDelayed(this,500)
    }}
    override fun onCreate(state:Bundle?){
        super.onCreate(state)
        val resourceDirectory=File(filesDir,"resources");val lang=File(resourceDirectory,"lang");lang.mkdirs()
        assets.list("lang")?.forEach {name ->assets.open("lang/$name").use {source->File(lang,name).outputStream().use {source.copyTo(it)}}}
        ui=MiculaView(this)
        try {
            registerTailnetActivity()
        } catch (_: UnsatisfiedLinkError) {
            // Builds without the optional Tailnet library have no browser bridge.
        }
        try {
            assets.open("fonts/SegoeFluentIcons.ttf").use {source ->
                val font=File(filesDir,"SegoeFluentIcons.ttf")
                font.outputStream().use {source.copyTo(it)};ui.setIconFont(font)
            }
        }catch(_:java.io.FileNotFoundException){}
        meter=TextView(this).apply {
            text="FPS —";textSize=11f;typeface=Typeface.MONOSPACE
            setTextColor(Color.WHITE);setBackgroundColor(0xc0202020.toInt());setPadding(8,4,8,4)
            importantForAccessibility=View.IMPORTANT_FOR_ACCESSIBILITY_NO
        }
        setContentView(FrameLayout(this).apply {
            fitsSystemWindows=true;addView(ui,FrameLayout.LayoutParams(-1,-1))
            addView(meter,FrameLayout.LayoutParams(-2,-2,Gravity.TOP or Gravity.END))
        })
        ui.setApplication("AlasViewer",resourceDirectory)
        val dark=resources.configuration.uiMode and android.content.res.Configuration.UI_MODE_NIGHT_MASK==android.content.res.Configuration.UI_MODE_NIGHT_YES
        val background=if(dark)0xff202020.toInt() else 0xfff3f3f3.toInt()
        window.setBackgroundDrawable(android.graphics.drawable.ColorDrawable(background))
        window.statusBarColor=Color.TRANSPARENT;window.navigationBarColor=background
        window.decorView.systemUiVisibility=if(dark)0 else View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR or View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
    }
    override fun onResume(){
        super.onResume();ui.resumeApplication(true);start=System.nanoTime();frames=0;cpu=0
        ui.onFrameRendered={_,duration->frames++;cpu+=duration};meter.postDelayed(update,500)
    }
    override fun onPause(){meter.removeCallbacks(update);ui.onFrameRendered=null;ui.resumeApplication(false);super.onPause()}
    override fun onDestroy(){ui.close();super.onDestroy()}
}
