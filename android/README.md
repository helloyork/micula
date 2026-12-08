# Micula for Android（实验版）

Android 移植在 `android` 分支维护；Windows 的稳定发布保留在 `master`。
本分支仍是兼容子集，不将 Android 试用 APK 视为正式发布。

这是一个正常的 Android View 库：应用侧用 Kotlin 创建控件、修改状态和处理事件，不需要编写 JNI 或 C++。布局、控件状态、动画与绘制逻辑来自 Micula 的共享 C++ 实现，Android 后端通过系统 Canvas、TextPaint 和 StaticLayout 绘制。不使用 Qt、Skia 分发包或其他 GUI 运行时。

当前要求 Android 8.0 / API 26 及以上，包含 `arm64-v8a` 和 `x86_64`。不包含 32 位 ARM 库。完整范围与 Linux 评估见 [portability.md](../docs/portability.md)。

快捷键录入控件、`KeyCombination` 和全局热键目前仅支持 Windows。Android 聚合头不会包含 `key_combination.h` / `shortcut.h`；直接包含它们会产生明确的编译错误。共享应用请用 `_WIN32` 限定这部分代码，Android 的普通按键事件仍按宿主原有接口分发。

## 运行平板示例

安装 `demo/build/outputs/apk/debug/demo-debug.apk`。0.7 示例参照原库 `examples/settings`：NavigationView 左侧导航，右侧是常规、计划、文件夹、滚动测试和关于页面，设置项放在卡片/卡片组中。关于页可打开由 C++ 构建的页面和 2000 行彩色日志样例。每页独立滚动，切换页面保留原来的控件树和输入内容。

0.7.1 让 Kotlin 和 C++ 输入框都由共享 Painter 绘制底色、1dp 半透明描边及底线，替换原生 EditText 的临时实色边框；焦点与笔/鼠标悬停同步到共享状态。C++ `showAccentUnderline=false` 的只读日志保留普通底线，选择文本时不显示蓝色强调线。Windows 绘制保持原实现。

0.7.2 的 C++ 只读多行框增加手指拖动惯性及触摸停止，保留长按、触笔和鼠标选择；惯性由 View 动画回调推进，不依赖外层 C++ 控件是否处于动画状态。等宽日志中的制表字符按单个字符格显示，避免 Android 回退字体撑宽 Rich 标题；CRLF 保留原始文本/索引但不额外占列。

0.7.3 将短间隔动画帧接入 Android 的 `postOnAnimation`，避免绘制完成后再额外等待 16ms。长日志的 UTF-16 索引按版本缓存；绘制中读取节点复用宿主索引，原生输入框避免重复放置/测量。未聚焦的只读多行框在推动内容的导航宽度动画中复用旧文本排版并按当前边界裁剪，结束后一次应用最新日志和最终宽度；输入框或选区获得焦点后仍实时布局。只读样式整体替换，避免逐个修改当前 Editable 上的字体样式而反复重排。Windows 帧时钟与导航布局不变。此优化不消除整批长日志更新及最终重排的全部成本。

0.7.4 用独立的 Android C++ `TextBox::wordWrap` / `SetWordWrap(bool)` 替代上述动画期冻结：普通多行框默认折行，C++ 日志示例和 AlasViewer LogView 默认关闭自动折行，保留原有换行。无折行、无省略号且文字/字体/样式未变时，视口尺寸变化复用已有文本布局，原生编辑器仍按真实尺寸测量/放置；不冻结宽度、选区或新日志。动画期间的更新立即走正常同步。此处也规避 Android 12 原生 TextView 即使无折行仍按省略宽度触发的重复测量。整批日志更新本身仍有成本，尚未改成逐行增量更新。Windows TextBox 和日志行为保持原样。

