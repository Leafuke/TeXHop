<p align="center">
  <img src="docs/images/texhop.svg" width="100%" alt="TeXHop turns copied LaTeX into an editable fraction">
</p>

<h1 align="center">TeXHop</h1>

<p align="center">
  Copy entire passages from AI chats, web pages or Markdown into Word and OneNote with editable equations.
</p>

<h3 align="center">
  <a href="https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe">Download</a> ·
  <a href="docs/user/README.en.md">User guide</a> ·
  <a href="docs/user/CHANGELOG.en.md">Updates</a> ·
  <a href="README.md">简体中文</a>
</h3>

## ✨ Copy the whole derivation

Turn on automatic conversion and use <kbd>Ctrl+C</kbd> and <kbd>Ctrl+V</kbd> as usual. TeXHop converts LaTeX equations in place and keeps headings, bold text, lists and tables where possible.

| ⚡ Fast | 🪶 Light | 🔒 Offline |
| :---: | :---: | :---: |
| Six common equations took about **25 ms** in a local test after warm-up. | One file **under 3 MB**. No installation and minimal CPU use while idle. | TeXHop runs locally and never uploads your clipboard contents. |

**Using WPS Writer?** Select **π → Settings → General → Enable WPS Writer compatibility**, click **Apply**, then copy again. The option is off by default. Word and OneNote output remains available. See [instructions and tested versions](docs/user/README.en.md#paste-into-wps-writer).

## 📋 Try editing the denominator

1. **Run TeXHop.** Open `TeXHop.exe` on Windows x64. In the notification area, open **π → Quick start → Try once**.
2. **Copy both lines below.** Within 30 seconds, click the **copy button** in the upper-right corner of the code block. Selecting the block by hand can cause TeXHop to preserve it as code.

```text
The magnetic field at a distance d from a wire carrying current \(I\) is
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

3. **Paste into Word.** Once ready, press <kbd>Ctrl+V</kbd> in the document body. Click the denominator and change *d* to *r*.

<p align="center">
  <img src="docs/images/word.en.png" width="680" alt="Word showing the inline variable I and the magnetic field equation with 2πd in the denominator">
</p>

> Need the LaTeX source? Paste into Notepad for the original text. You can also choose **Restore original clipboard** from the **π** menu before your next copy.

## 🎛️ Choose how to convert

| What you want to do | What to choose in the π tray menu |
| --- | --- |
| Copy a single problem | **Convert next copy** handles only the first copy that follows. |
| Convert a passage you already copied | **Convert current clipboard** works without going back to the source. |
| Take notes on a whole chapter | **Automatic conversion** processes new copies. Limit source apps in Settings. |
| Check why an equation stayed in LaTeX | **Last conversion details** shows counts and the first problem. |

<details open>
<summary><strong>Preview Quick start and dark mode</strong></summary>

| Quick start | Appearance |
| --- | --- |
| ![Quick start dialog](docs/images/guide-en.png) | ![Appearance settings in dark mode](docs/images/appearance-en-dark.png) |

TeXHop supports English and Simplified Chinese and can follow your system theme. Choose smart notifications, confirmation after every conversion or alerts only for issues.

</details>

<details>
<summary><strong>Which apps have been tested?</strong></summary>

The maintainer has tried Codex desktop, ChatGPT, DeepSeek and Gemini on the web, and Word and OneNote for Windows. Results vary with selection, Office version and paste options. Qwen Chat and Qwen Studio may have compatibility issues.

[Compatibility notes in Chinese](docs/COMPATIBILITY.md)

</details>

## 💬 Feedback and contributions

[Report a problem](https://github.com/Leafuke/TeXHop/issues/new/choose) with the source and destination apps and a sample free of personal information. Diagnostic recording is off by default. You can preview a [report](docs/user/README.en.md#reporting-a-problem) before saving it.

[Privacy](PRIVACY.en.md) · [Security](SECURITY.md) · [Contributing](CONTRIBUTING.md) · [Apache-2.0](LICENSE)
