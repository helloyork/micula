# Android 与 Linux 移植评估

结论：现有 Widget / View / Layout / Surface 抽象足以复用大量控件，Android 移植可行，并已完成一个可供 Kotlin 使用的实验版本。Direct2D 耦合需要从共享控件中移走，但无需替换 Windows 后端。Linux 的纯核心已构建验证，图形后端尚未实现。

## 复用边界

原有架构中，树结构、布局测量与排列、命中检测、卡片组合、动画轨道和控件事件大部分独立于窗口系统。主要耦合集中在：

1. 公开参数中的 D2D / DirectWrite 类型，以及控件直接操作 `Painter::rt` 的部分。
2. `window.h` 同时负责 Win32 窗口、消息循环、计时器、DirectComposition、绘制、控件树辅助操作和 UIA。
3. DirectWrite 字体测量与文本格式；Windows 注册表主题、系统滚动/动画设置、Segoe 私用区图标。
4. TextBox 的文本布局、选择/光标、IME、剪贴板和可访问性，以及菜单/提示/弹出窗口的 Win32 宿主。

这次增加 `platform.h` 的值类型和字体描述，抽出跨宿主树逻辑与 Layer 实现，并让共享控件通过 Painter 的图元、变换和裁剪方法绘制。Windows 继续使用 Direct2D / DirectWrite / DirectComposition；Android 实现相同操作，再交给系统 Canvas 和文本 API。

## 接口兼容策略

Windows 上的 `RectF`、`PointF`、`SizeF`、`ColorF`、`TextFormat`、`KeyCode` 是原 SDK 类型的别名；现有覆盖函数签名保持相同。原有 `Painter::rt` 等字段仍在 Windows 提供。用户已经添加的 `App::Step`、`WantsFrame`、`WaitFrame`、`Finish` 也保留。

普通 C++ 控件构造函数、属性、布局和事件继续复用。跨平台自定义控件应使用中立类型与 Painter 方法；直接操作 `ID2D1RenderTarget`、`IDWriteTextLayout`、COM、HWND 的代码仍需改写或限定在 Windows。不能把原有 Win32 `Window::Create` / `App::Run` 原样搬到 Activity：Android 的消息循环、View 生命周期与窗口由系统管理。

Kotlin API 是额外的惯用封装，包含 `MiculaView`、构建 DSL、可修改的控件句柄和普通 lambda 回调。JNI 与原生资源管理封装在 AAR 内。它使用同一套 C++ 控件，并非在 Kotlin 重新实现一套外观相同的控件。

0.7 增加已有 C++ 应用的页面工厂、生命周期和后台投递宿主。相邻 AlasViewer 已产出横屏 Android 原型，具体范围与统一构建入口见 [AlasViewer 移植记录](alasviewer-port.md)。

## 当前范围

| 能力 | Windows | Android 首版 | Linux |
| --- | --- | --- | --- |
| 值类型、配色、动画、布局协议 | 原实现保留 | 共享 | GCC 构建与核心测试通过 |
| Widget 树、Stack/Row、卡片组、展开卡片、滚动 | 原实现保留 | 共享实现，示例验证 | 没有图形宿主 |
| Button / Toggle / CheckBox / Slider / Progress | 原实现保留 | Kotlin API，交互验证 | 未实现 GUI |
| Label / Heading / PageTitle / Segmented / DropDown | 原实现保留 | Kotlin API，示例验证 | 未实现 GUI |
| 字体测量、中文、emoji、换行 | DirectWrite | 系统文本 API，JNI 正确转换 UTF-16/UTF-32 | 尚需文本后端 |
| 文本编辑 | 完整 C++ TextBox | Kotlin 单行框；C++ TextBox 多行 Run、选区/复制/滚动、基本输入与提交子集 | 未实现 |
| NavigationView / SideNav | 原实现保留 | Kotlin API、独立滚动页面、页脚、选中与展开状态；0.2 待平板回归 | 未实现 GUI |
| Dialog 等其他共享头 | 原实现保留 | 可编译，未提供完整 Kotlin API 或交互验收 | 未实现 GUI |
| Menu / Popup / Tip、桌面窗口、Mica | 原实现保留 | 未移植，聚合头排除 Windows 专属头 | 未实现 |
| 快捷键录入、KeyCombination、全局热键 | 支持录入与系统注册 | 未移植，直接包含专属头会明确报错 | 未实现 |
| 图标 | 系统 Segoe 字体 | 默认使用常用图标矢量子集；支持每 View 指定图标字体，本机 debug 示例临时加载 Segoe Fluent Icons | 未实现 |
| 无障碍 | 原有 UIA | 基础虚拟节点和点击；EditText 使用原生能力，TalkBack 尚未完整验证 | 未实现 |

