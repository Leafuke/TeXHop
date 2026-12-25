# TeXHop 随式贴

将带有 LaTeX 公式的对话或笔记复制到 Word、OneNote。随式贴在本机把公式转换为 MathML，尽量保留原文的标题、加粗和列表。粘贴到纯文本编辑器时仍能取回原文。

**Windows x64 · v0.9.0 便携预览版**　[使用指南](docs/user/README.md) · [English guide](docs/user/README.en.md) · [更新记录](docs/user/CHANGELOG.md)

## 第一次使用

运行 `TeXHop.exe`，从通知区域的 **π** 菜单打开「快速上手」。选择「试用一次」后，在 30 秒内复制下面两行文字。经常使用时可以开启「自动转换」。

```text
电流为 \(I\)，距导线 d 处的磁场为
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

在「设置 → 常规」可选择跟随系统、简体中文或 English。在「设置 → 外观与提示」可选择深浅主题和提示方式。转换后可在托盘的「最近一次转换」中查看本次结果，或恢复仍有效的原文。

在 Word 的普通正文中按 `Ctrl+V`，点进分母尝试编辑。需要保留网页排版时，直接选中正文复制。只想处理一次时，可从托盘选择「转换当前剪贴板」。OneNote 的原生编辑效果仍待独立确认。

需要反馈时，从「最近一次转换」导出单次报告，或主动开启「诊断中心」复现连续操作。诊断默认关闭，最多保留 15 分钟、200 条内存摘要，报告由你预览并手动保存。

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

Copyright © 2026 Leafuke · [第三方许可](docs/user/THIRD_PARTY_NOTICES.md)
