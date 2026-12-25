# Deskflow Peer

> 让两台电脑共享同一套键盘、鼠标和剪贴板——对称、加密、轻量，并且不需要 Electron。

[English README](README.en.md) · [Deskflow Peer 模式说明](PEER_MODE.md) · [致谢与第三方许可](ACKNOWLEDGEMENTS.md)

![Deskflow Peer 工作台](docs/assets/deskflow-peer-workbench.png)

<p align="center">
  <img src="docs/assets/peer-handoff.gif" alt="Deskflow Peer 屏幕边缘切换动画" width="760">
</p>

## 项目价值

Deskflow Peer 把两台电脑变成一套“软件 KVM”：你可以保留每台电脑自己的屏幕和应用，只用一套键鼠在两台设备之间移动；复制的文字、图片和文件也能在另一端直接粘贴。它针对跨 Windows/Linux 使用场景做了对称设计：任意一端都可以暂时接管，也可以一键收回本机控制。

它解决的是常见但容易被忽略的摩擦：双电脑办公时不必反复换键鼠、不必把文件发到云端、不必为了一段文字打开聊天软件，也不需要运行重量级桌面壳。控制面板是原生 HTML/CSS/JavaScript，由 Qt 只负责本机控制通道和进程生命周期。

## 主要功能

- **双向键鼠共享**：光标移过屏幕边缘即可切换；支持四方向布局、键盘布局调整、暂停/恢复和紧急本机收回。
- **双向剪贴板**：UTF-8 文字、HTML、PNG/系统位图，以及普通本地文件。
- **真正的文件粘贴**：Windows 使用 CF_HDROP，X11 使用 text/uri-list；接收端校验 SHA-256 后发布为系统文件剪贴板，文件管理器可以直接 Ctrl + V。
- **安全配对**：TLS 连接、双方 SHA-256 指纹固定、明确的连接状态和错误指纹提示。
- **轻量控制中心**：浏览器界面、无 Electron、无远程 CDN、无字体下载；只监听回环地址，控制 URL 每次启动随机生成。
- **隐私优先**：活动记录只显示类型、方向和时间，不保存剪贴板正文、图片像素、文件名或绝对路径。
- **原生安装**：Ubuntu/Debian .deb、Windows NSIS 安装器和便携 ZIP。

## 当前状态

| 范围 | 状态 | 说明 |
|---|---|---|
| Linux X11 ↔ Linux X11 | ✅ 已验证 | 双向键鼠、边缘切换、断线重连、文字/PNG/文件剪贴板 |
| Windows ↔ Linux 剪贴板 | ✅ 已验证 | 真实局域网双向文字、像素校验位图、文件内容校验 |
| 控制中心 | ✅ 已验证 | 两个隔离 X11 桌面完成配对、布局、设置、暂停/恢复和退出回归 |
| Windows 物理键鼠接管 | ⚠️ 待实机补测 | Windows 构建和剪贴板已验证，物理输入仍需要真实 Windows 机回归 |
| Linux Wayland | ⏳ 暂不支持 | 当前 Peer 输入捕获要求 X11 |

## 剪贴板边界

- 编码后的文字/HTML/图片数据上限约为 64 MiB（扣除协议包头）。
- 文件一次最多 256 个，合计不超过 128 MiB；只接受普通文件，不接受目录、符号链接或重复文件名。
- 接收文件是副本，不会移动或删除源文件。
- 该模式使用 DPP3 私有协议，不与普通 Deskflow、Synergy、Barrier 或 Input Leap 的网络协议互通；两台电脑都需要安装 Deskflow Peer。

## 安装

### Ubuntu / Debian

从 Releases 下载 .deb：

https://github.com/Dipper-Z/deskflow-peer/releases

~~~bash
sudo apt install ./deskflow-peer-*.deb
~~~

安装后可以从应用菜单打开 Deskflow Peer Control，也可以运行：

~~~bash
deskflow-peer-ui
~~~

### Windows

下载 DeskflowPeer-win64-setup.exe，按向导安装，然后从开始菜单打开 Deskflow Peer Control。如果不希望安装，可解压 deskflow-peer-portable-win64.zip 并运行同目录的 deskflow-peer-ui.exe。

Windows 安装器只为 Peer 的 TCP 24801 端口添加专用防火墙规则，不会替换普通 Deskflow，也不会创建服务或开机自启项。

## 快速配对

1. 两台电脑连接到同一网络，并关闭正在运行的普通 Deskflow/Synergy/Barrier 实例。
2. 两端打开 设备设置，复制本机地址和 SHA-256 指纹，把配对信息通过可信渠道发送给对方。
3. 在另一端粘贴地址和指纹，核对两端指纹后连接；两台电脑的屏幕方向必须相反（例如一端右侧，另一端左侧）。
4. 复制文字、图片或文件，在另一端的目标应用/文件管理器中粘贴即可。

命令行初始化身份的完整示例、网络排错、X11 要求和控制通道说明见 PEER_MODE.md。

## 从源码构建

Linux（Ubuntu 24.04 示例）：

~~~bash
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-tools-dev \\
  libssl-dev libx11-dev libxtst-dev libxkbfile-dev libxkbcommon-dev \\
  libxkbregistry-dev libxinerama-dev libxrandr-dev xclip

cmake -S . -B build-peer -G Ninja -DCMAKE_BUILD_TYPE=Release \\
  -DBUILD_PEER_ONLY=ON -DBUILD_TESTS=OFF -DBUILD_INSTALLER=ON \\
  -DBUILD_X11_SUPPORT=ON
cmake --build build-peer --parallel
(cd build-peer && cpack -G DEB)
~~~

Windows 64 位交叉构建（Linux 主机）：

~~~bash
JOBS=4 BUILD_NSIS=1 ./scripts/build-windows.sh
~~~

脚本会生成 dist-peer/ 下的便携 ZIP 和 NSIS 安装器。详细工具链要求见 PEER_MODE.md。

## 验证

~~~bash
node --check src/apps/deskflow-peer-ui/panel.js
git diff --check
python3 scripts/test-peer-x11.py --binary build-peer/bin/deskflow-peer \\
  --output-directory build-peer-tests
~~~

隔离测试会创建临时 X11/Xephyr 桌面，不会接管当前正在使用的桌面；它覆盖双向认证、边缘切换、键鼠、文字、PNG、文件、开关、暂停/恢复和活动记录清理。

## 许可证与致谢

本项目在 GNU GPL v2.0（见 LICENSE）下发布。它基于 Deskflow 的开源代码，并保留上游许可证和版权声明；我们特别感谢 Deskflow/Synergy 社区多年积累的跨平台输入、剪贴板和安全通信基础设施。

第三方组件、许可证和本项目新增部分的归属记录见 ACKNOWLEDGEMENTS.md。提交代码前请阅读 .github/CONTRIBUTING.md。安全问题请勿公开提交，参见 docs/Security.md。

## 参与贡献

欢迎提交问题、测试报告、文档改进和代码贡献。请在 Issue 中写明操作系统、桌面协议（X11/Wayland）、Peer 版本、配对方向和最小复现步骤；不要上传私钥、证书文件或剪贴板正文。

---

**English:** README.en.md · **中文:** 当前页面
