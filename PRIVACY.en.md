# TeXHop privacy statement

Applies to TeXHop v0.11.0 for Windows

## Clipboard

TeXHop starts in manual mode by default. It reads content for conversion when you request a manual conversion, arm the next copy or enable automatic conversion. Automatic and one-shot modes check your source app rules first. Manual requests bypass those rules. All modes check format and protection flags. Detecting equations may require reading ordinary text. Pause conversion before handling confidential material.

TeXHop processes Unicode text and eligible HTML selections locally. It can read and convert those representations automatically even when unfamiliar formats accompany them. TeXHop does not read the contents of unfamiliar formats or republish them during conversion or restoration. It updates the current clipboard while keeping the original plain text available. For restoration, it retains at most the last successful conversion's original text and supported formats in memory. These may include page origin information. You can restore while paused. A new observed copy, a successful restore or exiting invalidates the backup. TeXHop does not build a clipboard history. Windows clipboard history, cloud sync, destination apps and clipboard managers can retain content independently.

A read-only helper may start from the same EXE. The processes use anonymous local shared memory for the current request, source rules, executable name, eligible text and HTML. The reader can compare supported chat and rich-text copies in memory. TeXHop does not save this data in files or diagnostic reports. TeXHop does not query enterprise data identity, back up enterprise markers or republish them. A marker alone will not stop text processing. Pause conversion before handling sensitive material.

WPS Writer and WPS Presentation compatibility are off by default. For each enabled format, TeXHop packages text, supported links, editable equations and any retained LaTeX in memory. It writes this document data to the system clipboard alongside HTML and the original Unicode text. It does not start an office suite or save the generated document to disk. The generated package is excluded from backups and diagnostics.

A manual text-only request can hold one pending snapshot and result for up to 60 seconds. Cancelling, pausing, copying something new or quitting invalidates the pending request. After confirmation, restoration covers only backed-up text and available HTML. App-specific objects cannot be restored.

## Settings and diagnostics

The files settings.v1, language.v1, appearance.v1, wps.v1 and wpp.v1 under %LOCALAPPDATA%\TeXHop hold preferences such as mode, source app lists, shortcuts, language, appearance and WPS compatibility. They contain no clipboard text. The app picker can list local processes. Enabling sign-in startup stores a TeXHop command under the current user's Run registry key.

Last conversion details may show the source executable name. Diagnostic recording is off by default. When enabled, it keeps up to 200 summaries in memory for up to 15 minutes. You can clear them after stopping. Exiting clears them. A report can contain OS and app versions, formats, counts, timing, reason codes and selected paste targets and symptoms. Extended samples are synthetic. Reports exclude copied text, original equations, source app names, URLs and local paths.

Diagnostic summaries can show whether WPS output was requested and written, how many equations it contains and how many additional equations were kept as LaTeX.

## Network and removal

Conversion works offline. TeXHop sends no telemetry and does not upload reports. Choosing the project, guide or feedback links opens GitHub in your browser. The browser and site have their own privacy practices. Review reports before saving or sharing them. Use sanitized examples in public issues.

Disable sign-in startup and exit before removing the program. To erase preferences, delete the settings directory above. Manage saved reports, pasted notes and system clipboard history separately.