示例不锁定方向。窗口宽度达到 1000dp 时默认展开导航，否则默认显示 48dp 导航栏，并可用按钮展开，选中新页面后收起。示例展开侧栏为原 settings 示例的 184dp。页面内容最大宽度为 1000dp；窄屏时长控件排在卡片文字下方，短开关行保留左右排列。旋转时通过 Activity 的 Bundle 保存页面、开关、滑块、选择项、输入文字和展开状态。

0.3 恢复共享的 Windows 设计尺寸：普通控件和输入框 32、卡片最小高度 64、导航行 36、收起侧栏 48、默认列间距 4，并取消页面额外的 16dp 上下内边距。Android 把这些布局单位解释为 dp；不再额外放大触控控件。多行内容或上下排列的控件仍会撑高卡片。Canvas 只做一次 density 缩放，文字保留系统字体缩放；不同系统的显示缩放设置仍可能造成物理尺寸差异。

0.4 保留时间、电量、通知等系统状态栏显示：状态栏透明，其背后的窗口底色与 Micula 一致，底部导航栏也使用相同底色。浅色主题使用深色系统图标，深色主题使用浅色图标，切换主题时同步更新。内容保留系统安全内边距，避免被状态栏和导航栏遮挡；Android 12 和强制边到边显示的新版系统分别使用对应的系统接口。窗口外观由示例 Activity 管理，库不会擅自修改其他宿主的系统栏。

共享 ToggleSwitch 也修复了把手短点击被 MOVE 事件吞掉的问题：移动未超过 4 个布局单位时仍属于点击，超过后才记为拖动；拖动后的松手不会重复切换。Windows 鼠标、触屏、笔和 Android 共用此判定。

0.5 修正导航展开按钮图标偏右：Android 的单行图标遵循原 Painter 的左对齐约定，不再将 C++ 已经计算好的居中位置再次居中。矢量回退和字体图标都使用相同约定。新增手写笔、橡皮擦端和鼠标的悬停进入/移动/离开事件，复用 Windows 的悬停状态和坐标分发；同一控件内移动、Peek 导航、滚动条感知和窗口失焦清理也接入。原生输入框保留自己的悬停，遮住输入框的 C++ 弹层优先。共享 SideNav 的按下高亮不再依赖先有悬停，修复触屏导航只有选中底色的问题。

0.6 接入鼠标/指针设备的纵向 `ACTION_SCROLL`，将滚轮刻度传给命中控件并向父滚动容器传递。下拉框完整沿用 Windows 原交互：滚轮逐项切换选项，Shift + 滚轮只滚动列表，弹层不向背景页面传递滚轮。0.6.1 已撤回此前误加的专属行为，Android 宿主只转发滚轮和本次事件的 Shift 状态。收起且有焦点的下拉框保留滚轮切换选项。新增“滚动测试”页：40 张设置卡片和 80 项下拉框，便于检查拖动、惯性、滚轮、滚动条及滚动后的点击位置。测试项状态在页面切换和旋转后保留。水平滚轮和系统旋钮输入仍未接入。

用户已确认 0.5 手写笔悬停和导航按钮位置正常。0.7 在获准使用模拟器后，于 MuMu Android 12 横屏运行完整 SmokeInstrumentation：页面/弹层滚轮、Shift 状态、笔/鼠标悬停、按下反馈、开关把手、导航、输入与生命周期均通过。注入事件不能代替真实外接鼠标/触笔兼容性验收。

0.6.2 补齐 Android 下拉弹出列表的按住反馈：笔/手指接触后即使没有 hover，也使用原有 pressed 底色显示当前行。滚动宿主取消捕获或系统取消事件会清除 pressed，不会选中选项。Windows 的高亮和所有平台的选择/滚轮动作保持原实现；按住与取消的像素/回调检查已在 0.7 回归通过。

