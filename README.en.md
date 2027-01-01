<p align="center">
  <img src="docs/images/texhop.svg" width="100%" alt="TeXHop turns copied LaTeX into an editable fraction">
</p>

<h1 align="center">TeXHop</h1>

<p align="center">
  Paste whole passages with editable equations into Word, OneNote, PowerPoint, WPS Writer and WPS Presentation.
</p>

<h3 align="center">
  <a href="https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe">Download EXE</a> ·
  <a href="#download-and-install">WinGet</a> ·
  <a href="https://leafuke.github.io/TeXHop/en/">Website</a> ·
  <a href="docs/user/README.en.md">User guide</a> ·
  <a href="docs/user/CHANGELOG.en.md">Updates</a> ·
  <a href="README.md">简体中文</a>
</h3>

## ✨ Copy the whole derivation

Turn on automatic conversion and use <kbd>Ctrl+C</kbd> and <kbd>Ctrl+V</kbd> as usual. TeXHop converts LaTeX equations in place and keeps headings, bold text, lists and tables where possible.

| ⚡ Fast | 🪶 Light | 🔒 Offline |
| :---: | :---: | :---: |
| Six common equations took about **25 ms** in a local test after warm-up. | The portable edition is **one EXE**. No installation and minimal CPU use while idle. | TeXHop runs locally and never uploads your clipboard contents. |

## Download and install

On **Windows x64**, [download and run TeXHop.exe](https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe). For offline guides and licenses, choose the ZIP on the [download page](https://leafuke.github.io/TeXHop/en/download/) and extract it before running TeXHop.

**Install with WinGet** by running the following command. Then open a new terminal and run `texhop` to start the app.

```powershell
winget install --id Leafuke.TeXHop --exact --source winget
```

**To update a WinGet installation**, exit TeXHop from the **π** tray menu first, then run the following command.

```powershell
winget upgrade --id Leafuke.TeXHop --exact --source winget
```

New releases may take a while to appear in the WinGet community source.

## Verified copy sources

| Source | What you can copy |
| --- | --- |
| Codex desktop and the ChatGPT, DeepSeek and Gemini websites | Answers, notes and derivations with inline or display equations |
| Browser selections | Verifiable LaTeX, KaTeX and MathML alongside headings, lists and styled text |
| Markdown editors, Notepad and other plain text apps | Paragraphs, lists and tables with delimited LaTeX |
| Word and OneNote body text, chat input boxes | Ordinary text with LaTeX. Attachments and unverifiable objects can cause a skip or a confirmation prompt. |

## Verified paste targets

| Windows desktop app | Where to paste | Setting |
| --- | --- | --- |
| Microsoft Word | Document body | Supported by default |
| Microsoft OneNote | Note body | Supported by default |
| Microsoft PowerPoint | Slide canvas, text box or content placeholder | Supported by default. Leave WPS Presentation compatibility off for best results. |
| WPS Writer | Document body | Enable **WPS Writer compatibility** |
| WPS Presentation | Slide canvas, text box or content placeholder | Enable **WPS Presentation compatibility** |

Open **π → Settings → General**, choose the WPS options you need, click **Apply**, then copy again. Both options are off by default and can be enabled together. WPS Presentation compatibility changes how PowerPoint imports some equations. See the [presentation guide](docs/user/README.en.md#paste-into-powerpoint-or-wps-presentation) and [WPS Writer guide](docs/user/README.en.md#paste-into-wps-writer).

## 📋 Try editing the denominator

1. **Run TeXHop.** In the notification area, open **π → Quick start → Try once**.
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
| Keep the original formats just once | In automatic mode, choose **Skip next copy**. |
| Check why an equation stayed in LaTeX | **Last conversion details** shows counts and the first problem. |

## Tray and dialogs

TeXHop stays in the Windows notification area. Right-click **π** for the menu and close each window when done.

| Settings → Appearance and notifications | Diagnostics |
| --- | --- |
| ![Dark theme and automatic notifications](docs/images/appearance-en-dark.png) | ![Selected conversion result and advice below the list](docs/images/center-en.png) |


## 💬 Feedback and contributions

[Report a problem](https://github.com/Leafuke/TeXHop/issues/new/choose) with the source and destination apps and a sample free of personal information. Diagnostic recording is off by default. You can preview a [report](docs/user/README.en.md#reporting-a-problem) before saving it.

[Privacy](PRIVACY.en.md) · [Security](SECURITY.md) · [Contributing](CONTRIBUTING.md) · [Apache-2.0](LICENSE)
