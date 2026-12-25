# TeXHop

**Windows x64 · Portable preview** · [简体中文](README.md) · [Release notes](CHANGELOG.en.md)

Copy notes with LaTeX equations from a conversation, web page or Markdown document. TeXHop prepares HTML with MathML for Word and OneNote while keeping the original text available for plain text editors. Processing happens on your computer.

## Try your first conversion

1. Extract the ZIP and run `TeXHop.exe`. If another version is running, exit it from its tray menu first. Exiting clears its in-memory restore copy.
2. Find **π** in the Windows notification area, including hidden icons. Click it and enable **Automatic conversion**. The icon turns purple. Only new copies are processed.
3. Copy both lines below without the code fences.

```text
The magnetic field at a distance d from a wire carrying current \(I\) is
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

4. Press `Ctrl+V` in the body of a Word document. Try editing the denominator. Paste into Notepad to see the original text.

To preserve formatting, select the formatted passage itself. Some **Copy response** buttons provide only Markdown. TeXHop can reconstruct formatting marked in the text, but it cannot recover styles missing from the source.

## Tray menu

| Command | What it does |
|---|---|
| Automatic conversion | Processes eligible copies while enabled. The default is off. Your choice survives a restart. |
| Convert current clipboard | Tries to convert the current copy, even if its source is outside your filter. Privacy checks still apply. |
| Convert next copy | In manual mode, the first observed external clipboard change within 30 seconds uses the opportunity. This includes plain text without math and copies from filtered apps. |
| Last conversion details | Shows the outcome, format, equation counts, time and first issue when available. The source app name appears only if verified. |
| Restore original clipboard | Restores the last available original text and HTML. Undo and paste again to change an existing note. |
| Pause conversion | Stops conversions for this session. Restore remains available until you copy something else or exit. Resuming skips copies made during the pause. |
| Settings | Select your language, source list, shortcuts and sign-in preference. Choose **Apply** or **OK** to save. |

Green indicates manual mode, purple automatic mode, blue a pending one-time conversion, orange work in progress and gray a pause. Red indicates a problem. If a restore could not be verified, copy again from the source.

## Settings

- **Display language** is under **Settings → General**. Select **System default**, **简体中文** or **English**. Under the system option, a Chinese display language selects Simplified Chinese. Other languages select English. Applying a change updates the interface immediately. Your copied text and equations stay in their original language.
- **Sources** filters the copying application by executable file name. An allowlist accepts only listed applications. A blocklist excludes the listed ones. All websites in one browser share its rule. For an unrecognized source, try manual conversion.
- **Hotkeys** are unassigned by default. The suggested combinations use `Ctrl+Alt+Shift` with **M** to convert, **R** to restore, **P** to pause or resume, and **A** to toggle automatic conversion. If a key is in use, change or clear it.
- **Start when I log in to Windows** applies to the current account. It is independent of automatic conversion. If you move TeXHop, use **Fix path** in General and apply the change. Disable sign-in startup before removing the program.

## Reading the result

TeXHop handles `\(...\)`, `\[...\]`, `$...$` and `$$...$$`. A web selection can also contain an explicit source in its HTML. The application checks the selection against the text, keeps supported existing MathML and removes duplicate visual copies of the same equation.

- **Rich text** preserves supported headings, emphasis, lists, tables and local highlights. A partial ordered list can retain its numbering when the source includes sufficient context.
- **Left as LaTeX** means another equation converted successfully, but one or more could not be parsed. Those expressions remain in place as source text.
- **Reformatted from plain text** means the text and equations were accounted for, but some original styling could not be retained.
- **Clipboard unchanged** can indicate inconsistent sources, conflicting signs or scripts, an incomplete selection, unsupported formats or no successful conversions.

Most fast conversions are silent. Hover over the tray icon or open **Last conversion details**. A tip appears for slower conversions after 200 ms, for retained LaTeX and for formatting changes.

TeXHop checks HTML subscript and superscript styles. Plain `x2` stays literal. Verified KaTeX roots, vectors and matrices retain their math structure without the duplicate drawings.

## Troubleshooting and privacy

- An immediate paste may arrive before TeXHop finishes. Undo that paste, wait for completion and paste again. TeXHop does not intercept or simulate keystrokes.
- Paste into normal body text. Try **Keep Source Formatting** if the target drops styles. Word on Windows has imported editable equations in tests. Editing in OneNote still needs independent confirmation.
- Use `\lvert x\rvert` or `\lVert x\rVert` for vertical bars in Markdown tables. Files, standalone images, RTF, dedicated math formats, protected content and unknown private formats can cause a skip.
- Split large copies into sections. Limits include 500 equations, 30,000 UTF-8 bytes per expression, 1 MiB of input text, an 8 MiB output fragment and a two-second conversion budget.
- Automatic mode reads eligible clipboard data to detect equations. Pause it before handling confidential material. Only the latest restore copy and summary stay in memory. A new external copy, successful restore or exit clears the previous data. Browser source tokens are not restored. Windows clipboard history and other clipboard managers operate independently.
- Preferences live in `%LOCALAPPDATA%\TeXHop\settings.v1`. Language is saved separately in `language.v1`. Neither contains clipboard text. TeXHop requires no administrator privileges, external runtime or online service.

Copyright © 2026 Leafuke · [Third-party notices](THIRD_PARTY_NOTICES.md)

This portable preview is unsigned.
