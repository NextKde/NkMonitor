# NkMonitor

适用于 KDE/Linux 的原生活动监视器，基于 Qt 6、C++20、QML 和 NextKde 的 Kos.Ui。默认每 2 秒刷新，可调整为 1 或 5 秒。以普通用户直接读取宿主机的 `/proc` 和 `/sys`，无需 Flatpak、后台服务、主机助手或 root 权限。进程列表受当前用户权限和命名空间限制，读取不到的数值显示“—”。

**[下载原生版和校验和](https://github.com/NextKde/NkMonitor/releases/tag/v0.2.0)** · [安装与升级说明](packaging/releases/v0.2.0.md) · [旧版 Flatpak](packaging/flatpak/README.md)

| 系统 | x86_64 | aarch64 |
|---|---|---|
| Arch Linux / Arch Linux ARM | `.pkg.tar.zst`、PKGBUILD | `.pkg.tar.xz`、PKGBUILD |
| Debian 13 | `.deb` amd64 | `.deb` arm64 |
| Ubuntu 26.04 | `.deb` amd64 | `.deb` arm64 |
| Fedora 44 | `.rpm` x86_64 | `.rpm` aarch64 |

市场版使用 `native-release.json` 和每种架构独立的预编译 `.tar`。安装前，设置检查已有的 glibc、Qt 6、QML 和桌面插件。没有编译步骤，缺少依赖会保留原版并提示失败。需要兼容的 Settings 正式版与独立批准的签名目录。详情见[预编译包与上架验收](packaging/native/Market.md)。

同一应用 ID 继续使用 `org.nextkde.NkMonitor`。如果同时保留旧版，用终端运行 `nkmonitor` 可以明确启动原生版。原有 Flatpak 与设置中的已签应用目录不会随 GitHub 发行自动切换。演示模式仅使用虚构数据。

**English.** NkMonitor is a native Linux activity monitor built with Qt Quick and Kos.Ui. It reads local process and device counters every two seconds by default. Run it as a normal user. No helper or privileged service is required. The kernel controls which processes and counters are visible. Process actions require a confirmed, identity-checked Linux pidfd. See [native installation](packaging/releases/v0.2.0.md) or build from a recursive checkout. [Precompiled Settings bundles](packaging/native/Market.md) require a compatible client and a separately approved catalog entry.

## 构建与运行

发行版的专用源码归档内含 Kos.Ui、Kos.Icons、预编译着色器和相应的许可证，可离线构建。从 Git 获取源码时使用 `git clone --recurse-submodules https://github.com/NextKde/NkMonitor.git`。如未初始化子模块，先运行 `./scripts/fetch-ui.sh` 获取 `KOS_UI_REVISION` 指定的精确版本。也可以传入 `-DKOS_UI_SOURCE_DIR=/path/to/nextkdeAppDemo`。

需要 CMake 3.21 以上、C++20 编译器、Qt 6.8 及其 Core、Gui、Concurrent、Qml、Quick、QuickControls2 与 Test 组件。安装 Qt Quick Layouts、Effects、Shapes、Dialogs、Window、Templates、QtQml Models 和 WorkerScript 等 QML 运行时模块。KDE 桌面上建议安装 Qt 的 Wayland 平台插件。测试可通过 `-DBUILD_TESTING=OFF` 关闭。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DQT_QML_NO_CACHEGEN=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DQT_QML_NO_CACHEGEN=ON -DBUILD_TESTING=OFF
cmake --build build-release --parallel 4
cmake --install build-release --prefix "$HOME/.local"
"$HOME/.local/bin/nkmonitor"
./build/nkmonitor --language=zh_CN --theme=light --page=memory --interval=2
```

语言支持 `system`、`zh_CN`、`en`，主题支持 `system`、`light`、`dark`。在更多菜单里可切换语言和明暗、选择只看自己的进程、暂停及切换 1、2 或 5 秒刷新间隔。默认 2 秒，最小化或隐藏时降至 10 秒，后台只维护测量基线，不更新表格和曲线。暂停会停止自动采样，手动刷新或切换页面仍能获取一次新快照。可以通过 `--reduce-transparency` 显式关闭透明效果。

窗口按钮默认在右侧，沿用 NkMail 的最大化或还原、最小化、关闭顺序。可在启动时传入 `--controls=left` 使用左侧布局，或传入 `--controls=right` 明确指定右侧。默认使用 Kos.Ui 自绘控件。安装支持协作控制的 `Kos.SurfaceShape 1.0` 时，程序只创建一个 WindowControlSlot，把共享控件的实际 buttonLayout 和目标控件交给适配器。适配器映射表面逻辑坐标并负责协议协商。只有 supported 和 active 都为真时，客户端才停止绘制与响应按钮。协议未确认或服务消失时自动回退。应用不改动任何桌面设置。

点击列名排序，再点一次反向。用 Ctrl+F 搜索名称、用户或 PID，用 Esc 清空。按 Ctrl+Tab 切换分页。双击一行、点击信息按钮或按 Ctrl+I 打开进程详情，查看名称、PID、用户、状态、启动时间、线程数、CPU 占用与累计时间、RSS、读写字节及可读的程序路径。原生版仅在面板打开时额外读取目标数据。只读模式显示当前样本已有字段，不收集命令行或环境变量。无法读取的数值显示“—”。

## 退出与强制退出

- 原生模式下，先选进程，点工具栏的停止按钮，或从详情选择“退出进程…”。蓝色默认按钮是取消。确认退出会向目标发送 SIGTERM。强制退出需另行进入警告页面并确认 SIGKILL，可能丢失未保存的工作。成功发送请求不代表进程已经结束。
- 只允许普通同身份用户操作，保护 PID 1 和本程序。使用 procfs 目录和 Linux pidfd 绑定目标，申请与发送前核对启动时刻、进程名、线程组、存活状态和四个 UID。权限不足或平台不支持 pidfd 时会禁用退出。没有数字 PID 发送、自动升级、特权服务或重试。
- 开启“仅显示我的进程”后，会验证内核状态中的有效 UID，身份不能核实的条目不显示。这个过滤器只影响列表，不改变系统总量。演示模式只会从内存里的示例列表中移除条目，重启后恢复。网络页显示接口，不能作为退出目标。

## 数据与边界

- CPU 页使用 `/proc/stat` 差值。用户包括 nice，系统包括中断及 steal，空闲包括 I/O 等待。单个进程 100% 代表占用一个逻辑核。第一次采样、计数器回退或进程刚出现时，没有有效差值的列显示“—”。CPU 时间是累计用户态与内核态时间。
- 内存页的进程内存是 RSS，共享内存来自 `statm` 的近似值，不能把共享页直接相加。总已用量取 MemTotal 减 MemAvailable。缓存取 Cached 加 SReclaimable 减 Shmem。交换空间取 SwapTotal 减 SwapFree。除总量外，底部还提供匿名内存、内核 Slab 和共享内存等独立指标，它们不构成互斥分区。
- 内存压力图读取 `/proc/pressure/memory` 中的 some avg10，即过去 10 秒内至少有任务因内存而停顿的时间比例。没有 PSI 时显示“—”。5% 和 20% 是此原型的提示色阈值，不是内核的告警规则。CPU 图采用 0 到 100% 标度，压力与吞吐量图自适应缩放。
- 磁盘页上方的进程表基于 `/proc/<pid>/io` 的 read_bytes、write_bytes，表示进程触发的底层读写字节计数。无权限的进程保留一行并显示“—”，标题给出可读取的进程数量。只看自己的进程和文本搜索只过滤表格。缓存、回写和进程退出都会影响进程累计值，不能通过加总各进程估计整盘吞吐。
- 磁盘页底部的曲线和统计来自单个整盘的 `/proc/diskstats`。完成的读写请求按次数显示，扇区数按 Linux 规定乘 512 转成字节。排除分区、回环块设备和常见堆叠设备。优先检查 sysfs 的整盘与从设备标识，缺少 sysfs 时仅识别常见整盘名称。单盘指标不合计多个层级。
- 网络页只列当前网络命名空间中 `/proc/net/dev` 的接口。点击一行可切换图表，按接口分别显示收发包数、字节数和速率。单独显示 lo 回环流量。不读取 PID 的 net/dev，不推断应用流量。
- 点击底部图表标题选择设备。默认从非回环候选中选择累计字节最多的一项，只有 lo 时明确显示 lo。使用单调时钟计算差值，按二进制字节单位每秒和请求或包每秒标注。设备选择在刷新期间固定，更换数据源时清空之前的曲线。首次采样、计数回退、身份变化或数据缺失时相应速率显示“—”。系统未提供 diskseq 或 ifindex 时，无法完全辨识两次采样之间同名设备的快速替换。
- 能耗页保留每进程“—”。仅当 `/sys/class/powercap` 暴露可读的顶层 CPU package 计数器时，在底部按封装名称显示相邻 energy_uj 差值除以经过时间得到的平均瓦数。多封装机器只展示按名称排序的首个可读封装。计数下降或无权限时不猜测，绝不尝试提权。CPU 图只反映处理器负载。
- 采样运行在后台线程，同一时刻只允许一轮。依据 PID 与 starttime 保留选中身份，增量插入和删除行，排序时映射持久索引。QML 列表按显示位置复用委托，只有内容变化的可见行才需要重新格式化。UID 名称、图标分类和稳定标识复用。只读取当前页需要的 statm、io 或网卡数据。曲线固定最多 120 点。详情不会收集命令行或环境变量。
- 表格和底部统计是应用自己的数据视图。窗口控制、操作组、搜索、分段选择、弹层和详情框使用 Kos.Ui。共享 LiquidBackdrop 只取同一窗口的顶栏底层，排除按钮自身。软件回退无需桌面采样，未修改 KWin 设置。

## 合成预览和性能复验

```sh
./build/nkmonitor --demo --theme=dark --language=zh_CN --page=cpu --screenshot=cpu-dark.png
./build/nkmonitor --demo --theme=light --language=zh_CN --page=memory --screenshot=memory-light.png
./build/nkmonitor --demo --theme=light --language=zh_CN --page=disk --screenshot=disk-light.png
./build/nkmonitor --demo --theme=dark --language=zh_CN --page=network --screenshot=network-dark.png
./build/nkmonitor --demo --language=zh_CN --scene=details --theme=light --screenshot=details.png
./build/nkmonitor --demo --language=en --scene=force --theme=dark --screenshot=force.png
./build/nkmonitor --demo --check-actions
./build/nkmonitor --demo --self-test
./build/nkmonitor --demo --check-controls
./build/nkmonitor --demo --benchmark=1000 --theme=light --language=zh_CN
./build/nkmonitor --check-scheduling
./build/nkmonitor --page=cpu --interval=2 --measure=30
```

截图参数要求演示模式且目标文件尚不存在。`--check-actions`、`--self-test`、`--check-controls`、`--benchmark`、`--check-scheduling` 只在测试构建中启用。交互检查使用合成数据。窗口按钮检查使用测试替身模拟平台信号，在自己的演示窗口执行最大化、还原、最小化与关闭，不涉及其他窗口。调度检查通过实际窗口和只读系统采样验证暂停、隐藏、最小化与恢复，约需 30 秒。演示列表为固定的虚构工作站，和被测主机无关。`--measure` 拒绝演示模式，先预热 2.6 秒，再打印实际墙钟区间、样本数、平均行数、单核 CPU 时间占比、起止 RSS、峰值 RSS、采样和模型发布耗时。模型发布耗时不含后续场景绘制。

[第三阶段性能测量](VALIDATION-v3.md) 和 [第二阶段基线](VALIDATION.md) 记录了测量方式和限制。各版本的采样机与实际负载可能不同。运行时的 frameSwapped 等待时间不等于 GPU 时间。

## 后续优先级

1. 在真实 KDE Wayland 高分辨率桌面及不同进程规模上复核常驻开销、长时稳定性、最小化和快速进程流失。
2. 在不同存储栈、物理接口、非回环网络与具备权限的 RAPL 机器上核对内核计数以及实际设备切换。
3. 继续优化软绘制环境中的界面线程峰值，并扩大各发行版的原生兼容性验证。

## 参考与许可

[Apple CPU 指南](https://support.apple.com/en-asia/guide/activity-monitor/actmntr43452/10.14/mac/27)、[进程指南](https://support.apple.com/guide/activity-monitor/view-information-about-processes-actmntr1001/mac)、[第三方 CPU 实机图](https://en.wadadigitallab.com/blog/mac-cpu-shiyouritsu-kakunin)、[第三方内存实机图](https://en.wadadigitallab.com/blog/mac-omoi-memory-kakunin)。第三方版本标签由文章作者提供。未打包第三方参考图片。应用采用 GPL-3.0-only 许可，详见 [LICENSE](LICENSE) 和 [NOTICE.md](NOTICE.md)。界面组件来自 [NextKde/nextkdeAppDemo](https://github.com/NextKde/nextkdeAppDemo/tree/c424bcdce73f91fb93564dd30458f2e75f5ca000)。随附依赖的 GPLv3 与图标 MIT 说明见其 LICENSE、NOTICE.md、shared/Icons/LICENSE.Framework7 和 provenance.json。
