# AlasViewer 的 Android 移植路线

已将相邻 `D:/Dev/Cpp/AlasViewer` 的 C++ 页面、配置和 ALAS 客户端接入 Android，Activity 只负责资源、生命周期、系统栏和 FPS。Windows 与 Android 共用业务源文件；Windows 既有交互保持原实现，Scrcpy 首轮不启用。

## 当前实现（0.7）

- `MiculaView.setApplication` 挂载通过 `RegisterApplication` 注册的 C++ 页面工厂；工厂与 JNI 宿主链接在同一个 `.so`。
- `DispatchQueue` 提供弱投递目标和宿主唤醒；UI 帧开始时处理任务，替换内容/关闭后拒绝旧目标，后台任务不直接操作 Widget。
- Android C++ TextBox 已接入原生系统文本服务，支持只读多行颜色/粗体 Run、选区/复制/内部滚动，以及基本输入过滤、长度/行数限制和 `onChange` / `onCommit`。Windows TextBox 本体保持原样。
- AlasViewer 继续使用原 `LogView` 的行号保位和尾部跟随。颜色/粗体仍来自网页 HTML/CSS，经原解析器 → AlasLogRun → SetRuns 传递，没有增加本地语法着色器。2000 行样例是独立测试数据。
- 配置与日志位于应用私有 files 目录，语言文件从 assets 提取；网络使用当前 SCL2 的 `readable()`。Scrcpy 源文件不参与 Android 编译，入口禁用，相关设置仍保留在共享页面中。
- AlasViewer 为传感器横屏；Micula Kotlin 示例仍支持横竖屏。Activity 重建会重建会话，Pause 刷新配置但不停止已有网络监听，暂未引入后台服务。

0.1.2 的 Android HostView 使用与 Windows 无源画面相同的宽度填充、16:9 高度规则和卡片底色/描边，未实现 Scrcpy 的提示以灰字居中并允许换行。SCL2 客户端使用普通 socket/connect，没有指定物理网络或保护 socket 来绕过 VPN；Android 的 Tailscale VPNService 负责其系统路由。Tailscale 与 AlasViewer 需在同一 Android 用户/资料中，且未将 AlasViewer 排除出 VPN。此说明不等于已在平板上验证连接成功。

0.1.3 修复 Android 系统回退字体把 `═/─/━/框线角` 画成宽字符而撑坏 Rich 标题的问题：仅调整制表字符的显示格宽，同时将 CRLF 中 CR 的显示宽度归零，不删除原始字符/空格，不改变样式与 C++/UTF-16 索引。MuMu 实测普通字符 13px、回退横线 21px，修正后在仅容纳 80 列的视口验证标题不折行。只读多行框增加手指拖动后的系统 OverScroller 惯性及再次触摸停止，长按/笔/鼠标仍交给原生选择。设置页单独预留 12dp 底部空间，不调整 Windows 页面。

0.1.4 优化长日志页面的侧栏展开/收起：Android 动画使用系统帧回调，不在绘制后追加 16ms；UTF-16 索引按文本版本缓存，原生文本框避免重复布局和树索引。推动内容的导航动画中，未聚焦的只读日志沿用旧排版并随边框移动/裁剪，完成后恢复最终宽度和最新日志。换行位置在动画完成时更新一次；可编辑或已聚焦的文本框保持实时布局。日志样式整体替换，避免逐个修改 live Editable 导致多次重排。大批日志替换和最终排版仍可能有长帧，不承诺测试设备或平板的满刷新率。

0.1.5 撤销动画期间冻结文本和宽度的方案。Android LogView 默认 `wordWrap=false`，使用 WebUI 日志原有的定宽换行；视口宽度变化只改变可见范围，不生成新的视觉行，也不重建未变化的文本布局。原生控件仍跟随当前动画尺寸，选区不因宽度变化而移动；动画期间到达的新日志直接同步，不等待动画结束。普通 Android 多行 TextBox 仍默认自动折行，可用新增的 `SetWordWrap(false)` 单独禁用；Windows 保持原实现。

