# TeXHop release notes

[简体中文](CHANGELOG.md) · [User guide](README.en.md)

## 0.11.0 · 2026-12-25

- **New** — Choose **Settings → General → Enable WPS Writer compatibility** to paste passages with editable equations. It is off by default and works in all three conversion modes. HTML for Word and OneNote and plain text remain available.
- **Web selections** — Verified MathML, KaTeX and mixed equations can be prepared for WPS together with headings, numbering, links, code, text scripts and merged cells.
- **Recovery** — Individual unsupported equations retain their verified LaTeX. Missing source for a failed equation or no editable output stops conversion before the clipboard changes. A failed WPS write is reported separately.
- **Tested** — Paste, edit, undo, save and reopen in WPS Writer 12.1.0.29158 for Windows. See the [user guide](README.en.md).

## 0.10.0 · 2026-12-25

This release improves copying equations from **OneNote, Word, Notepad, and chat input boxes** and fixes an unresponsive tray icon while Settings is open.

### Copying and conversion

- `Improved` When you copy a paragraph containing LaTeX from OneNote or Word, TeXHop checks the HTML selection against the plain text. If they match and no special objects are detected, automatic conversion can keep supported formatting even when the app also supplies private formats, metafile previews, or styled RTF.
- `Fixed` Notepad metadata, empty Word paragraph markers, and HTML line breaks or nonbreaking spaces in place of ordinary spaces could cause TeXHop to skip valid equations.
- `Improved` TeXHop checks supported text copies from QQ and WeChat input boxes. Automatic conversion leaves the clipboard unchanged when custom emoji, mentions, or images could be lost.
- `New` If TeXHop keeps the original to protect special content, choose **Convert current clipboard** in the tray. Choose **Convert text and equations** if that is all you need. Copying something else or waiting 60 seconds cancels the request.

### Tray and settings

- `Fixed` While Settings is open, left-click the tray icon to bring back the most recently used window or right-click to open the menu.
- `Improved` Toggling automatic conversion from the tray or with a hotkey updates the checkbox in Settings without discarding other unsaved changes.

### Stability and diagnostics

- `Improved` TeXHop starts a read-only helper as needed. If the source app stops responding, the read times out and you can retry on the next conversion. TeXHop still ships as a single executable.
- `New` Diagnostics shows startup and confirmation wait times and distinguishes source timeouts, reader restarts, and requests superseded by a newer copy.

## 0.9.1 · 2026-12-25

- Choose the standalone TeXHop.exe or a ZIP with bilingual guides. Both contain the same unsigned program.
- Read privacy and licensing information offline in **About and licenses**. Open the guide or feedback page from there.
- Quick start explains how to copy a sample without triggering code protection. Qwen Chat and Qwen Studio compatibility issues remain open.

## 0.9.0 · 2026-12-25

- Choose System default, Light or Dark in the redesigned settings. Details, diagnostics, export and About share the new colors.
- Choose Smart, Every conversion or Issues only for automatic notifications. A new copy clears obsolete tips.
- The tray menu shows assigned shortcuts and Quick start. Keep using shortcuts while viewing details and diagnostics.

## 0.8.0 · 2026-12-25

- Prepare the engine for automatic and one-time conversions. Process long paragraphs faster and stop obsolete work sooner.
- Reuse prepared data while the clipboard is busy. Improve tray notifications and shutdown handling. Fix a resource leak when reopening conversion details.
- Show queue time in technical details. Cancel extended previews and save reports in the background.

## 0.7.0 · 2026-12-25

- Recognize TeX fields on elements with an explicit math role and KaTeX roots and vectors inside source wrappers. Preserve repeated equations at distinct positions.
- Improve matching for selections from conversations. Four input representations share the same math checks. Both file-import variants passed individual editing, undo and reopen checks in Word for Windows. Live website copies and OneNote paste still need independent verification.

## 0.6.0 · 2026-12-25

- Open Last conversion details for suggestions, technical details and a report for the current task.
- Start an optional 15-minute Diagnostics session with up to 200 in-memory summaries. Stop, clear or select several records to export.
- Preview a ZIP report and select the target and symptom. Extended reports include synthetic cases only after successful local replay.

## 0.5.1 · 2026-12-25

- Check subscript and superscript formatting in HTML, including styled text inside delimiters. Conflicting sources leave the clipboard unchanged.
- Improve KaTeX roots, vectors, matrices, cases and multiline equations. Check the original math structure before adapting it for Office.

## 0.5.0 · 2026-12-25

- Switch between Simplified Chinese, English and the Windows display language in General settings. The language preference is independent of earlier settings.
- Open **Last conversion details** to check the source, outcome, time and first problem. Restore the original copy if it is still available.
- Preserve numbering when copying part of an ordered list with sufficient context. Improve nested lists, paragraph spacing and line breaks inside merged table cells.
- The portable package includes guides and release notes in both languages.

## 0.4.0 · 2026-12-25

- Compare Unicode superscripts and subscripts with existing MathML in web selections, reducing unnecessary skips and duplicate equations.
- Distinguish conflicting sources from ordinary errors in individual formulas.

## 0.3.1 · 2026-12-25

- Keep the original clipboard when signs, scripts or values in visible text conflict with the formula source. Identify the affected equation where possible.
- Check repeated expressions at each location and retain the original Unicode text.

## 0.3.0 · 2026-12-24

- Preserve headings, emphasis across equations, lists, tables, quotes and local highlights in all three modes.
- Use explicit sources in HTML and preserve validated existing equations. Keep individual unsupported expressions as LaTeX when other equations convert.
- Improve multiline alignment, empty matrix cells and piecewise functions.

## 0.2.0 · 2026-12-24

- Added automatic conversion, pause and restore, progress tips, source filters, custom hotkeys and optional startup at sign-in.
- Fixed restore availability when Windows adds clipboard formats.

## 0.1.1 · 2026-12-24

- Fixed manual conversion of some Codex selections carrying browser-specific metadata.

## 0.1.0 · 2026-12-24

- Introduced the Windows tray app with manual and one-time conversion.
- Publish mixed text and MathML while preserving the original Unicode text. Verify the clipboard version before writing and attempt recovery after a failed write.