0.6.2 示例右上角显示 `FPS · draw 平均/最大 ms · 屏幕 Hz`，每 500ms 更新一次。FPS 计数来自 `MiculaView.onFrameRendered` 的实际绘制，不把定时器/屏幕刷新次数当作绘制次数，也不为统计强制刷新 Micula。静止时 FPS 可以降到 0；持续滚动或动画时再观察。draw 是 UI 线程记录绘图和生成无障碍节点等工作的耗时，不代表 GPU 执行时间或最终呈现帧率。统计在后台停止，回来后重新计数，无需开发者选项或调试权限。

```powershell
adb install -r demo/build/outputs/apk/debug/demo-debug.apk
adb shell am start -n dev.micula.demo/.MainActivity
```

APK 使用本地 debug 签名，适合设备试用。0.1 经过 API 36 x86_64 模拟器验证，用户已反馈平板常用控件行为正常。0.2–0.5 完成 APK/AAR 构建和 Lint，按用户要求没有在本机运行模拟器。开关和导航按下反馈经过 Windows 无窗口输入分发回归；系统栏、图标和真实笔/触屏显示仍需设备确认。

## Kotlin 接入

同一 Gradle 工程可以 `implementation(project(":micula"))`。外部工程可将 `micula-release.aar` 放进 `app/libs/`：

```kotlin
dependencies {
    implementation(files("libs/micula-release.aar"))
}
```

消费方使用 Kotlin 2.2.10 或更新的兼容版本、Java 17，并设置 `minSdk = 26`。AAR 已包含两个 ABI 的原生库及 JNI 混淆保留规则；直接使用 AAR 不需要 NDK。Kotlin 标准库由消费方的 Kotlin Gradle 插件提供。

```kotlin
import android.app.Activity
import android.os.Bundle
import dev.micula.*

class MainActivity : Activity() {
    private lateinit var ui: MiculaView

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        ui = MiculaView(this).apply { fitsSystemWindows = true }
        setContentView(ui)
        ui.setContent {
            column(padding = 24f, gap = 16f, maxWidth = 1000f) {
                pageTitle("设置")
                val status = label("准备就绪")
                cardGroup {
                    card("启用同步", "通过 Kotlin 接收 C++ 控件事件") {
                        toggle(checked = true) { status.text = "同步：$it" }
                    }
                }
                val meter = progress(.5f)
                slider(.5f) { meter.value = it }
                textField(hint = "输入名称") { status.text = it }
                button("保存", ButtonStyle.Accent) { status.text = "已保存" }
            }
        }
    }

    override fun onDestroy() {
        ui.close()
        super.onDestroy()
    }
}
```

`MiculaView` 有标准的 `(Context, AttributeSet)` 构造函数，也可以放进 XML 或 Fragment。Fragment 在 `onDestroyView()` 调用 `close()`。可作为现有 View 布局的一部分使用；当前未提供专门的 Compose API，可由消费方用 `AndroidView` 承载。

## NavigationView

`navigationView` 是 `setContent` 唯一的顶层节点；它占满宿主，每个 `page` 自带独立 ScrollView。直接使用原库的 C++ NavigationView/SideNav，页面切换不重建控件。正常页面必须先于 `footer = true` 的页面添加。

```kotlin
lateinit var navigation: MiculaNavigation
ui.setContent {
    navigation = navigationView(selected = 0, paneOpen = true, onSelect = { index ->
        // 保存当前页面；需要时可在这里关闭窄屏导航。
    }) {
        page("常规", NavigationIcon.Settings) {
            pageTitle("常规")
            card("主题") { segmented(listOf("系统", "浅色", "深色")) {} }
        }
        page("计划", NavigationIcon.Calendar) {
            pageTitle("计划")
            card("使用电池时") { toggle(checked = false) {} }
        }
        page("关于", NavigationIcon.Info, footer = true) { pageTitle("关于") }
    }
}
// 修改已有导航，不重建页面；属性赋值不会再次回调 onSelect/onPaneToggle。
navigation.selected = 1
navigation.paneOpen = false
```

