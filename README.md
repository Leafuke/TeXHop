<p align="center">
  <img src="docs/images/texhop.svg" width="100%" alt="随式贴将复制的 LaTeX 源码转换为可编辑的分式">
</p>

<h1 align="center">TeXHop 随式贴</h1>

<p align="center">
  从 AI 对话、网页或 Markdown 复制整段内容，粘贴到 Word、OneNote、PowerPoint、WPS，公式依然可以编辑。
</p>

<h3 align="center">
  <a href="https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe">下载 EXE</a> ·
  <a href="#下载与安装">WinGet</a> ·
  <a href="https://leafuke.github.io/TeXHop/">项目网站</a> ·
  <a href="docs/user/README.md">使用指南</a> ·
  <a href="docs/user/CHANGELOG.md">更新记录</a> ·
  <a href="README.en.md">English</a>
</h3>

## ✨ 复制一次，带走整段推导

开启自动转换后，照常按 <kbd>Ctrl+C</kbd> 和 <kbd>Ctrl+V</kbd>。随式贴会自动转换整段文字中的 LaTeX 公式，尽量保留标题、加粗、列表和表格。

| ⚡ 快速 | 🪶 轻量 | 🔒 离线 |
| :---: | :---: | :---: |
| 本机实测，预热后转换一段含 6 个常用公式的富文本约需 **25 毫秒**。 | 便携版只需**一个 EXE**，免安装，空闲时几乎不占用 CPU。 | 公式在本机转换，无需联网，不上传剪贴板内容。 |

## 下载与安装

在 **Windows x64** 上，可以直接[下载并运行 TeXHop.exe](https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe)。需要离线指南和许可文件时，请在[下载页](https://leafuke.github.io/TeXHop/download/)选择 ZIP 包，解压后运行。

**使用 WinGet 安装**时，在终端运行以下命令。安装完成后，打开新的终端，输入 `texhop` 启动随式贴。

```powershell
winget install --id Leafuke.TeXHop --exact --source winget
```

**通过 WinGet 安装的版本**可用以下命令升级。请先从托盘的 **π** 菜单退出随式贴。

```powershell
winget upgrade --id Leafuke.TeXHop --exact --source winget
```

新版本发布后，WinGet 社区源可能稍晚同步。

## 经过验证的复制来源

| 来源 | 可转换的内容 |
| --- | --- |
| Codex 桌面端，ChatGPT、DeepSeek、Gemini 网页等 | 含行内和独立公式的回答、讲义和推导 |
| 网页与浏览器选区 | 可与原文核对的 LaTeX、KaTeX 和 MathML，尽量保留标题、列表、加粗等排版 |
| Markdown 编辑器、记事本等纯文本来源 | 带公式定界符的段落、列表和表格 |
| Word、OneNote 正文，聊天软件输入框 | 带 LaTeX 的普通文字。遇到附件或无法核对的对象时会跳过或提示确认 |

## 经过验证的粘贴目标

| Windows 桌面应用 | 粘贴位置 | 设置 |
| --- | --- | --- |
| Microsoft Word | 文档正文 | 默认支持 |
| Microsoft OneNote | 笔记正文 | 默认支持 |
| Microsoft PowerPoint | 幻灯片画布、文本框或正文占位符 | 默认支持 |
| WPS 文字 | 文档正文 | 开启 **兼容 WPS 文字** |
| WPS 演示 | 幻灯片画布、文本框或正文占位符 | 开启 **兼容 WPS 演示** |

在 **π → 设置 → 常规** 中勾选所需的 WPS 兼容项，点击 **应用** 后重新复制。两项默认关闭，可同时开启。演示兼容会影响 PowerPoint 对部分公式的处理。见[演示粘贴指南](docs/user/README.md#粘贴到-powerpoint-或-wps-演示)和[文字粘贴指南](docs/user/README.md#粘贴到-wps-文字)。

## 📋 试着改一改分母

1. **运行随式贴。** 从任务栏通知区域选择 **π → 快速上手 → 试用一次**。
2. **复制下面两行。** 在 30 秒内点击代码块右上角的**复制按钮**。直接框选可能会触发代码保护。

```text
电流为 \(I\)，距导线 d 处的磁场为
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

3. **粘贴到 Word 正文。** 转换完成后按 <kbd>Ctrl+V</kbd>，点进分母，把 *d* 改成 *r*。

<p align="center">
  <img src="docs/images/word.png" width="680" alt="Word 中的示例排版，正文包含行内公式 I，下方的磁场公式以 2πd 为分母">
</p>

> 想保留 LaTeX 源码？粘贴到记事本就能看到原文。下次复制前，还可以从 **π** 菜单选择「恢复原始剪贴板」。

## 🎛️ 选择适合你的用法

| 你想做什么 | 在托盘的 π 菜单中选择 |
| --- | --- |
| 偶尔摘录一道题 | **转换下一次复制**，只处理接下来的第一次复制 |
| 已经复制了一段推导 | **转换当前剪贴板**，无需回到网页重新复制 |
| 连续整理整章笔记 | **自动转换**，还可以在设置中限定来源应用 |
| 自动模式下偶尔需要原格式 | 选择 **跳过下一次复制** |
| 核对哪一条公式保留了源码 | **最近一次转换**，查看公式数量和首个问题的详情 |

## 托盘与窗口

随式贴常驻 Windows 通知区域。右击 **π** 打开菜单。

| 设置 → 外观与提示 | 诊断中心 |
| --- | --- |
| ![深色外观和自动转换提示选项](docs/images/appearance-dark.png) | ![诊断列表下方显示所选任务的结果和处理建议](docs/images/center.png) |


## 💬 反馈与参与

遇到公式或排版问题，欢迎[反馈问题](https://github.com/Leafuke/TeXHop/issues/new/choose)。请注明从哪里复制、粘贴到哪里，并使用不含个人信息的示例。诊断默认关闭，[诊断报告](docs/user/README.md#怎样反馈转换问题)可在保存前预览。

[隐私声明](PRIVACY.md) · [安全问题](SECURITY.md) · [参与贡献](CONTRIBUTING.md) · [Apache-2.0](LICENSE)
