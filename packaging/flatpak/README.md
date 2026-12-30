# NkMonitor v0.1.0 旧版 Flatpak 与数据范围

本页仅适用于 [v0.1.0](https://github.com/NextKde/NkMonitor/releases/tag/v0.1.0)。当前默认提供[原生 Linux 版](../releases/v0.2.0.md)，无需助手。复现旧版时请检出 v0.1.0 并初始化子模块。

## 安装 Flatpak

在 x86_64 Linux 上安装 Flatpak 并配置 Flathub。运行时使用 KDE 6.11。下载同一版本的 SHA256SUMS 和应用包。可选的主机助手单独下载。

```sh
grep '  org.nextkde.NkMonitor-0.1.0-x86_64.flatpak$' SHA256SUMS | sha256sum -c -
flatpak --user install flathub org.kde.Platform//6.11
flatpak --user install --bundle org.nextkde.NkMonitor-0.1.0-x86_64.flatpak
flatpak run org.nextkde.NkMonitor
```

Flatpak 默认使用私有进程及网络命名空间。标题和提示条会标明“仅沙箱”。进程表不代表整台电脑。网络页可能只有回环接口，磁盘、CPU、内存等内核汇总值则可能包括沙箱外的活动。不可读取的值显示“—”。Flatpak 不能终止宿主或沙箱进程。若需受保护的操作，请使用原生版本。

## 可选的主机只读助手

要在 Flatpak 查看宿主可见的进程，请在同一登录会话的**主机终端**中手动启动助手。它只需要 Qt 6 Core，不需要安装主窗口，不提供指令执行、逐 PID 控制、文件读取接口或网络端口。不要以 root 运行。助手只提供当前用户能读取的进程和系统计数器，不提供环境变量、命令行或程序路径。

发布的 x86_64 助手面向 Ubuntu 24.04 与兼容的 Qt 6、glibc 环境。其他系统可通过下方源码命令单独构建，在构建目录运行相同的命令。

```sh
grep '  NkMonitor-reader-0.1.0-x86_64.tar.xz$' SHA256SUMS | sha256sum -c -
tar -xf NkMonitor-reader-0.1.0-x86_64.tar.xz
./NkMonitor-reader/nkmonitor-reader --serve
```

回到应用点“连接只读助手”，或使用 `flatpak run org.nextkde.NkMonitor --read-only-host`。关闭主机终端或按 Ctrl+C 停止共享。可加 `--idle-exit=60` 在没有请求时自动退出。助手不自启，不持久化快照。连接中断时列表清空，提示条标明未连接。自动刷新开启时每 10 秒重试，点击刷新立即重试。只有用户主动切换数据源才会返回沙箱进程。

```sh
cmake -S . -B build-reader -GNinja -DNKMONITOR_READER_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-reader --parallel 2
./build-reader/nkmonitor-reader --serve
```

## 最小权限与边界

- 清单仅增加 Wayland、回退 X11、IPC、DRI 与 Qt 环境配置。KDE 运行时可能附带只读 kdeglobals 和桌面外观 D-Bus 权限。没有网络共享、主目录挂载、host、host-root、任意宿主执行、特权服务或整条会话总线。
- 助手使用已有的 `$XDG_RUNTIME_DIR/app/org.nextkde.NkMonitor/reader-v1.sock`。目录限定为当前用户，双方使用 SO_PEERCRED 验证对端 UID。该用户及拥有同一运行目录访问权的程序可请求只读统计，因此只在需要时启动。六字节请求仅含版本、页面与 UID 核验标志。回复不超过 16 MiB、65,536 个进程和 4,096 个设备，数据超限时不显示截断的列表。没有后台轮询，收到请求才采样，频率上限为每秒五次。
- 参考 [Flatpak 沙箱说明](https://docs.flatpak.org/en/latest/introduction.html)、[权限文档](https://docs.flatpak.org/en/latest/sandbox-permissions.html)、[应用运行目录映射](https://github.com/flatpak/flatpak/blob/1.16.6/common/flatpak-context.c#L3323-L3340) 与 [D-Bus 权限风险](https://docs.flatpak.org/en/latest/libflatpak-api-reference.html)。[Resources](https://github.com/flathub/net.nokyan.Resources/blob/master/net.nokyan.Resources.json) 和 [Mission Center](https://github.com/flathub/io.missioncenter.MissionCenter/blob/master/io.missioncenter.MissionCenter.json) 的清单包含 org.freedesktop.Flatpak 通信权限。NkMonitor 没有申请此权限。

## 构建与验收

使用干净 Git 检出、已初始化的子模块以及同时安装 KDE Platform 和 SDK 6.11 的构建机。构建脚本固定应用、Kos.Ui 和窗口装饰协议模块的提交，记录运行时与 SDK 的 OSTree 版本，导出应用、Sources、完整主程序与对应 UI 源码、只读助手、构建清单、schema 2 的 flatpak-release.json 及 SHA256SUMS。应用包不安装助手。源码归档需要 Python 3.12 及以上进行发行验收。通过 libflatpak 比对安装尺寸、元数据及 OSTree 版本。

```sh
flatpak --user install flathub org.kde.Sdk//6.11 org.kde.Platform//6.11
python3 packaging/flatpak/build.py
# 仅在单独的、没有安装 NkMonitor 的临时测试用户里执行
dbus-run-session -- xvfb-run -a python3 packaging/flatpak/smoke.py
```

本地未推送的构建可直接用 `flatpak-builder --user --default-branch=stable --disable-rofiles-fuse build-flatpak packaging/flatpak/org.nextkde.NkMonitor.json`。发行脚本从已公开且干净的应用提交构建。验收会在全新测试用户中安装此包、验证命名空间和新旧数据源，最后只卸载刚刚安装的应用。真实桌面交互、窗口装饰接管和物理 GPU 性能仍需在对应设备验证。

当前主线仅保留手动触发的旧版兼容性测试，固定在 v0.1.0 的发布提交，不再自动发布 Flatpak。主线保留显式构建旧助手的选项 `-DNKMONITOR_READER_ONLY=ON`。常规构建与原生包不会安装助手。