提供 `PaneStyle.Fixed` / `Toggle` / `Peek` / `Minimal`，以及 `openPaneWidth`、`onPaneToggle`。默认使用 Toggle，库默认展开宽度沿用 C++ 的 320dp，示例显式指定 184dp；Peek 可由手写笔或鼠标悬停触发。收起时仍然保留图标导航栏。窄屏展开采用原库的挤压页面布局，尚未增加 Android 专属抽屉覆盖模式。返回键先关闭弹层，再关闭可收起的导航。

导航图标包含 Home、Settings、Calendar、Folder 和 Info，通过系统 Canvas 绘制，可使用下面的字体文件接口。基础无障碍节点导出导航按钮、页面名称和选中状态；完整 TalkBack 手势仍待设备验证。

## 可选图标字体与本地试用

`ui.setIconFont(file)` 为该 View 指定一个使用 Micula 字形码点的本地字体，`setIconFont(null)` 恢复内置矢量子集。文件先由 Android 校验并加载，所有四种图标字号共用它；图标由共享控件按测量结果定位，不受系统文字缩放影响。设置跨 `setContent` 保留，互不影响其他 View。文件须保留到 `close()`，更换内容时使用新路径。

默认构建不包含图标字体，使用内置矢量子集；覆盖范围有限，部分图标可能缺失。
本机 Windows 已安装 Segoe Fluent Icons 时，可自行检查字体文件，明确指定给本地 debug 构建。
常见路径是 `C:/Windows/Fonts/SegoeIcons.ttf`，可在 Windows“设置 → 个性化 → 字体”核对字体名称。
构建脚本不会搜索、下载或自动选用该文件。在 `android/` 目录运行：

```powershell
Test-Path C:/Windows/Fonts/SegoeIcons.ttf
.\gradlew.bat :demo:assembleDebug -Pmicula.iconFont=C:/Windows/Fonts/SegoeIcons.ttf
```

参数接受明确的本地文件路径，建议使用绝对路径及 `/` 分隔符；指定文件不存在时构建报错。
脚本仅将它放入构建目录中的 debug 资源，不改动源码资源目录，不进入 release 示例或库 AAR。
AlasViewer 的 debug 构建同样支持该参数。取消该参数重新构建时会移除之前生成的字体资源。

构建者自行确认字体的适用条款及使用权限；拥有本机字体不等于获得嵌入或分发许可。
包含该字体的试用 APK 不作为本项目的分发产物。需要分发时使用无字体构建，或改成已获许可且码点兼容的资源。
仓库不接收 Microsoft 字体文件。长期图标方案是逐步提供自有或允许分发的矢量资源，保持控件的图标接口不变。

给自动化脚本和 Agent：默认不设置 `micula.iconFont`；仅在用户明确提供文件时传入。
不要下载字体、将字体复制到受版本控制的 assets 中，或假定能分发带字体的 debug APK。
全局 C++ `HasFluentIcons()` 仍保守返回 false，不代表某个 View 的字体文件配置。

## API 与生命周期

