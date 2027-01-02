# TeXHop

**Windows x64** · [简体中文](README.md) · [Release notes](CHANGELOG.en.md)

Copy notes with LaTeX equations from a conversation, web page or Markdown document. TeXHop prepares HTML with MathML for Word, OneNote and PowerPoint while keeping the original text available for plain text editors. Processing happens on your computer.

## Paste into PowerPoint or WPS Presentation

| Windows desktop app | Before copying |
| --- | --- |
| Microsoft PowerPoint | Supported by default. Leave WPS Presentation compatibility off if you only use PowerPoint. |
| WPS Presentation | Open **π → Settings → General**, select **Enable WPS Presentation compatibility**, click **Apply** and copy again. |

Press `Ctrl+V` on the slide canvas to create a text box. To insert a passage into existing text, click inside a text box or content placeholder until you see the caret, then paste. Try changing a denominator and undoing the edit with `Ctrl+Z`. Avoid **Keep Text Only**.

- The two WPS options are independent, off by default and available in all three modes. You can enable both. TeXHop prepares the selected formats locally without requiring Microsoft Office.
- PowerPoint also reads the added presentation format. It can change equation alignment and leave some expressions such as `\phantom{x}+a` as LaTeX. For the default PowerPoint behavior, turn off WPS Presentation compatibility and copy again.
- The presentation format preserves table contents as rows and tab-separated cells within the text box. PowerPoint's default paste may create separate table objects. Split long passages across slides if text overflows or shrinks to fit.
- Paste, edit, undo, save and reopen were tested in PowerPoint 16.0.20625 and WPS Presentation 12.1.0.29158 for Windows. Other versions, templates and online editors can behave differently.

## Paste into WPS Writer

Open **π → Settings → General** in the Windows tray. Select **Enable WPS Writer compatibility** and click **Apply**. This option is off by default. Copy a passage again, wait for conversion, then press `Ctrl+V` in the document body. Click inside a fraction or exponent to edit it. Avoid **Keep Text Only**.

- The option applies to manual, automatic and next-copy conversions. Changing it leaves the current clipboard alone. Clear the checkbox and copy again to return to the default output.
- TeXHop prepares an additional document with editable equations locally, without calling Microsoft Office. The HTML for Word and OneNote and the original text remain available. Verified web equations can be converted for WPS even if they are already MathML.
- If some equations cannot be represented, WPS gets their verified LaTeX in place. Other successful equations remain editable. **Last conversion details** shows counts and the first issue. If a failed equation has no verified source or no equation can be prepared, the entire conversion stops and leaves the clipboard unchanged.
- If writing the WPS format fails after HTML and text were written, use **Restore original clipboard** before copying again. Try a smaller section.
- Paste, edit, undo, save and reopen were tested in WPS Writer 12.1.0.29158 for Windows. Other versions and web editors may behave differently. Complex styling, fonts and spacing can vary.

## Quick start

**Microsoft Store edition**. Open TexHop from Start. Quick start appears on first launch. Find π in the notification area after closing it. The editions keep separate preferences. Only one instance runs per session, so exit the other edition from the tray before switching. You can edit other settings while Windows checks or changes sign-in startup. If the state is unknown, select **Retry**. Closing the window or a timeout may leave a submitted change in effect. Check the refreshed state or visit **Settings → Apps → Startup**.

On the first regular launch, a tray notification can take you to **Quick start**. You can always open it from the π menu. **Try once** prepares the next copy for 30 seconds. You can also choose automatic or manual mode. Closing the page leaves your mode unchanged. Silent startup skips the guide. People upgrading without saved preferences may see one invitation.

With **Start when I log in to Windows** and **Automatic conversion** enabled, TeXHop can convert your first copy after sign-in. If the tray says it is retrying clipboard monitoring, your setting stays on. You can use **Convert current clipboard** in the meantime. Once monitoring resumes, automatic conversion starts with the next copy and leaves earlier content alone.