只调用系统 `setHorizontallyScrolling(true)` 仍不足以避免所有重复工作：Android 12 的 TextView 测量还会比较省略宽度，即使没有省略号。因此适配层在无折行、无省略号、无内容布局请求时直接接受当前视口尺寸，保留系统已生成的文本布局；内容、字体、样式和配置变化仍执行正常测量。参见 [AOSP TextView.onMeasure](https://github.com/aosp-mirror/platform_frameworks_base/blob/android-12.0.0_r1/core/java/android/widget/TextView.java)。这不等于新增日志无需排版，完整替换大量日志仍有成本。

另修复共享 WebSocket 客户端的首帧缓冲问题：HTTP 升级读取已带回首条 WebSocket 消息时，先处理缓冲再等网络。如果该消息是等待客户端回应的 eval，旧实现会双方互等。离线本机服务验证旧实现失败、修复后通过。这不代表已消除真实 ALAS 的全部启动耗时；自动寻找运行中实例和 PyWebIO 页面初始化仍会产生服务端消息流，当前不是轻量专用 API。

离线协议回归可在 AlasViewer 用 `-DALASVIEW_BUILD_TESTS=ON` 配置并构建 `alas-protocol-test`，测试标题 HTML/Run 保留与握手后无需新网络包即可消费首帧。

TextBox 仍是兼容子集：完整校验/拒绝反馈、清除按钮、路径框、任意字体 Run 和全部编辑快捷键尚未对等。完整 TalkBack、真实 ALAS 实例切换/启动停止、重连和长时间性能仍需实机联调，离线测试不能替代业务验收。

在 AlasViewer 根目录，配置 JDK 17 与 Android SDK 后运行：

```powershell
.\build.ps1 -Platform Android
.\build.ps1 -Platform All
```

`All` 调度独立的 Windows 与 Android 工具链，输出 `build/Debug/alasview.exe` 和 `build/android/AlasViewer-Android.apk`；当前 Android 入口产出本地 debug APK。包装模块暂位于 Micula `android/alasviewer`。

直接构建可在 Micula `android/` 执行：

```powershell
.\gradlew.bat :alasviewer:assembleDebug :alasviewer:lintDebug `
  -Pmicula.applicationDir=D:/Dev/Cpp/AlasViewer/android
```

NDK 从 SCL2 源码构建依赖并启用 PIC。Gradle 只请求 `micula_android`，不构建本应用未使用的宿主资源打包工具。SCL2 TOML 浮点解析增加 Android classic-locale 回退，以兼容 NDK 27 的 libc++；Windows 保留 `from_chars`。

设备回归直接使用原 LogView，测试工厂只在指定 `android/test` 源目录时链接，正常交付不含它：

```powershell
.\gradlew.bat :alasviewer:assembleDebug :alasviewer:assembleDebugAndroidTest `
  -Pmicula.applicationDir=D:/Dev/Cpp/AlasViewer/android/test
adb install -r alasviewer/build/outputs/apk/debug/alasviewer-debug.apk
adb install -r alasviewer/build/outputs/apk/androidTest/debug/alasviewer-debug-androidTest.apk
adb shell am instrument -w dev.micula.alasviewer.test/dev.micula.alasviewer.PortInstrumentation
```

检查 2000 行样式、选择复制、裁剪保位、尾部跟随和设置落盘；测试结束恢复原配置。交付时重新指定正常 `android/` 目录构建。

导航性能夹具独立于正式应用：2000 行彩色/粗体、中英文及 emoji 日志，分别检查宽度变化与 4Hz 更新时的连续侧栏动画。它检查同一文本的布局对象始终复用、真实控件宽度跟随当前动画、聚焦时选区保留，并在动画中注入日志验证当场显示；输出实际绘制间隔与 CPU 耗时（并非 GPU 呈现时间）。当前 MuMu 实例向 Android 报告 30Hz；不修改实例的帧率、分辨率或密度。

```powershell
.\gradlew.bat :alasviewer:assembleDebug :alasviewer:assembleDebugAndroidTest `
  -Pmicula.applicationDir=D:/Dev/Cpp/micula/android/alasviewer/src/androidTest/native `
  -Pmicula.testRunner=dev.micula.alasviewer.NavPerformanceInstrumentation
adb install -r alasviewer/build/outputs/apk/debug/alasviewer-debug.apk
adb install -r alasviewer/build/outputs/apk/androidTest/debug/alasviewer-debug-androidTest.apk
adb shell am instrument -w dev.micula.alasviewer.test/dev.micula.alasviewer.NavPerformanceInstrumentation
```

2026-11-21 的 0.1.4 MuMu Android 12 测试记录：移动阶段 CPU 中位数 1.03ms、P95 1.18ms；正常绘制间隔约 33.3ms，与该实例 30Hz 一致。包含整批日志更新/收尾重排的 CPU P95 为 108.67ms。该冻结方案已被 0.1.5 替换。

0.1.5 的新测试通过：87 次实际宽度变化复用原布局，包含聚焦/选区检查；动画期间新日志立即出现，2000 行及样式保留。无日志变更时 CPU 中位数 1.45ms、P95 1.88ms；4Hz 整批日志更新时 CPU P95 102.96ms，仍需后续增量更新优化。以上为 UI 线程耗时和绘制回调间隔，不能换算为 GPU 帧率上限或 1% low，亦非平板实测。

MuMu Android 12 的 1920×1080 横屏窗口已运行上述回归。Android 适配层增加文本版本检查，拒绝旧布局/选区回写；只读日志刷新抑制系统的延迟光标显露，并把“滚到底部”请求在最终排版后执行。原 Windows TextBox 与 LogView 行号算法未作这些改动。运行时接合说明见 [runtime-integration.md](runtime-integration.md)。

## 初期分析与后续对等工作

以下保留初期分析作为对等清单，已实现范围以上文为准。Kotlin `textField` 与新 C++ TextBox 入口不同，仍是原生单行框。原库 `RichText` 模式本身是未实现占位；AlasViewer 使用的是已经实现的 `Multiline + Run`。

AlasViewer 的 `logview.hpp` 继承 TextBox，实际依赖：

- 只读、多行、等宽字体，以及 `SetTextRaw`、`SetRuns` 的颜色与粗体范围。
- `caret`、`anchor`、`scrollY`、`LineH`、`MaxScrollY`、`ScrollTo`、`BarNumbers` 等状态或查询。
- 按日志稳定行号保留选区；替换整段文本或裁掉旧日志时不跳动；只有原来在底部时自动跟随尾部。
- 复制、选择和滚动；后端最多保留 2000 条日志，需检查整段排版与重建开销。

它还直接使用 DirectWrite 查询字体属性，使用 `D2D1::ColorF` 给 Run 赋色；`PageHeader` 的布局回调仍拼写 D2D 类型。这些需使用已有中立类型及补充字体描述查询，不能原样交给 NDK。Android 的 wchar_t 为 32 位，Java 文本和 Windows 字符索引则为 UTF-16；日志段与选区跨边界必须统一转换，尤其不能让 emoji 后的着色范围错位。

## 需要优先补齐的库能力

1. C++ 页面宿主：Android 能挂载任意共享 C++ View/Widget 树，沿用现有 Canvas 后端。当前 JNI Host 只认识 Kotlin DSL 创建的节点，尚无通用 C++ 页面工厂接口。Kotlin DSL 继续作为可选入口。
2. 生命周期与任务分发：提供应用级创建/暂停/恢复/销毁和 UI 线程投递。AlasViewer 多处使用 `micula::Post`，后台 WebSocket 监听需要安全唤醒空闲宿主；退出与 Activity 重建后不能执行指向已销毁页面的回调。网络会话是否跨旋转保留应有明确所有权。
3. TextBox 兼容后端：先实现只读 Multiline + Run、选择复制、内部滚动及日志跟随，再补可编辑单行框的 `onChange`、`onCommit` 等 AlasViewer 设置页所需协议。不能把多个 Label 拼起来当成等价日志框。可复用 Android 文本排版/编辑服务，但状态与公共接口须从 C++ 可控，且能支持 LogView 的派生与查询。
4. 应用环境：配置与日志使用应用可写目录，语言资源从 assets 提供或提取，不依赖可执行文件旁的路径。AndroidManifest 声明网络权限，处理后台暂停和恢复后的重连。

## AlasViewer 的改动边界

| 代码 | 预计处理 |
| --- | --- |
| `alashandler.cpp/.hpp` | WebSocket/JSON/日志协议主要复用；按实际 SharedCppLib2 NDK 构建配置验证依赖和字符串转换 |
| `logview.hpp` | 尽量保留行号、选区和跟随逻辑；去除 DirectWrite 专属字体查询与 D2D 颜色构造 |
| `ui.cpp/.hpp` | 把 C++ 页面/控制器从 Win32 Window 壳中分离；保留卡片、导航和业务回调；适配 Post 与退出生命周期 |
| `main.cpp` | Windows 保留 wWinMain/App；Android 用薄 Activity/JNI 入口挂载共享页面 |
| `settings.cpp` | 注入配置、日志、资源路径；首轮去掉启动 Scrcpy 的默认路径与依赖 |
| `schandler.*`、`hostview.hpp` | 平台功能开关隔离；首轮 Android 不编译、不链接、不初始化，不只是把页面藏起来 |
| `CMakeLists.txt` | 拆出共享 sources/业务目标；Windows executable 与 Android shared library 各自链接；资源、APK 交给 Android 包装工程 |

SharedCppLib2 已具备用户确认的 NDK 交叉编译条件；本次也观察到 process 源码存在 Unix/Android 分支。AlasViewer 直接使用的网络、日志、国际化、TOML 等目标仍应在同一 NDK/ABI/STL 配置下链接验证。静态库链接进 JNI `.so` 时还需位置无关代码；不能链接 Windows 已安装的 `.lib`。关闭 Scrcpy 后无需让桌面进程/窗口捕获路径阻塞首轮移植。

## 构建目标

可以维护同一源码集、同一依赖声明和逻辑目标名，按平台选择 `add_executable` 或 `add_library(SHARED)`，由薄 Android 工程调用 CMake，再由 Gradle 产出 APK。未来 Micula 可提供可复用 Android 宿主模板或构建辅助函数，让新应用只声明 C++ 页面工厂与共享源文件。

一次 CMake configure 的编译工具链对应一个目标平台。Windows 与 Android 不能在同一普通编译目标中混用工具链；要“一条命令同时得到 exe 和 APK”，应由顶层脚本/聚合目标调度两个独立构建目录，Android 内部再按 ABI 分开。目标是统一开发和构建入口，不是让一个二进制同时运行于两种系统。

## 分阶段验收

1. 在 Micula 示例中挂载一棵由 C++ 创建的页面树，支持工作线程 Post 和销毁后回调拒绝。
2. 复现 AlasViewer 日志：2000 行、颜色/粗体、中英文与 emoji、选择复制、底部跟随与裁剪保位；先验证只读路径，再完成设置输入。
3. 构建不含 Scrcpy 的 AlasViewer APK：连接 ALAS、选择实例、切换调度状态、实时彩色日志和设置持久化。
4. 用共用 sources 的 Windows 构建做行为回归，再封装一键 exe/APK 构建入口。

实时屏幕串流后续再做独立 Android 后端：桌面的 Scrcpy 子进程加 HWND 捕获无法直接移植；可以另行研究协议、Android 硬件解码和输入通道。它不应影响低带宽控制与日志查看。