- 所有构建、节点操作、主题切换、`close()` 和回调都在 Android 主线程执行。
- `setContent` 重建整个树；保存应用状态，再重新构建。旧控件句柄会被拒绝。业务状态仍由 Activity/ViewModel 等应用层管理，没有隐式响应式重组。
- `label` / `heading` / `pageTitle` 返回可修改 `.text` 的对象；开关返回 `.checked`，滑块与进度返回 `.value`。通用句柄有 `.enabled`、`.visible` 和以 View 像素计的 `.bounds`。布局参数采用 dp，文本跟随系统字体缩放。
- 程序修改 `.checked` / `.value` 不会主动触发用户回调。滑块的 `onChange` 用于连续拖动，`onCommit` 在释放时触发。
- `setDarkTheme(Boolean)` 固定配色，`followSystemTheme()` 恢复跟随系统。主题色目前使用默认蓝色，没有接入 Android 动态取色。
- `column` 支持 `padding`（水平内边距）、`gap`、`maxWidth`；`row` 支持 `align` 和 `gap`。顶层自带纵向滚动容器。一个 `card` 只接受一个内容节点，多个控件请先套 `row` / `column`。`cardGroup` 和 `expander` 的直接子项必须是 `card`。
- `textField` 返回真正的 Android `EditText`，可以继续配置 `inputType`、`imeOptions` 等。输入法、选择、剪贴板和输入框无障碍交给系统。它由 C++ 布局定位，按共享控件树顺序绘制，因此下拉层可以正确覆盖输入框。它并未移植 Windows C++ `TextBox` 的富文本、验证和编辑协议。
- 点击输入框外、切换页面或输入框隐藏时会清除编辑焦点并请求隐藏输入法；从当前输入框直接切换到另一个编辑器不会主动隐藏。应用也可以调用 `dismissKeyboard()`。外接键盘下的候选栏最终行为由输入法响应系统隐藏请求的方式决定。
- 临时离开窗口只停止帧回调；最终销毁宿主时必须显式 `close()`。不要在每次 `onDetachedFromWindow` 后关闭再复用同一个 View。
- 支持单指触摸、笔/鼠标悬停和纵向鼠标滚轮，主手指提前抬起会取消本次手势。普通手指接触不模拟悬停，笔和鼠标移出或窗口失焦会清理高亮。水平滚轮、系统旋钮、外接键盘快捷键、TalkBack 虚拟控件手势和范围操作仍待完善。

## 从源码构建

### 共享 C++ 页面

已有 C++ 项目可实现 `<micula/backend/android/application.h>` 的 `Application`，在 `Build(Surface&, Environment&)` 中构建原有 Widget 树，并用 `RegisterApplication("my.app", factory)` 注册。Kotlin 宿主只需：

```kotlin
val ui = MiculaView(this)
setContentView(ui)
ui.setApplication("my.app", resourceDirectory = filesDir)
// Activity.onResume / onPause 中分别调用 resumeApplication(true / false)。
// Activity.onDestroy 中调用 close()。
```

`setApplication` 与 `setContent` 相互替换整个树，旧句柄/旧投递目标失效。应用工厂还有 `Tick`、`WantsFrame`、`Resume`、`Pause`、`Close`。工作线程持有 `surface.dispatch.Destination()` 并用 `micula::Post(target, fn)` 投递；UI 修改仍在主线程执行。

应用目录提供 `CMakeLists.txt`，通过 `target_sources(micula_android PRIVATE ...)` 与 `target_link_libraries` 加入共享代码。构建时传 `-Pmicula.applicationDir=D:/path/to/app/android`。工厂须与 JNI 宿主链接进同一 `.so`，不能另建一个私有注册表的插件 `.so`。纯 Kotlin 使用预构建 AAR；新增 C++ 应用需要按应用源文件重建原生宿主，无需自行编写 JNI。

debug 默认链接 `demo/cpp` 样例；未指定应用目录的 release AAR 不含样例工厂或字体。AlasViewer 的共用源码/一键 exe+APK 构建方式见 [移植记录](../docs/alasviewer-port.md)，SCL 模块的接合边界见 [运行时集成](../docs/runtime-integration.md)。

C++ TextBox 当前覆盖多行彩色/粗体 Run、选择/复制、内部滚动、基本输入过滤和提交；完整验证/拒绝提示、清除按钮、路径框及任意字体 Run 尚未完成。Kotlin `textField` 保留原有单行 EditText API。

### 工具链

本工程使用 Gradle 8.11.1、AGP 8.10.1、Kotlin 2.2.10、JDK 17、SDK 36、NDK 27.2.12479018 和 SDK CMake 3.22.1。安装对应组件并配置 `ANDROID_HOME` 或未跟踪的 `local.properties`。