Android 的全局 `HasFluentIcons()` 返回 false，不反映每个 View 的字体配置。`MiculaView.setIconFont(file)` 可加载应用提供的图标字体，加载失败时抛出异常；普通自定义文本文件字体加载失败时目前回退系统字体。仓库、默认 APK、库 AAR 和 release 示例均不包含 Microsoft 字体。构建者可通过 `-Pmicula.iconFont=<本地文件路径>` 明确提供 debug 试用字体，使用与分发权限自行确认；详见 [字体构建说明](../android/README.md#可选图标字体与本地试用)。Android 配色/动画读取是宿主初始化时的适配，动态取色、系统动画比例实时变化、完整硬件键盘/鼠标、复杂多指交互仍未完成；0.5 已接入笔和鼠标悬停。不要把此次构建成功理解为桌面功能完全对等。

## 平板与 Kotlin

示例位于 `android/demo`，主界面使用 Kotlin，关于页可进入共享 C++ 页面样例。0.2 参照原库 settings 示例，使用 NavigationView 组织常规、计划、文件夹和关于页面，控件主要放在卡片中。宽屏默认展开导航，窄屏使用可展开的图标栏，页面分别滚动；允许横竖屏和 Activity 重建，保存业务状态。窄屏的长控件改放在卡片文字下方，避免挤压 Segmented 和输入框。

用户已反馈 0.1 常用控件在平板上行为正常。0.2 增加导航和宿主输入法隐藏请求，完成构建和静态检查，按用户要求没有在本机运行新增交互测试；新行为仍需平板回归。

0.3 移除 Android 首版额外加大的尺寸：controlH 48→32、cardH 80→64、导航行 48→36、收起侧栏 56→48，输入框不再额外加 12dp，默认列间距 12→4，页面不再额外增加上下各 16dp。示例展开侧栏 248→184，与原 settings 示例一致。布局按 dp 到像素转换一次，文字仍遵循系统字体缩放，多行卡片按内容增高。新增可选图标字体接口和本机 debug 临时字体；本轮仅构建和静态检查，等待平板试用。

0.4 示例让系统栏与窗口底色融合，保留状态栏、通知、时间和电量，按主题切换系统图标颜色，并保留内容安全内边距。同时修复共享开关将任意 MOVE 当作拖动、吞掉把手短点击的问题。Windows 无窗口回归在修复前复现、修复后通过，覆盖鼠标/触屏/笔的输入分发；Android 增补用例仅编译，未运行模拟器或真实触屏验证。

0.5 修复 Android 将已定位图标再次居中、使导航开关图标偏右的问题；接入笔/鼠标悬停，复用共享的 hover 标记和指针移动分发，并清理离开/失焦后的状态。共享 SideNav 的按下高亮不再以悬停为前提，Windows 触屏也一并修复。Windows 无窗口测试复现旧问题并验证修复；Android 像素与输入回归新增用例仅编译，真实设备显示仍待试用。

用户已确认 0.5 的手写笔悬停和导航按钮位置正常，鼠标悬停未实测。0.6 接入 Android 纵向指针滚轮，按命中控件向父容器传递；0.6.1 已完整撤回对下拉框滚轮动作的改动，所有平台沿用 Windows 原实现：滚轮切换选项，Shift + 滚轮只滚动列表。Android 宿主只读取并转发事件与 Shift 状态，不改变控件策略。逐项选择、边界和禁用行为通过 Windows 无窗口回归。新增含 40 张卡片和 80 项下拉框的“滚动测试”页。Android 事件分发新增用例仅编译，未运行模拟器。页面拖动、惯性、滚动条、滚轮和滚动后点击位置等待设备试用。

Android 渲染采用系统 Canvas，跟随 View 的硬件加速能力。当前 JNI 会逐项传递绘图操作和文本测量；适合先验证设置页、工具界面。大量列表、复杂文本、大规模动画的吞吐与分配开销还需要实际测量，再决定是否增加命令缓冲、缓存或按需布局。当前没有实现虚拟化列表。

0.6.2 仅补齐 Android 下拉弹层的按住高亮：hover 或 pressed 均可显示所在行，转入滚动或取消时随捕获清理。Windows 分支保持原绘制，选择与滚轮动作没有变化。Android 新增按住/取消像素检查仅编译，设备效果待回归。

接入方式、构建与生命周期说明见 [Android README](../android/README.md)。

## 后续视觉计划（尚未实现）

### 主题切换过渡

当前 Windows 路径是 `Window::ReloadTheme` → `Surface::ReloadTheme`（立即替换 Palette）和 `ApplyThemeToFrame`（更新 DWM 深色与背景材质属性）。Mica 启用时 `Window::Backdrop()` 返回全透明，背景与其变化由系统合成；库中没有整套 Palette 的时间插值。Android 则立即替换 Palette，并立即更新 View 背景、原生输入框和系统栏，最后绘制不透明 `windowBg`。因此 Windows 的可见背景过渡不能靠搬运现有 Palette 更新语句获得。将可见过渡归因于 DWM 背景是源码推断，本轮未做 Windows 逐帧录屏验证。

Android 后续可在宿主层增加约 200–300ms 的主题过渡，协调背景、控件配色、EditText 和系统栏；再次切换时从当前呈现颜色接续，关闭系统动画时直接到终点。含透明度的配色应按预乘透明度混合，避免中途发白。保留现有主题 API，Windows 的原切换路径保持原样。此项需与背景材质方案协调，但不必等待材质才能实现。

### Android 上的 Mica 近似材质

本轮只列计划，不添加渲染实现。优先验证预烘焙背景方案：以应用自带或应用提供的背景图为输入，低分辨率模糊并缓存，再叠加明暗主题的色调、亮度和细噪声；背景统一绘制，卡片和页面继续使用现有半透明层级。Mica 的目标是受背景图与主题影响的稳定底材，而非实时透出其他窗口。

原型通过后，再评估用 Android 系统图形 API 重写可调的材质合成。需要覆盖横竖屏/尺寸变化、主题过渡、失焦降级、缓存内存和 GPU/耗电成本，保持 Android 12 兼容，不引入 Qt。预烘焙仅作为视觉近似，不承诺与 Windows DWM 像素一致；不要为了模拟材质而改变控件交互。验收包括平板上的层次感、主题切换连续性、文字对比和 FPS。

## Linux 的可行性与后续工作

已在 WSL Ubuntu 上安装 GCC、CMake、Ninja 并运行核心测试。`micula::core` / `<micula/core.h>` 可使用值类型、配色、动画和布局协议；这不是 Linux 可运行的控件窗口。非 Windows/Android 包含 GUI 宿主头时会明确报错。

下一步需要实现窗口与输入宿主、Painter、字体测量/排版、剪贴板、IME 和无障碍。已经抽出的树逻辑和此次 Android 控件改动能够复用，Android Canvas 本身则不能成为 Linux 后端。

在不引入 Qt 等 GUI 框架的约束下，可以做 Wayland / X11 宿主，但字体发现、字形栅格化和复杂文字塑形仍需处理。通常应使用发行版提供的 Fontconfig / FreeType / HarfBuzz 等基础库；若连这些系统基础库也不允许依赖，中文字体回退、双向文字与复杂脚本的实现成本会显著增加。当前未选择或引入 Linux 图形依赖，优先把 Android 的 Kotlin 和平板路径做成可用原型。

## 已执行的验证

- 0.7 / MuMu Android 12、1920×1080 横屏：完整 Kotlin 交互回归、C++ 页面生命周期/样式/emoji，以及原 AlasViewer LogView 的 2000 行选择复制/滚轮、裁剪保位、底部跟随、设置过滤提交落盘均通过。
- Windows：四个示例构建，核心/投递/开关/指针 4 项 CTest 通过；AlasViewer 的 Windows exe 与 Android APK 由 `build.ps1 -Platform All` 同时产出。真实 ALAS 服务与 Scrcpy 未做业务联调。
- MSVC：四个现有 Windows 示例构建，核心测试，以及 cards 的无窗口行为检查。
- WSL / GCC：`micula::core` 构建与 CTest。
- Android：ARM64、x86_64 APK/AAR 构建；API 36 x86_64 模拟器测试真实触摸回调、禁用状态、滑块提交、原生文本输入、旧节点和销毁生命周期。
- 模拟器人工检查：宽屏双栏、窄屏单栏滚动、主题、下拉层覆盖输入框、软键盘和旋转状态恢复。

ARM64 真平板、其他 Android 版本、TalkBack、长时间运行与复杂嵌套弹层尚未完整验收。
