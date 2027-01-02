# TeXHop release notes

[简体中文](CHANGELOG.md) · [User guide](README.en.md)

## 0.13.0 · 2027-01-02

- `Fixed` An operator in a subscript such as `z_{\max}` could prevent an entire passage from converting. TeXHop now keeps the subscript and converts the other equations in the passage.
- `Fixed` In equations prepared for Word and OneNote, each minus sign in `(p,-q,-r)` stays with its coordinate. Parentheses around an underbrace after an integral sign also stay together.
- `New` The Microsoft Store edition of TexHop opens Quick start on first launch. Use the Start menu to reopen the app after exiting.
- `Settings` The Store edition uses a Windows startup task and respects system restrictions. Each edition keeps separate preferences. Exit from the tray before switching editions.
- `Fixed` If publishing fails, TeXHop can use a second copy of the original text during the same clipboard operation. Persistent failures still require copying again.
- `Fixed` Empty cells, list numbers, visible math and source positions are checked. An unverified hidden attribute cannot replace selected text. Manual conversion can use the Unicode text for ambiguous table boundaries without conflicting values.
- `Fixed` TeXHop keeps the clipboard unchanged when a web equation would lose adjacent text, an image or a conflicting subscript or superscript. Code samples stay literal even when a site adds math attributes.
- `Improved` TeXHop avoids repeated scans in long passages and locates repeated equations on indented list lines individually.
- `Privacy` Single capture always respects app filters. No original is retained for unknown sources.
- `Settings` Retry startup separately after a failed change. Review filters after a settings read failure. Toggling automatic mode preserves the Skip shortcut.
- `Fixed` Single line breaks no longer repeat in WPS Writer and Presentation. Presentation keeps zero-based list numbers and explicit restarts.

## 0.12.1 · 2026-12-29

This release fixes two issues. Automatic conversion could turn off at Windows sign-in, and TeXHop could report a missing delimiter when you copied a complete **multi-line equation from OneNote**. It also improves support for arrow labels, Chinese subscripts and circled equation numbers.

### Windows sign-in

- `Fixed` When automatic conversion was enabled at sign-in, TeXHop could report that clipboard monitoring was unavailable and switch to manual mode before the first copy. It now keeps your setting, waits for the first copy and retries if Windows cannot register the listener.

### Copying from OneNote

- `Fixed` OneNote can split a single derivation into several paragraphs. When `\[` and `\]` each occupy their own paragraph around a complete `aligned` environment, TeXHop checks consecutive plain paragraphs against the original text line by line and converts them into one equation. The alignment points marked with `&` stay in place.
- `Fixed` When a formula contains both manual line breaks and automatic wrapping, TeXHop restores spaces at verified wrap points and keeps the original line breaks and LaTeX `\\` row separators.

### Equation labels and numbers

- `Fixed` Labels on arrows or equals signs could prevent the entire selection from converting. TeXHop now preserves upper and lower labels, individually or together, when you use `\overset`, `\underset` or `\stackrel`.
- `Improved` You can write Chinese subscripts directly, as in `v_{入口}` and `v_{a出口}`. Chinese characters, letters and digits stay in the subscript.
- `Fixed` Equations numbered with `\text{①}` and `\text{②}` now convert with their circled numbers intact, including references to earlier steps. TeXHop supports ① through ⑳.

## 0.12.0 · 2026-12-27

This release adds **Skip next copy**. Keep pictures, formatting or app-specific objects for a single paste while automatic conversion stays on. Settings and Diagnostics now use compact native Windows controls.

### Copying and shortcuts

- `New` In automatic mode, right-click the π tray icon and choose **Skip next copy** before copying. Once the icon turns blue, copy within 30 seconds to keep the original formats. Automatic conversion resumes with the following copy.
- `Settings` Assign a shortcut in **Settings → Hotkeys**. It starts unassigned. The suggested combination is `Ctrl+Alt+Shift+S`. Press it again or use the tray menu to cancel the pending skip.
- `Improved` Hover over the tray icon to see when a pending conversion or skip expires. When a manual conversion could lose formatting, the prompt identifies the content at risk and explains what can be restored. **Cancel** has initial focus.
- `Fixed` If another app has claimed a shortcut at startup, the other available shortcuts still work. The tray lists only registered shortcuts. Choose **Apply** in Settings to retry once a shortcut is free.
- `Fixed` If a one-time conversion expires or finishes while the tray menu is open, clicking **Cancel next conversion** no longer starts another one. Shortcuts pressed during Quick start are discarded when the window closes.

### Interface and performance

- `Improved` Use `Ctrl+Tab` to switch between General, Appearance and notifications, Sources and Hotkeys. Each tab opens on first use and retains pending changes. TeXHop lists running apps only when you open the source picker.
- `Improved` TeXHop reuses the parsed web page when it needs to check a copy containing Markdown formatting. Converting long selections and writing to the clipboard also use fewer temporary copies.

### Diagnostics and feedback

- `Improved` Select a record to see the result and advice below the list. Choose **Show details** for timings, reason codes and listener counts. New records preserve your selection. Expired records drop out of it.
- `New` For hard-to-reproduce problems, authorize **Capture once**, then review and select individual attachments. Originals may include URLs and page content outside the selection. They stay in memory for five minutes. Original reports are unredacted and unencrypted. Do not post them publicly. Regular diagnostic records still exclude the copied text.
- `New` The [TeXHop website](https://leafuke.github.io/TeXHop/en/) offers guides, equation examples and Windows downloads in English and Simplified Chinese.

## 0.11.0 · 2026-12-26

This release adds compatibility options for **WPS Writer and WPS Presentation** and officially supports pasting editable equations into **PowerPoint**. It also fixes misaligned equations in OneNote and unexpected skips when copying from Firefox.

### Documents and slides

- `New` Paste an entire passage with editable equations into WPS Writer. TeXHop preserves supported headings, numbering, bold text, links, subscripts, superscripts, and tables. It also handles verified equations already present in a web selection.
- `New` In PowerPoint or WPS Presentation, paste onto a blank area of a slide to create a text box. To insert equations between existing words, click inside a text box or content placeholder first, then press `Ctrl+V`. WPS Presentation receives table contents as rows with tab-separated cells.
- `Settings` PowerPoint works by default. For WPS, open **Settings → General**, select **Enable WPS Writer compatibility** or **Enable WPS Presentation compatibility**, click **Apply**, and copy again. Both options are off by default and can be used together. If you only use PowerPoint, leave presentation compatibility off to avoid changes to how some equations appear.
- `Improved` If an equation cannot be converted for WPS, TeXHop keeps its verified LaTeX in place. Other equations remain editable. If a failed equation has no verified source or the entire passage yields no editable equations, TeXHop leaves the clipboard unchanged.

### Copying and alignment

- `Fixed` OneNote could center each line of a derivation separately, leaving the equals signs out of alignment. TeXHop now preserves the alignment point marked by `&` in `aligned`. To update an existing equation, copy it from the original source and paste it again.
- `Fixed` When you copy plain text containing equations from Firefox, the source URL marker alone no longer causes TeXHop to skip conversion or ask for confirmation. TeXHop does not read the marker’s contents.

### Stability and diagnostics

- `Improved` Diagnostics shows **Check result** when the clipboard is busy, the reader fails, or conversion times out. It still shows **Skipped** when there are no equations or a source filter applies.
- `Fixed` The clipboard reader could fail to start in Debug builds.

Thanks to [A-moment096](https://github.com/A-moment096) for fixing Firefox clipboard handling and the Debug reader startup issue and improving diagnostics in [PR #1](https://github.com/Leafuke/TeXHop/pull/1).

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