```powershell
# 在 android/ 下执行；JAVA_HOME 指向 JDK 17。
.\gradlew.bat :demo:assembleDebug :demo:assembleDebugAndroidTest :micula:assembleRelease
```

构建结果：

- `demo/build/outputs/apk/debug/demo-debug.apk`
- `micula/build/outputs/aar/micula-release.aar`
- `demo/build/outputs/apk/androidTest/debug/demo-debug-androidTest.apk`

原生库静态链接 libc++，按 16KB 页大小对齐。首次构建需要下载 Gradle/Maven 构建依赖，运行 APK 不需要网络权限或额外安装组件。

## 集成验证

测试使用系统 Instrumentation，无 AndroidX/JUnit 运行依赖：

```powershell
adb install -r demo/build/outputs/apk/debug/demo-debug.apk
adb install -r demo/build/outputs/apk/androidTest/debug/demo-debug-androidTest.apk
adb shell am instrument -w dev.micula.demo.test/dev.micula.demo.SmokeInstrumentation
```

0.1 的测试经过真实触摸分发验证开关回调、禁用控件、滑块提交、原生输入框、旧句柄失效和重复关闭。0.2 增补了焦点清理、导航/页脚选择、输入内容保留和导航旧句柄检查；0.4 增补了把手的零位移 MOVE、轻微抖动、部分和完整拖动，以及两个起始状态下的回调次数检查；0.5 增补字体/矢量图标左右对齐检查及笔/鼠标悬停、按下、离开时的像素反馈和回调检查。这些补充用例在早期仅构建，0.7 已执行整套回归。

0.7 已在 MuMu Android 12 横屏运行上述 SmokeInstrumentation 全套用例；测试中的 PointerCoords 改为显式 `this.x/this.y`，避免 Kotlin 外层变量遮蔽造成事件误发到原点。另有 C++ 页面专用测试：

```powershell
.\gradlew.bat :demo:assembleDebug :demo:assembleDebugAndroidTest `
  -Pmicula.testRunner=dev.micula.demo.CppApplicationInstrumentation
adb install -r demo/build/outputs/apk/debug/demo-debug.apk
adb install -r demo/build/outputs/apk/androidTest/debug/demo-debug-androidTest.apk
adb shell am instrument -w dev.micula.demo.test/dev.micula.demo.CppApplicationInstrumentation
```

它验证 2000 行样式、中英文/emoji 选区、生命周期和内容替换。AlasViewer 的独立测试进一步检查原 LogView 的裁剪保位、跟随及设置保存。Instrumentation 的成功结果为 `INSTRUMENTATION_CODE: -1`（Activity.RESULT_OK），仍不能替代真实服务和完整设备兼容性验收。

弹层专项回归使用测试专属 C++ 工厂，不进入默认示例或 release AAR：

```powershell
$layerTests = (Resolve-Path demo/src/androidTest/native).Path
.\gradlew.bat :demo:assembleDebug :demo:assembleDebugAndroidTest `
  "-Pmicula.applicationDir=$layerTests" `
  '-Pmicula.testRunner=dev.micula.demo.LayerInstrumentation'
adb install -r demo/build/outputs/apk/debug/demo-debug.apk
adb install -r demo/build/outputs/apk/androidTest/debug/demo-debug-androidTest.apk
adb shell am instrument -w dev.micula.demo.test/dev.micula.demo.LayerInstrumentation
```

在 `android` 目录运行上述命令。该测试不强制补帧，检查空揭示区域的动画推进、展开前的背景点击保护、关闭后的移除，并检查 Android 表单层的可选空白点击清焦点。恢复默认构建时省略这两个属性。

2026-12-08 合并验证使用 Android Studio Emulator、API 36 x86_64、1280×720 横屏，三套回归均通过。开关阈值用例在 View 边界精确投递坐标，避免系统输入重采样将 3px 移动外推至阈值之外；普通点击仍经系统输入分发。此次没有重新验证 Android 12 真机或 Windows 实体快捷键。
