package dev.micula.demo

import android.app.Activity
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.os.Build
import android.os.Bundle
import android.view.View
import android.view.WindowInsetsController
import android.view.Gravity
import android.graphics.Typeface
import android.widget.FrameLayout
import android.widget.TextView
import java.util.Locale
import dev.micula.*
import java.io.File
import java.io.FileNotFoundException

/** The original settings example's navigation-and-cards composition, in ordinary Kotlin. */
class MainActivity : Activity() {
    private lateinit var micula: MiculaView
    private lateinit var navigation: MiculaNavigation
    private lateinit var fpsLabel: TextView
    private var fpsWindow=0L
    private var fpsFrames=0
    private var fpsCpu=0L
    private var fpsCpuMax=0L
    private val fpsUpdate=object : Runnable {
        override fun run() {
            val now=System.nanoTime()
            val seconds=(now-fpsWindow)/1e9
            val fps=if(seconds>0)fpsFrames/seconds else 0.0
            val cpu=if(fpsFrames>0)fpsCpu/1e6/fpsFrames else 0.0
            fpsLabel.text=String.format(Locale.ROOT,"FPS %.1f · draw %.1f / %.1f ms · %.0f Hz",
                fps,cpu,fpsCpuMax/1e6,micula.display?.refreshRate ?: 0f)
            fpsWindow=now;fpsFrames=0;fpsCpu=0;fpsCpuMax=0
            fpsLabel.postDelayed(this,500)
        }
    }
    private var selectedPage=0
    private var paneOpen=true
    private var wide=false
    private var compactCards=false
    private var autoClean=true
    private var olderThan=3
    private var freeGb=20f
    private var archive="Downloads/Archive"
    private var theme=0
    private var whenToRun=1
    private var hour=1
    private var onBattery=false
    private var downloads=true
    private var desktop=false
    private var screenshots=true
    private var expanded=false
    private var scrollChoice=0
    private val scrollChecks=BooleanArray(40)
    private var status="上次清理：2 小时前 · 此示例不会移动或删除文件"

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        savedInstanceState?.let {
            selectedPage=it.getInt("page");autoClean=it.getBoolean("autoClean",true)
            olderThan=it.getInt("olderThan",3);freeGb=it.getFloat("freeGb",20f)
            archive=it.getString("archive",archive);theme=it.getInt("theme")
            whenToRun=it.getInt("when",1);hour=it.getInt("hour",1);onBattery=it.getBoolean("battery")
            downloads=it.getBoolean("downloads",true);desktop=it.getBoolean("desktop")
            screenshots=it.getBoolean("screenshots",true);expanded=it.getBoolean("expanded")
            status=it.getString("status",status)
            scrollChoice=it.getInt("scrollChoice")
            it.getBooleanArray("scrollChecks")?.let {checks ->
                checks.copyInto(scrollChecks,endIndex=minOf(checks.size,scrollChecks.size))
            }
        }
        wide=resources.configuration.screenWidthDp>=1000
        paneOpen=if(savedInstanceState!=null && savedInstanceState.getBoolean("wide")==wide)
            savedInstanceState.getBoolean("paneOpen",wide) else wide
        compactCards=resources.configuration.screenWidthDp-(if(wide)184 else 48)<640
        micula=MiculaView(this)
        loadLocalIconFont()
        val density=resources.displayMetrics.density
        fpsLabel=TextView(this).apply {
            text="FPS —";textSize=11f;typeface=Typeface.MONOSPACE
            setTextColor(Color.WHITE);setBackgroundColor(0xc0202020.toInt())
            val pad=(6*density).toInt();setPadding(pad,pad/2,pad,pad/2)
            isClickable=false;isFocusable=false
            importantForAccessibility=View.IMPORTANT_FOR_ACCESSIBILITY_NO
        }
        setContentView(FrameLayout(this).apply {
            fitsSystemWindows=true
            addView(micula,FrameLayout.LayoutParams(-1,-1))
            addView(fpsLabel,FrameLayout.LayoutParams(-2,-2,Gravity.TOP or Gravity.END).apply {
                topMargin=(6*density).toInt();marginEnd=(8*density).toInt()
            })
        })
        applyTheme()
        micula.setContent {
            navigation=navigationView(selected=selectedPage,paneOpen=paneOpen,openPaneWidth=184f,
                onSelect={selectedPage=it;if(!wide){navigation.paneOpen=false;paneOpen=false}},
                onPaneToggle={paneOpen=it}) {
                page("常规",NavigationIcon.Settings) {generalPage()}
                page("计划",NavigationIcon.Calendar) {schedulePage()}
                page("文件夹",NavigationIcon.Folder) {foldersPage()}
                page("滚动测试",NavigationIcon.Home) {scrollPage()}
                page("关于",NavigationIcon.Info,footer=true) {aboutPage()}
            }
        }
    }

    private fun loadLocalIconFont() {
        // This optional asset exists only in this machine's debug demo. A clean
        // checkout or a release variant uses the built-in vector fallback.
        val input=try {assets.open("fonts/SegoeFluentIcons.ttf")} catch (_: FileNotFoundException) {return}
        val file=File(filesDir,"SegoeFluentIcons.ttf")
        input.use {source -> file.outputStream().use {source.copyTo(it)}}
        micula.setIconFont(file)
    }

    // Compact pages keep the same card grouping, placing longer controls below their wording.
    // Short switch rows retain the original title-left/control-right shape.
    private fun MiculaScope.setting(title: String, detail: String="", stackOnCompact: Boolean=true,
                                    content: MiculaScope.() -> Unit = {}) {
        if(compactCards && stackOnCompact) card {
            column(gap=8f) {
                label(title)
                if(detail.isNotEmpty()) label(detail)
                content()
            }
        } else card(title,detail,content)
    }

    private fun MiculaScope.generalPage() {
        pageTitle("常规")
        cardGroup {
            setting("自动清理",if(compactCards)"清理较旧文件" else "将较长时间未打开的文件移到归档位置",false) {
                toggle(checked=autoClean) {autoClean=it}
            }
            setting("清理文件时间","从上次打开文件时计算") {
                dropDown(listOf("1 天","1 周","2 周","30 天","60 天","90 天"),olderThan) {olderThan=it}
            }
            setting("保留可用空间","低于此值时提前清理") {
                row {
                    val readout=label("${freeGb.toInt()} GB")
                    slider(freeGb,5f,100f,5f) {freeGb=it;readout.text="${it.toInt()} GB"}
                }
            }
            setting("归档位置","使用系统输入法、选择和复制") {
                textField(archive,"归档目录") {archive=it}
            }
        }
        heading("外观")
        setting("主题","跟随系统或选择固定配色") {
            segmented(listOf("系统","浅色","深色"),theme) {theme=it;applyTheme()}
        }
        heading("最近活动")
        val message=label(status)
        card {
            row {
                button("立即清理",ButtonStyle.Accent) {
                    status="检查完成 · 这是演示，没有修改文件";message.text=status
                }
                button("查看日志") {status="暂无新的清理记录";message.text=status}
            }
        }
    }

    private fun MiculaScope.schedulePage() {
        pageTitle("计划")
        cardGroup {
            setting("运行时间","选择自动清理的触发条件") {
                segmented(listOf("登录时","每天","每周"),whenToRun) {whenToRun=it}
            }
            setting("每天的时刻","用于每天和每周计划") {
                dropDown(listOf("午夜","02:00","04:00","06:00","中午","18:00"),hour) {hour=it}
            }
            setting("使用电池时",if(compactCards)"仍然执行计划" else "没有连接电源时仍然运行清理",false) {
                toggle(checked=onBattery) {onBattery=it}
            }
        }
        heading("计划说明")
        card {label("此示例只展示设置界面，不会注册后台任务或申请设备权限。")}
    }

    private fun MiculaScope.foldersPage() {
        pageTitle("文件夹")
        cardGroup {
            setting("下载",if(compactCards)"包含下载内容" else "清理下载目录中满足条件的文件",false) {
                toggle(checked=downloads) {downloads=it}
            }
            setting("桌面",if(compactCards)"包含桌面内容" else "保留桌面上的文件夹结构",false) {
                toggle(checked=desktop) {desktop=it}
            }
            setting("屏幕截图",if(compactCards)"包含截图内容" else "将较旧的屏幕截图移到归档位置",false) {
                toggle(checked=screenshots) {screenshots=it}
            }
        }
        heading("更多设置")
        expander("排除规则",detail="展开查看额外选项",expanded=expanded,onExpanded={expanded=it}) {
            setting("归档目录",if(compactCards)"始终排除" else "归档位置中的文件不参与清理",false) {
                checkBox("排除",checked=true).enabled=false
            }
            setting("文件权限","目录授权由应用通过 Android 系统管理") {
                button("查看") {micula.dismissKeyboard()}
            }
        }
    }

    private fun MiculaScope.aboutPage() {
        pageTitle("关于")
        setting("Micula","Android 平板示例 · 0.7",false)
        card {label("参照原库 settings 示例：以导航组织页面，以卡片包裹设置项。")}
        card {button("C++ 页面与彩色日志") {
            startActivity(android.content.Intent(this@MainActivity,CppDemoActivity::class.java))
        }}
        heading("试用项目")
        card {
            column(gap=12f) {
                label("切换页面后返回，输入内容和设置会保留。横竖屏都可使用，页面独立滚动。")
                label("外接键盘时，点击输入框外或切换页面会请求收起输入法。")
                button("返回常规",ButtonStyle.Accent) {navigation.selected=0;selectedPage=0}
            }
        }
    }

    private fun MiculaScope.scrollPage() {
        pageTitle("滚动测试")
        card {label("在页面空白或卡片文字上拖动、快速滑动，或使用鼠标滚轮。下拉框沿用 Windows：滚轮逐项切换选择，Shift + 滚轮只滚动列表；弹层上的滚轮不会移动背景页面。")}
        val selection=label("已选择：选项 ${scrollChoice+1}")
        setting("长下拉列表","共 80 项，可测试滚轮、拖动和滚动条") {
            dropDown((1..80).map {"选项 $it"},scrollChoice) {
                scrollChoice=it;selection.text="已选择：选项 ${it+1}"
            }
        }
        heading("长页面")
        cardGroup {
            repeat(40) {index ->
                setting("测试项 ${index+1}","滚动后确认文字、开关和点击位置仍然对齐",false) {
                    toggle(checked=scrollChecks[index]) {scrollChecks[index]=it}
                }
            }
        }
        card {label("已到页面底部 · 可向上滚动返回顶部")}
    }

    private fun applyTheme() {
        if(theme==0)micula.followSystemTheme() else micula.setDarkTheme(theme==2)
        val dark=theme==2 || (theme==0 && resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK==Configuration.UI_MODE_NIGHT_YES)
        // Keep system bars visible. Their backing surface matches Micula, including
        // the inset padding behind transparent bars on Android 15 and later.
        val background=if(dark)0xff202020.toInt() else 0xfff3f3f3.toInt()
        window.setBackgroundDrawable(ColorDrawable(background))
        window.statusBarColor=Color.TRANSPARENT
        window.navigationBarColor=background
        if(Build.VERSION.SDK_INT>=28) window.navigationBarDividerColor=Color.TRANSPARENT
        if(Build.VERSION.SDK_INT>=29) {
            window.isStatusBarContrastEnforced=false
            window.isNavigationBarContrastEnforced=false
        }
        if(Build.VERSION.SDK_INT>=30) {
            val appearance=WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or
                WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS
            window.insetsController?.setSystemBarsAppearance(if(dark)0 else appearance,appearance)
        } else {
            val appearance=View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR or View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
            window.decorView.systemUiVisibility=(window.decorView.systemUiVisibility and appearance.inv()) or
                (if(dark)0 else appearance)
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {super.onConfigurationChanged(newConfig);applyTheme()}
    override fun onStart() {
        super.onStart()
        fpsWindow=System.nanoTime();fpsFrames=0;fpsCpu=0;fpsCpuMax=0
        micula.onFrameRendered={_,duration ->
            fpsFrames++;fpsCpu+=duration;fpsCpuMax=maxOf(fpsCpuMax,duration)
        }
        fpsLabel.postDelayed(fpsUpdate,500)
    }
    override fun onStop() {
        fpsLabel.removeCallbacks(fpsUpdate);micula.onFrameRendered=null
        super.onStop()
    }
    override fun onSaveInstanceState(out: Bundle) {
        out.putInt("page",selectedPage);out.putBoolean("wide",wide);out.putBoolean("paneOpen",paneOpen)
        out.putBoolean("autoClean",autoClean);out.putInt("olderThan",olderThan);out.putFloat("freeGb",freeGb)
        out.putString("archive",archive);out.putInt("theme",theme);out.putInt("when",whenToRun);out.putInt("hour",hour)
        out.putBoolean("battery",onBattery);out.putBoolean("downloads",downloads);out.putBoolean("desktop",desktop)
        out.putBoolean("screenshots",screenshots);out.putBoolean("expanded",expanded);out.putString("status",status)
        out.putInt("scrollChoice",scrollChoice);out.putBooleanArray("scrollChecks",scrollChecks)
        super.onSaveInstanceState(out)
    }
    override fun onDestroy() {micula.close();super.onDestroy()}
}
