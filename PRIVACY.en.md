# TeXHop privacy statement

Applies to TeXHop v0.13.0 for Windows

## Clipboard

TeXHop starts in manual mode by default. It reads content for conversion when you request a manual conversion, arm the next copy or enable automatic conversion. Automatic and one-shot modes check your source app rules first. Manual requests bypass those rules. All modes check format and protection flags. Detecting equations may require reading ordinary text. Pause conversion before handling confidential material.

With Skip next copy, TeXHop checks the clipboard version and owner to identify the first external update it observes within 30 seconds. It skips automatic reading, capture and writing for that update. This cancels any capture still waiting for a copy. A timed diagnostic session can count these skips. The pending skip clears on exit.

TeXHop processes Unicode text and eligible HTML selections locally. It can read and convert those representations automatically even when unfamiliar formats accompany them. TeXHop does not read the contents of unfamiliar formats or republish them during conversion or restoration. It updates the current clipboard while keeping the original plain text available. For restoration, it retains at most the last successful conversion's original text and supported formats in memory. These may include page origin information. You can restore while paused. A new observed copy, a successful restore or exiting invalidates the backup. TeXHop does not build a clipboard history. Windows clipboard history, cloud sync, destination apps and clipboard managers can retain content independently.

A read-only helper may start from the same EXE. The processes use anonymous local shared memory for the current request, source rules, executable name, eligible text and HTML. The reader can compare supported chat and rich-text copies in memory. Chat-specific payloads and RTF copies are excluded from diagnostic reports. TeXHop does not query enterprise data identity, back up enterprise markers or republish them. A marker alone will not stop text processing. Pause conversion before handling sensitive material.

WPS Writer and WPS Presentation compatibility are off by default. For each enabled format, TeXHop packages text, supported links, editable equations and any retained LaTeX in memory. It writes this document data to the system clipboard alongside HTML and the original Unicode text. Generation requires no office suite or disk file. Backups, standard reports and extended reports exclude these packages. You can opt into saving them in an original diagnostic report after authorizing one capture.

A manual text-only request can hold one pending snapshot and result for up to 60 seconds. Cancelling, pausing, copying something new or quitting invalidates the pending request. After confirmation, restoration covers only backed-up text and available HTML. App-specific objects cannot be restored.

## Settings and diagnostics

The files settings.v1, skip-key.v1, language.v1, appearance.v1, wps.v1 and wpp.v1 hold preferences such as mode, source app lists, shortcuts, language, appearance and WPS compatibility. They contain no clipboard text. The app picker can list local processes.

The Microsoft Store edition of TexHop stores preferences in the current user's package LocalState folder. Sign-in startup is off by default and uses a Windows startup task when enabled. The portable edition stores settings under %LOCALAPPDATA%\TeXHop and adds a command to the current user's Run registry key if you enable sign-in startup. The editions keep separate preferences and do not automatically import settings from each other.

Last conversion details may show the source executable name. Diagnostic recording is off by default. When enabled, it keeps up to 200 summaries in memory for up to 15 minutes. You can clear them after stopping. Exiting clears them. A report can contain OS and app versions, formats, counts, timing, reason codes and selected paste targets and symptoms. Extended samples are synthetic. Standard and extended reports exclude copied text, original equations, source app names, URLs and local paths. Session statistics can include listener state, notification counts, replaced jobs and relative times.

Diagnostic summaries can show whether WPS output was requested and written, how many equations it contains and how many additional equations were kept as LaTeX.

## Single capture of original data

Capture is off by default. You can authorize one capture in Diagnostics. It waits up to 60 seconds for a new copy and follows normal conversion. It can retain text with no equations, HTML without matching plain text, failed inputs, full page context and clipboard format names. Every capture requires an identified source allowed by your app filters and all protection checks. Manual conversion of an unknown or filtered source remains available. Diagnostics keeps no original, inventory or generated output for that copy. An unreadable app policy disables capture. It never fetches the contents of unknown formats. A rejection or read failure ends the authorization.

One completed capture stays in memory for up to five minutes, even after you close the window, copy again or restore the clipboard. Discard it or clear diagnostics at any time. A successful save, expiry or exit releases the capture. A background save submitted before expiry may finish.

You choose each attachment and confirm before saving. There is no automatic privacy scan or redaction. HTML may contain unselected text, hidden attributes, URLs and comments. Even with the original text unchecked, HTML and WPS outputs may contain text and links. Format names may identify the source. Review each item and share only material you have permission to disclose.

The ZIP is unencrypted. Choose a local folder that does not sync. Share privately with a trusted recipient. Never attach it to a public issue. Clearing a capture does not delete saved files. Other software may sync or back them up.

## Network and removal

Conversion works offline. TeXHop sends no telemetry and does not upload reports. Choosing the project, guide or feedback links opens GitHub in your browser. The browser and site have their own privacy practices. Review reports before saving or sharing them. Use sanitized examples in public issues.

Exit from the tray first. Uninstalling the Store edition in Windows Settings removes its local package settings and startup task. For the portable edition, disable sign-in startup before removing the program and delete its settings folder to erase preferences. Manage saved reports, pasted notes and system clipboard history separately.

For privacy questions, contact Leafuke through the [support page](https://github.com/Leafuke/TeXHop/issues/new/choose). Do not post personal information, clipboard contents or original diagnostic packages.
