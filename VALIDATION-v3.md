# 第三阶段验收

在隔离的 Debian 13 x86_64 环境使用 Qt 6.8.2 Release 构建。使用同一份已固定的 Kos.Ui。程序通过真实入口运行。截图来自 --demo 合成数据，Qt Quick 使用 Mesa llvmpipe、OpenGL 和无屏 EGL。窗口尺寸 1100 × 720。未使用 KWin，未测试实体 GPU、物理显示器或长期桌面负载。

## 操作与保护

CTest 的 core、inspector、window、decorations、actions 均通过。窗口测试实际点击列表、工具栏、过滤、弹窗、取消、普通与强制确认，检查模态快捷键、800 × 428 最小尺寸和演示列表持久移除。另测英语、左侧按钮和 OpenGL 下的演示操作。右侧为默认值。窗口装饰接管使用协议测试替身。

进程测试验证详情关闭时不读取额外字段、自身保护、UID 验证和错误启动时间拒绝。仅向测试自己启动的两个独立 /bin/sleep 子进程发送真实信号，分别收到 SIGTERM 与 SIGKILL。PID 1、非同身份、目标消失、无权限和缺少 pidfd 等情况会拒绝操作。未使用生产进程验证终止行为，也不收集真实进程名、路径或命令行用于报告。

## 固定规模测量

命令为 `nkmonitor --demo --benchmark=1000 --language=zh_CN --theme=light`，行数取 100、500、1000。第二阶段和第三阶段各测三轮，交替执行。稳态、自动重排、手动排序、过滤与清空依次重复 20、40、20、20 次。新增高流动场景每次替换 5% 身份并重排，共 20 次，用 0x4e4b0003 初始化确定性序列。每步检查表格没有整体重置，确认刷新期间未被替换的选中身份保留。生成合成样本不计入更新耗时。测试未启动上千个真实进程。

前七个时间项为各轮 p95 的中位数，单位 ms。界面线程 CPU 用 CLOCK_THREAD_CPUTIME_ID 单独记录。重排送帧等待 frameSwapped 信号，包含事件和绘制等待，不能解释为 GPU 时间。单次峰值取所有模型操作的最大值，RSS 峰值单位 MiB。仅第三阶段包含高流动场景。

| 行数 | 版本 | 稳态 | 重排 | 排序 | 搜索切换 | 高流动 | 搜索线程 CPU | 重排送帧 | 单次峰值 | RSS 峰值 |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 100 | 第二阶段 | 2.728 | 4.829 | 6.447 | 3.132 | — | — | 13.564 | 64.934 | 82.9 |
| 100 | 第三阶段 | 7.739 | 9.477 | 6.784 | 4.515 | 9.938 | 4.519 | 25.739 | 70.517 | 85.7 |
| 500 | 第二阶段 | 7.766 | 19.370 | 6.974 | 6.116 | — | — | 53.273 | 198.161 | 83.4 |
| 500 | 第三阶段 | 12.779 | 16.552 | 15.312 | 20.036 | 9.520 | 20.042 | 39.400 | 106.077 | 86.3 |
| 1000 | 第二阶段 | 2.395 | 11.240 | 7.903 | 11.377 | — | — | 19.536 | 87.470 | 84.0 |
| 1000 | 第三阶段 | 5.447 | 8.247 | 9.472 | 7.730 | 11.820 | 7.735 | 16.917 | 97.206 | 87.0 |

在本机本轮测量中，1000 行搜索和重排的 p95 降低，100 和 500 行存在回退，额外的详情窗口也增加了一部分 RSS。保留全部轮次，避免把个别测试的改进外推至所有负载。后续仍需针对可见行绑定及高流动时的耗时波动进行优化。

## 本机实际采样与调度

`NKMONITOR_PROFILE=1 nkmonitor --page=cpu --interval=2 --language=zh_CN --measure=40` 预热 2.6 秒，CPU 时间按单个逻辑核计。后台读取和模型发布分别计时。进程数量由隔离环境中的实际可见进程决定。起止 RSS 来自 /proc/self/status，maxRSS 来自 getrusage，本机两种内核计数存在差异，后者小于本次观测的起止值，不能作为实际峰值上界。暂停和能见性检查用独立命令 `nkmonitor --check-scheduling`，前台设置 1 秒，最小化与隐藏设置 10 秒，各观察 10.5 秒。

```text
live interval=2s duration=40.001s samples=20 avg_rows=3.0 CPU_one_core=1.081% RSS_start=83072KiB RSS_end=83148KiB maxRSS=82672KiB scan_p95=5635us apply_p95=19819us
schedule foreground visibility=2 ms=1000 samples=2 published=2 paints=2 history=3
schedule paused visibility=2 ms=1000 samples=0 published=0 paints=0 history=3
schedule minimized visibility=3 ms=10000 samples=1 published=0 paints=0 history=4
schedule restored visibility=2 ms=1000 samples=1 published=1 paints=2 history=5
schedule hidden visibility=0 ms=10000 samples=1 published=0 paints=0 history=5
schedule restored visibility=2 ms=1000 samples=1 published=1 paints=2 history=6
```

[完整数据](tests/bench-results-v3.json) 包含每轮各阶段的 p50、p95、峰值、RSS 及实时样本的汇总计时。
