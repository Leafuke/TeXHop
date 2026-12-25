# TeXHop

[![Windows x64](https://img.shields.io/badge/Windows-x64-167282)](https://github.com/Leafuke/TeXHop/releases/latest) [![v0.9.1](https://img.shields.io/badge/release-v0.9.1-5942A7)](https://github.com/Leafuke/TeXHop/releases/tag/v0.9.1) [![Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-44566c)](LICENSE) [![Windows CI](https://github.com/Leafuke/TeXHop/actions/workflows/windows.yml/badge.svg)](https://github.com/Leafuke/TeXHop/actions/workflows/windows.yml)

[简体中文](README.md) · [User guide](docs/user/README.en.md) · [Privacy](PRIVACY.en.md) · [Release notes](docs/user/CHANGELOG.en.md)

Copy notes with LaTeX equations from a conversation, web page or Markdown file into Word or OneNote. TeXHop converts equations to MathML locally and keeps headings, emphasis, lists and tables where possible. Paste into a plain text editor to get the original text.

**[Download the latest TeXHop.exe](https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe)** · [Complete ZIP · v0.9.1](https://github.com/Leafuke/TeXHop/releases/download/v0.9.1/TeXHop-v0.9.1-windows-x64.zip) · [Checksums · v0.9.1](https://github.com/Leafuke/TeXHop/releases/download/v0.9.1/SHA256SUMS.txt)

Portable Windows x64 app. No admin access or additional runtime required. Version 0.9.1 is unsigned. Use the [official release page](https://github.com/Leafuke/TeXHop/releases) and check the hash for your version. The ZIP includes bilingual guides and license texts.

## Try editing the denominator

1. Save `TeXHop.exe` in a permanent folder and run it. Open **π → Quick start → Try once** in the notification area.
2. Within 30 seconds, click the **copy button** on the code block below. Selecting a formatted code block can trigger code protection. The first copy uses the one-shot request.
3. Once ready, press `Ctrl+V` in the body of a Word document. Click the denominator and change d. If you pasted too early, undo and paste again.

```text
The magnetic field at a distance d from a wire carrying current \(I\) is
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

![An inline current and a magnetic field fraction in Word](docs/images/word.en.png)

Word for Windows imported the converted sample file as two native equations. Actual paste results depend on source selection, Office version and paste options.

## Everyday use

- **Automatic conversion** starts off. Enable it to check eligible new copies for math. Limit source apps in Settings or convert manually from the tray.
- **Restore original clipboard** before your next copy. Undo previous pastes in the destination app.
- **Offline processing** with no telemetry. Diagnostics are off by default. Preview and save reports manually. Pause before handling sensitive content.
- **Compatibility**. The maintainer reports successful use with Codex desktop, ChatGPT, DeepSeek and Gemini on the web, Word and OneNote. Qwen Chat and Qwen Studio may have compatibility issues. See the [test matrix in Chinese](docs/COMPATIBILITY.md).

| Quick start | Appearance |
|---|---|
| ![Quick start](docs/images/guide-en.png) | ![Dark settings](docs/images/appearance-en-dark.png) |

<details>
<summary>Diagnostics and licensing</summary>

| Diagnostics with synthetic records | About and licenses |
|---|---|
| ![Diagnostics](docs/images/center-en.png) | ![About](docs/images/about-en.png) |

</details>

## Verify, update and remove

Use `Get-FileHash .\TeXHop.exe -Algorithm SHA256` in the download folder. Compare the result with the TeXHop.exe line in the matching release. Exit from the tray before replacing the file in place. To remove it, disable sign-in startup, exit and delete the program. See the [guide](docs/user/README.en.md) to remove preferences.

## Build from source

Use Visual Studio 2026 with MSVC 14.52, Windows SDK and CMake 4.5.1. Build dependencies are included.

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
```

[Report a problem](https://github.com/Leafuke/TeXHop/issues/new/choose) · [Security](SECURITY.md) · [Contributing](CONTRIBUTING.md) · [Development guide in Chinese](docs/DEVELOPMENT.md)

Copyright © 2026 Leafuke · [Apache-2.0](LICENSE) · [Third-party notices](docs/user/THIRD_PARTY_NOTICES.md)
