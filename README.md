# TeXHop 随式贴

[![Windows x64](https://img.shields.io/badge/Windows-x64-167282)](https://github.com/Leafuke/TeXHop/releases/latest) [![v0.9.1](https://img.shields.io/badge/release-v0.9.1-5942A7)](https://github.com/Leafuke/TeXHop/releases/tag/v0.9.1) [![Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-44566c)](LICENSE) [![Windows CI](https://github.com/Leafuke/TeXHop/actions/workflows/windows.yml/badge.svg)](https://github.com/Leafuke/TeXHop/actions/workflows/windows.yml)

[English](README.en.md) · [使用指南](docs/user/README.md) · [兼容性](docs/COMPATIBILITY.md) · [隐私声明](PRIVACY.md)

从 AI 对话、网页或 Markdown 复制带 LaTeX 的文字，粘贴到 Word 或 OneNote。随式贴在本机把公式转换成 MathML，尽量保留标题、加粗、列表和表格。粘贴到纯文本编辑器时，仍能取回原文。

**[下载最新版 TeXHop.exe](https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe)**　·　[完整 ZIP · v0.9.1](https://github.com/Leafuke/TeXHop/releases/download/v0.9.1/TeXHop-v0.9.1-windows-x64.zip)　·　[校验清单 · v0.9.1](https://github.com/Leafuke/TeXHop/releases/download/v0.9.1/SHA256SUMS.txt)

Windows x64，免安装，无需管理员权限或额外运行时。v0.9.1 未签名。请从[项目发行页](https://github.com/Leafuke/TeXHop/releases)获取程序并核对同一版本的 SHA-256。ZIP 另附中英文指南及完整声明。

## 试着编辑分母

1. 把 `TeXHop.exe` 存到固定目录并运行。打开任务栏通知区域的 **π → 快速上手 → 试用一次**。
2. 在 30 秒内点击下方代码块的**复制按钮**。框选整个网页代码块可能触发代码保护。首次复制会消耗这次机会。
3. 等待写回完成，在 Word 普通正文按 `Ctrl+V`，点进分母修改 d。若粘贴过早，请撤销后再粘贴。

```text
电流为 \(I\)，距导线 d 处的磁场为
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

![Word 中的行内电流和独立磁场分式](docs/images/word.png)

上图来自 Windows 版 Word 导入本例的转换文件。两个公式都是原生数学对象。实际粘贴效果取决于来源选区、目标版本和粘贴选项。

## 日常使用

- **自动转换**默认关闭。开启后，随式贴会读取符合条件的新复制来识别公式。可以限制来源程序，或仅从托盘手动转换。
- **保留原文**。在下一次复制前，选择「恢复原始剪贴板」。已粘贴的文字要在目标应用中撤销。
- **离线运行**。没有遥测。诊断默认关闭，报告先预览再手动保存。处理机密内容前请暂停。
- **兼容性**。维护者实测通过 Codex 桌面端、ChatGPT、DeepSeek 和 Gemini 网页及 Word、OneNote 的常用场景。Qwen Chat 和 Qwen Studio 有待排查的兼容性问题。详见[验证范围](docs/COMPATIBILITY.md)。

| 快速上手 | 外观与提示 |
|---|---|
| ![快速上手](docs/images/guide.png) | ![深色设置](docs/images/appearance-dark.png) |

<details>
<summary>诊断中心与关于窗口</summary>

| 诊断中心 · 合成记录 | 关于与许可 |
|---|---|
| ![诊断记录](docs/images/center.png) | ![离线声明入口](docs/images/about.png) |

</details>

## 校验、升级和移除

在下载目录执行 `Get-FileHash .\TeXHop.exe -Algorithm SHA256`，与**相同版本**清单里的 TeXHop.exe 一行比对。升级前从托盘退出，原位替换程序即可保留偏好。卸载前请取消登录启动，再退出和删除程序。清理偏好的方法见[使用指南](docs/user/README.md)。

[反馈问题](https://github.com/Leafuke/TeXHop/issues/new/choose) · [私下报告安全问题](SECURITY.md) · [更新记录](docs/user/CHANGELOG.md) · [参与贡献](CONTRIBUTING.md)

## 从源码构建

使用 Visual Studio 2026、MSVC 14.52、Windows SDK 和 CMake 4.5.1。构建依赖随源码提供。在仓库根目录执行以下命令。

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
```

程序生成在 `out/build/Release/TeXHop.exe`。

| 要做的事 | 文档 |
|---|---|
| 定位代码、构建或打包 | [开发指南](docs/DEVELOPMENT.md) |
| 理解公式转换、剪贴板写回与恢复 | [架构与设计取舍](docs/ARCHITECTURE.md) |
| 查看各输入和目标应用的验证范围 | [兼容性矩阵](docs/COMPATIBILITY.md) |
| 复现问题、补充回归或验证 Office 粘贴 | [测试指南](docs/TESTING.md) |
| 测量速度和长期资源占用 | [性能验证](docs/PERFORMANCE.md) |
| 核对或升级离线依赖 | [依赖来源与维护](docs/DEPENDENCIES.md) |

[发行检查](docs/RELEASING.md) · [v0.9.1 计划](docs/ROADMAP-0.9.1.md) · [先前路线图](docs/ROADMAP.md)

Copyright © 2026 Leafuke · [Apache-2.0](LICENSE) · [第三方许可](docs/user/THIRD_PARTY_NOTICES.md)
