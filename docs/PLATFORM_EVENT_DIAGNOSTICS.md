# 平台事件耗时诊断

引擎可分别记录普通帧的窗口事件处理与待处理呈现变更。两个子区间对应既有调用，不改变窗口、暂停、提交或呈现策略。此功能用于定位长停留属于哪一段，不能单凭耗时归因到驱动、DWM、GPU 或某条窗口消息。

```cpp
leisure::EngineConfig config;
config.enable_performance_stats = true;
// Optional: emit completed platform calls taking at least 50 milliseconds.
config.platform_event_diagnostic_threshold_ms = 50.0;
```

`platform_event_diagnostic_threshold_ms` 默认是0；零、负值、NaN和无穷均关闭新增日志。有限正值开启阈值筛选。独立调用的序号在启用诊断时递增，属于Engine实例，不是帧编号、成功Present或GPU完成序号。日志通过运行时info等级筛选；即使Release裁去一般LOG_INFO宏，这条可选记录仍存在。关闭日志不等于关闭既有PerformanceStats，也不等于新增统计零成本。

普通完成帧的PerformanceStats包含：

- `platform.window_update`：`IWindow::Update()`调用经过时间。
- `platform.presentation_changes`：`ApplyPendingPresentationChanges()`调用经过时间。

二者使用`engine.platform`分类，先保存在本次FrameRunContext，再在BeginFrameStats清理之后发布。若窗口失败或帧暂停，没有正常完成帧快照；不能把上一次快照当作这一段的当前统计。两个区间之间的状态查询、暂停判断以及诊断日志本身不在子区间里，因此两者之和不等于完整PlatformEvents。

阈值日志的source为`window_update.normal`、`window_update.hidden`或`presentation_changes`。隐藏窗口仍仅处理事件和Application::OnSuspendedTick，诊断不增加GPU帧，也不请求显示器点亮。

每条长事件保留`event_id`、`elapsed_ms`、`utc_begin_unix_ms`、`utc_end_unix_ms`、`success`及`threshold_ms`。UTC用于和外部观察器对照；耗时来自单调时钟，即使系统时间回拨也不以UTC相减。日志在调用完成后生成；异常仍沿原路径传播，不伪造成功或完成记录。阈值为包含端点的比较。

既有`cpu_frame_time_ms`仍从FrameTiming之后计时，不能用它排除之前的PlatformEvents长停留。`raw_frame_time_ms`描述帧间经过时间，scope记录描述当前执行区间，两者不是自动一一对应的根因证据。耗时也不等于线程实际忙碌时间；抢占、OS等待及被调用内部子段需要进一步跟踪。

共享示例的显式`--perf-report`设置50ms阈值，普通示例保持默认值；游戏消费者可自行选择阈值。诊断不依赖某个RHI后端。Windows实际回归与其它平台能力应分别记录，编译成功不代替原生窗口验证。
