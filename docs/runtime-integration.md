# Micula 与 SCL2 运行时的接合

本轮增加页面宿主和投递接口，没有引入 SCL2Ext 或 EventSubsystem 的强制依赖。

| 层 | 所有权 |
| --- | --- |
| Micula 页面 | Widget、布局、绘制、控件状态，只在 UI 线程修改 |
| 平台宿主 | Windows 窗口/Android View、唤醒、帧调度、生命周期、系统文本服务 |
| SCL2 与应用服务 | 网络、配置、协议、日志、工作任务，不直接操作 Widget |
| 可选 EventSubsystem 适配器 | 就绪通知与结果投递、任务取消、服务生命周期 |

共享页面不应依赖 Kotlin Activity 或 HWND。Android `Environment` 注入 files/cache/resource 目录和 locale；Scrcpy、窗口捕获等平台功能留在独立后端。

## 投递与循环

工作任务持有 `DispatchQueue::Destination()` 返回的弱目标，通过 `micula::Post(target, fn)` 投递。宿主安装线程安全的唤醒函数，UI 线程调用 `Drain()`；任务不会在投递线程执行。Drain 中新增任务留到下一次，关闭或 Reset 后旧目标失效。弱目标不能替代业务任务取消，也不能保证 lambda 捕获的其他对象安全。

Android 已用弱 JNI View 引用与 `postInvalidate()` 接通唤醒，在下一帧处理任务。Windows 现有 `micula::Post(Window*, ...)` 保持原实现。后续 EventSubsystem 可以通过适配器接入此边界；不要在 Android UI 线程运行阻塞的业务循环或等待网络。

Windows 外部循环可使用已有 `App::Step` / `WantsFrame` / `WaitFrame` / `Finish`。仍需验证窗口消息与业务 I/O 等待如何共同唤醒；两边都能单步并不代表已有统一事件循环。

## 分步整合

先共享页面、配置和协议源文件，稳定目录注入与取消约定，再接入 EventSubsystem 的就绪通知、定时器和投递。目前 SCL2 调用按实际接口使用 `readable()`；以后改回 `readyRead()` 时跟随调整协议边界即可。

SCL2Ext 的可选扩展无需成为所有 UI 的基础依赖。资源打包工具生成共有格式时，宜作为宿主机工具运行，再将输出打入 APK；本轮 AlasViewer 只复制语言文件，未调用此工具。Windows 和 Android 使用各自构建目录及工具链，由同一脚本调度即可统一开发入口。
