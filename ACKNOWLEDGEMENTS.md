# Acknowledgements / 致谢

This file records the upstream projects and system components that make Deskflow Peer possible. It is an attribution guide, not a replacement for the license files shipped with the source or binary packages.

本文件记录 Deskflow Peer 使用或继承的上游项目与系统组件。它是致谢与归属说明，不替代源代码或二进制包中随附的许可证文件。

## Deskflow / Synergy community

Deskflow Peer is built on the Deskflow codebase, which continues the long-running open-source keyboard and mouse sharing work that began with Synergy. We thank the Deskflow maintainers, contributors, translators, testers, and the wider Synergy/Barrier/Input Leap community for the platform abstractions, input handling, clipboard codecs, build system, translations, and security groundwork that this project reuses and extends.

Deskflow Peer 基于 Deskflow 代码库。Deskflow 延续了 Synergy 开始的开源键鼠共享工作。感谢 Deskflow 维护者、贡献者、翻译者、测试者，以及 Synergy/Barrier/Input Leap 社区：本项目复用了并扩展了他们提供的平台抽象、输入处理、剪贴板编解码、构建系统、翻译和安全基础设施。

## Runtime and build components

| Component | Use in this project | License / notice |
|---|---|---|
| Deskflow | Core input, platform, clipboard, networking, translations, and project structure | GNU GPL v2.0; see LICENSE and upstream notices |
| Qt 6 | Local control server, process management, networking, and embedded resources | Qt license terms apply; see the Qt installation and distribution notices |
| OpenSSL | TLS primitives and certificate handling | OpenSSL terms and the project exception are recorded in LICENSES/LicenseRef-OpenSSL-Exception.txt |
| X11 / XTest / XFixes / XInput2 | Linux X11 input capture, injection, screen and clipboard integration | System libraries under their respective upstream licenses |
| MinGW-w64 | Windows cross-compilation runtime/toolchain | MinGW-w64 runtime and GCC notices apply to the redistributable files |
| CMake / Ninja / NSIS | Build and packaging tools | Each tool keeps its own license; they are build-time dependencies |

The Peer control panel's HTML, CSS, JavaScript, SVG mark, and animated handoff diagram were added for this project. They do not bundle an external icon library, remote font, CDN script, or tracking code.

本项目新增的控制面板 HTML、CSS、JavaScript、SVG 标志和屏幕切换动画属于本项目新增内容；没有打包外部图标库、远程字体、CDN 脚本或跟踪代码。

## Copyright and license hygiene

- Existing upstream copyright and license notices are retained.
- New source files are distributed under the repository's GPL v2.0 terms unless a file states otherwise.
- The complete license texts remain in LICENSE and LICENSES/.
- Binary redistributions must retain the accompanying license files and third-party notices.
- If you add a dependency or asset, document its source and license here before merging.

## Thanks

Thank you to everyone who reports bugs, tests on a second machine, improves translations, reviews security-sensitive code, or explains a confusing setup step. A reliable cross-device workspace is a community effort.

感谢每一位提交问题、在真实双机环境测试、改进翻译、审查安全代码，或把复杂配置步骤写清楚的人。可靠的跨设备工作区离不开社区共同维护。