## Try your first conversion

1. Save the standalone EXE in a permanent folder or extract the ZIP. Run `TeXHop.exe`. If another version is running, exit it from its tray menu first. Exiting clears its in-memory restore copy.
2. Find **π** in the Windows notification area, including hidden icons. Click it and enable **Automatic conversion**. The icon turns purple. Only new copies are processed.
3. Use the code block’s copy button. If unavailable, copy just the two lines from a plain text editor. Selecting a formatted code block can trigger code protection.

```text
The magnetic field at a distance d from a wire carrying current \(I\) is
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

4. Press `Ctrl+V` in the body of a Word document. Try editing the denominator. Paste into Notepad to see the original text.

To preserve formatting, select the formatted passage itself. Some **Copy response** buttons provide only Markdown. TeXHop can reconstruct formatting marked in the text, but it cannot recover styles missing from the source.

Automatic mode and **Convert next copy** prepare the engine with a built-in example. This does not read the clipboard or use up the one-time conversion. A new copy invalidates pending results.

## Tray menu

Right-click the tray icon for the menu. Left-click to bring back the most recently used open window. Changing automatic mode from the tray or with a hotkey updates Settings without discarding other edits.

| Command | What it does |
|---|---|
| Automatic conversion | Processes eligible copies while enabled. The default is off. Your choice survives a restart. |
| Convert current clipboard | Tries to convert the current copy, even if its source is outside your filter. Privacy checks still apply. |
| Convert next copy | In manual mode, the first observed external clipboard change within 30 seconds uses the opportunity. This includes plain text without math and copies from filtered apps. |
| Skip next copy | In automatic mode, this replaces Convert next copy. Copy once within 30 seconds to keep the source formats. Automatic conversion continues on subsequent copies. |
| Last conversion details | Shows the outcome, format, equation counts, time and first issue when available. The source app name appears only if verified. |
| Restore original clipboard | Restores the last available original text and HTML. Undo and paste again to change an existing note. |
| Pause conversion | Stops conversions for this session. Restore remains available until you copy something else or exit. Resuming skips copies made during the pause. |
| Diagnostics | Start or stop a timed session, inspect records, clear them or export a selection. |
| Settings | Set WPS Writer and Presentation compatibility, language, appearance, notifications, sources, shortcuts and startup. Choose **Apply** or **OK** to save. |
| Quick start | Review copying, pasting and restoring. Try a single conversion or choose your mode. |

Green indicates manual mode, purple automatic mode, blue a pending one-time conversion or skip, orange work in progress and gray a pause. Red indicates a problem. If a restore could not be verified, copy again from the source.

### Keep the original formats once

While taking notes in automatic mode, you may want to paste a passage into another editor with all its original formats. Before copying, right-click **π → Skip next copy** or press your assigned hotkey. The icon turns blue. Hover over it or open the tray menu to see when the pending skip expires. Copy within 30 seconds and paste as usual. The tray shows “Copy skipped” and automatic conversion stays on.

- Press the same shortcut again or choose **Cancel skip of next copy** to cancel. The pending skip also ends on timeout, pause, mode change, changes to source rules or WPS compatibility, or exit. TeXHop leaves previous copies alone.
- The first observed external clipboard update counts, including ordinary text, images and copies from filtered apps. Duplicate notifications and TeXHop’s own writes and restores do not count. Windows may combine rapid updates. Check the tray to confirm the skip.
- TeXHop skips automatic reading and writing for that update. You can no longer restore the previous copy. If you change your mind, choose **Convert current clipboard**. Pause conversion before handling confidential material.
- Skipping cancels a diagnostic capture still waiting for a copy. Completed captures stay available. You can authorize a new capture when the skip ends.

## Appearance and notifications

In **Settings → Appearance and notifications**, choose System default, Light or Dark and select how often you want notifications. **Apply** saves your changes and keeps Settings open. **OK** saves and closes it. **Cancel** discards unapplied changes. High contrast uses system colors. Windows controls its own menus and file dialogs.

- **Smart** keeps fast successes quiet. Once equations are detected, a task taking at least 200 ms can show a wait tip followed by confirmation.
- **Every conversion** also confirms fast successes.
- **Issues only** keeps normal progress and success messages in the tray.

All three modes flag retained source, formatting changes and confirmed formula errors. Ordinary text, filtered copies and outdated tasks stay silent. Important restore warnings always remain enabled. Ready to paste means the clipboard was updated. The destination app controls how it imports the content.

## Settings

Right-click **π → Settings**. Use `Ctrl+Tab` and `Ctrl+Shift+Tab` to switch tabs, or the arrow keys when the tab strip has focus. Each tab keeps its unsaved changes. When a hotkey field has focus, press `Tab` to leave it before switching tabs.

- **Display language** is under **Settings → General**. Select **System default**, **简体中文** or **English**. Under the system option, a Chinese display language selects Simplified Chinese. Other languages select English. Applying a change updates the interface immediately. Your copied text and equations stay in their original language.
- **Sources** filters the copying application by executable file name. An allowlist accepts only listed applications. A blocklist excludes the listed ones. All websites in one browser share its rule. For an unrecognized source, try manual conversion.
- **Hotkeys** are unassigned by default. In **Settings → Hotkeys**, enter a shortcut or choose **Use suggested shortcuts**, then **Apply**. The suggestions use `Ctrl+Alt+Shift` with **M** to convert, **R** to restore, **P** to pause or resume, **A** to toggle automatic conversion and **S** to skip the next copy or cancel a pending skip. If a key is in use, change or clear it.
- **Start when I log in to Windows** applies to the current account. If updating startup fails, saved changes to automatic conversion, app filters and shortcuts stay in effect. You can retry startup on its own or change other settings back and apply them again. If you move the portable edition, use **Fix path** in General. Disable sign-in startup before removing the portable edition.

## Copying from Firefox, Office, or chat input boxes

When you copy plain text containing equations from Firefox, TeXHop does not read the attached source URL marker. That marker alone will not trigger a confirmation prompt.

When you copy LaTeX from OneNote or Word, TeXHop checks the HTML selection against the plain text. Matching selections without apparent objects can convert even with private formats, metafile previews or styled RTF. TeXHop also checks supported QQ and WeChat text copies against the original.

- If automatic or one-shot conversion kept the original, choose **Convert current clipboard**. The prompt identifies the content at risk, such as images, embedded objects, custom emoji, styling or other formats. Choose **Convert text and equations** only if that is all you need. **Cancel** has initial focus. Press Enter with that focus, press Esc, copy something else, pause conversion or wait 60 seconds to cancel.
- **Restore backed-up content** recovers only text and available HTML. Both automatic and manual conversion can lose app-specific formats. To recover them, choose **Skip next copy** or pause conversion, then copy again from the source.
- You may see two `TeXHop.exe` processes. The clipboard reader exits when idle. If a read times out, try again when the source app responds.

## Reading the result

TeXHop handles `\(...\)`, `\[...\]`, `$...$` and `$$...$$`. A web selection can also contain an explicit source in its HTML. The application checks the selection against the text, keeps supported existing MathML and removes duplicate visual copies of the same equation.

- **Rich text** preserves supported headings, emphasis, lists, tables and local highlights. A partial ordered list can retain its numbering when the source includes sufficient context.
- **Left as LaTeX** means another equation converted successfully, but one or more could not be parsed. Those expressions remain in place as source text.
- **Reformatted from plain text** means the text and equations were accounted for, but some original styling could not be retained.
- **Clipboard unchanged** can indicate inconsistent sources, conflicting signs or scripts, an incomplete selection, unsupported formats or no successful conversions.

Hover over the tray icon or open **Last conversion details**. The tray menu shows only registered shortcuts. If another app has claimed a shortcut at startup, the others remain usable. Once the combination is free, reopen Settings and choose **Apply** to retry, or change or clear the shortcut.

Applied hotkeys work while viewing Diagnostics, details or Settings. Skip next copy only works when automatic conversion is on and running. Hotkeys are suspended during key entry, applying settings, Quick start, export and file selection. Suppressed commands never run later. Restore always applies to the current valid clipboard, regardless of the diagnostic row selected.

If the main settings cannot be read, only manual conversion is available. Automatic conversion, one-shot conversion and original capture stay off. Opening Settings retries the read. Review your filters, mode and shortcuts, confirm in **Sources** and apply. If the file is still unreadable, confirming and applying replaces it with the displayed settings. Changing only the language or closing the window preserves your filters.

If TeXHop cannot read `skip-key.v1`, the Skip shortcut is inactive for this session. Changing other settings preserves its saved binding. When the file is accessible again, restart TeXHop or assign or clear the shortcut in Settings.

Appearance, notification preferences and the guide flag are stored in `appearance.v1` alongside the existing settings. A missing or invalid file falls back to System default and Smart.

**Aligning equals signs in OneNote.** Put all the steps in one `aligned` environment and place `&` before each equals sign you want to align, as in `\[\begin{aligned}I&=a+b\\&=c\end{aligned}\]`. If a previous version centered each row separately, copy from the original source and paste again after updating. Existing notes stay unchanged.

**Copying a derivation across OneNote paragraphs.** If each line is a separate paragraph, put `\[` and `\]` in their own paragraphs and select both along with the entire `aligned` environment. TeXHop checks consecutive plain paragraphs against the original text to distinguish line breaks from automatic wrapping. Keep blank paragraphs, code, links, images and existing Office equations outside the formula. Avoid spanning list items or table cells. If the selection cannot be verified, TeXHop leaves the clipboard unchanged.

TeXHop checks HTML subscript and superscript styles. Plain `x2` stays literal. Verified KaTeX roots, vectors and matrices retain their math structure without the duplicate drawings.

**Celsius and Chinese punctuation** can appear directly in equations such as `\(25℃\)` and `\(A、B、C\)`. TeXHop preserves `℃` and `、，。；：！？` as written. Use ASCII characters or LaTeX commands for mathematical brackets and operators.

### Equation labels and numbers

Copy each example with its opening and closing equation delimiters.

- `\(v_{入口}+v_{a出口}\)` keeps Chinese characters in subscripts. Use `\text{…}` for prose elsewhere in an equation.
- You can use operators directly in subscripts such as `\(z_{\max}\)` and `\(z_{\min}\)`. For Word and OneNote, TeXHop groups the signs with their coordinates in `\((p,-q,-r)\)` and keeps the parentheses together in `\[\int(\underbrace{x+y}_{u})\,dt\]`. If you see misplaced signs or uneven parentheses in an older note, copy and paste again from the original source. Updating TeXHop leaves existing notes unchanged.
- `\[a+b=c\quad\text{①}\]` keeps the circled number. Use ① through ⑳ inside `\text{…}`.
- `\[A\underset{\text{back}}{\overset{\text{forward}}{\rightleftharpoons}}B\]` puts “forward” above the arrow and “back” below it. You can also use `\overset`, `\underset` or `\stackrel` for a single label.

## Copying from AI conversations

- Select complete paragraphs for headings and lists. Include the entire fraction, root or matrix. If the original selection cannot be verified, try Markdown from **Copy response**.
- For a multi-line display equation in a list, copy the item number or bullet along with the equation. TeXHop checks the list indentation on each continuation line and preserves spaces and line breaks inside the equation.
- Select the whole table when copying equations in a table. When **Copy response** provides both Markdown and HTML tables, TeXHop checks the text and equations in each cell and keeps the HTML layout. With tab-separated text it also checks empty cells, numeric values and equation positions. Missing columns, shifted equations and conflicting signs or list numbers block conversion.
- When merged cells or line breaks within cells make the layout uncertain, automatic and one-shot conversion skip the copy. If every equation matches and no other conflict remains, manual conversion may offer **Use Unicode text**. Check the original first. Conversion from the Unicode text may lose tables, layout, images and extra formats. Cancel is the default. Copying again or waiting 60 seconds cancels the request. Confirmation grants no diagnostic capture permission.
- A KaTeX selection can include visual text, a math tree and a source annotation for one equation. TeXHop checks these together. If a page removes drawings, complete delimited source helps verify the remaining structure. Elements marked `role="math"` can also provide `data-latex` or `data-tex`. Conflicts leave the clipboard unchanged.
- The same six complex equations have been checked as Markdown, KaTeX, native MathML and HTML source fields. Files generated from Markdown and KaTeX passed import, editing, undo and reopen checks in Word for Windows. The maintainer reports successful use with Codex desktop, ChatGPT, DeepSeek and Gemini on the web, and pasting into Word and OneNote. Qwen Chat and Qwen Studio may have compatibility issues. Results depend on the selection, browser and Office version.

## Reporting a problem

For a single task, open **Last conversion details** before copying anything else. Choose **Show technical details** for the stage and reason codes. The total includes queue time. Technical details show any measurable wait. A dash indicates a stage that did not run. Choose **Export report** to preview the current result even if recording was off.

For a sequence of tasks, open **Diagnostics** in the tray and start a 15-minute session. Reproduce the issue. The session continues after you close the window. A check mark appears in the tray menu. Recording leaves your conversion mode and filters unchanged. Select a row for advice. Use the arrow keys to move through records or Ctrl and Shift to select several for export. Choose **Show details** to see timings and reason codes. Records cannot restore clipboard content.

The list identifies results such as **Read timeout**, **Protected** and **Source filtered**. Other read or write failures can appear as **Check result**. For a **Partial conversion**, select the row to see which equation caused the first problem.

Recording is off by default. Each session runs for at most 15 minutes. Up to 200 summaries from the last 15 minutes stay in memory, with the oldest dropped first. Stopping retains unexpired rows. Confirming **Clear records** discards the summaries and any captured original. An active recording session continues. Exiting clears them and recording stays off on restart.

Choose the paste target and observed issue if helpful. A successful write means the clipboard was updated. Only the target app can confirm the paste. The preview freezes your selection. Review it, then choose **Save as** to save a local ZIP. You can cancel a save before the final file replacement. Saved files stay under your control. TeXHop never uploads them.

- Standard reports contain versions, target and symptom choices, processing stages, format categories, counts, timings and reason codes. They may include the WPS output status and counts. They exclude original text and equations, URLs, source app names, paths and source filters.
- **Extended report** generates new text and equations from categories and counts. It includes only synthetic cases whose results match on replay. Otherwise you receive the summary. Replay cannot confirm the original page or Office import.

During a session, choose **Show details** for the listener state and counts for notifications, ignored updates, submissions, queue replacements and completions. You can export the session even if no job ran. Windows can combine notifications. Manual mode normally does not listen for automatic conversions.

### Capturing one original input

1. In **Diagnostics**, select **Capture once**. Read the notice and grant permission. This is separate from 15-minute recording and is off by default.
2. Copy again within 60 seconds. In manual mode, also choose **Convert current clipboard**. Automatic and one-shot mode keep their usual behavior, including the 30-second one-shot limit. Capture can include text without math, existing equations and failed conversions. App filters always apply to capture. Manual conversion is still available for unknown or filtered sources, with no original retained by Diagnostics. Protected content also blocks conversion. Rejection or replacement ends the authorization.
3. Wait for **Original ready**. Closing Diagnostics does not cancel capture. One completed capture stays in memory for five minutes. Copying again does not replace it. It cannot be used for restoration. Choose **Discard original** or **Clear records** to remove it early.
4. Select **Review original**. Choose text, original HTML, format names and any generated HTML, WPS Writer or WPS Presentation files. Select a file to inspect its pages. Replaying rich text usually requires both text and original HTML. Generation and clipboard delivery are reported separately.
5. Review the selection, check the agreement and use **Save as**. Changes require fresh confirmation. If you cancel the file picker or saving fails, retry before the original deadline. Saving successfully, quitting or expiry clears the capture. A save already submitted can finish.

**Original reports can contain private data.** Complete HTML may contain unselected content, URLs, comments and hidden attributes. Other attachments may also contain the text. Format names may identify the source. There is no automatic redaction. Save the unencrypted ZIP locally outside synced folders. Share privately with a trusted recipient. Never post an original report to a public issue. The ordinary export continues to use sanitized summaries and optional synthetic cases.

## Troubleshooting and privacy

- An immediate paste may arrive before TeXHop finishes. Undo that paste, wait for completion and paste again. TeXHop does not intercept or simulate keystrokes.
- Paste into normal body text. Try **Keep Source Formatting** if the target drops styles. Word on Windows has imported editable equations in tests. OneNote behavior may vary by version.
- Use `\lvert x\rvert` or `\lVert x\rVert` for vertical bars in Markdown tables. Files, standalone images, dedicated math formats, protected content and missing Unicode text can cause a skip. Extra formats that cannot be verified may require confirmation.
- Code samples stay literal even if the page labels them as math. TeXHop skips a conversion if a web equation would lose surrounding text or an image, or if visible subscripts or superscripts conflict with the source. Try copying a smaller selection.
- Split large copies into sections. Limits include 500 equations, 30,000 UTF-8 bytes per expression, 1 MiB of input text, 8 MiB each for the HTML fragment and each optional WPS package and a two-second conversion budget.
- Automatic mode reads eligible clipboard data to detect equations. TeXHop does not check enterprise identity. Pause conversion before handling confidential material. A pending confirmation can hold a separate copy for up to 60 seconds. Only the latest original can be restored. The standard recording contains no copied content. A new external copy, successful restore or exit clears the recovery backup. A separately authorized original capture has its own five-minute limit. Browser source tokens are not restored. Windows clipboard history and other clipboard managers operate independently.
- Preferences live in `%LOCALAPPDATA%\TeXHop\settings.v1`. The skip hotkey uses `skip-key.v1` and starts unassigned after upgrading. A missing or invalid file or a duplicate binding leaves the other four shortcuts intact. Language is saved separately in `language.v1`. WPS Writer and WPS Presentation use `wps.v1` and `wpp.v1` respectively. A missing or invalid file turns off only that option. These files contain no clipboard text. TeXHop requires no administrator privileges, external runtime or online service.

Copyright © 2026 Leafuke · [Third-party notices](THIRD_PARTY_NOTICES.md)

## Updates and removal

**Store edition**. Microsoft Store manages updates. Exit from the tray and uninstall TexHop under Apps in Windows Settings to remove its local preferences and startup task. Reports you saved elsewhere are separate.

**Portable edition**

This build is unsigned. Check the file’s SHA-256 against the release checksum list. Exit the previous instance before replacing TeXHop.exe. Keep the same name and folder. After moving the program, repair sign-in startup in Settings if necessary. To uninstall, disable sign-in startup, exit and remove the application files. To reset preferences, also remove %LOCALAPPDATA%\TeXHop. Reports you saved elsewhere are separate.

The tray’s **About and licenses** dialog includes the privacy statement and Apache License 2.0 offline. Its links open GitHub in a browser. See the [privacy statement](https://github.com/Leafuke/TeXHop/blob/main/PRIVACY.en.md) and [license](https://github.com/Leafuke/TeXHop/blob/main/LICENSE).
