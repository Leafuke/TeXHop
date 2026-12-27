# 高级粘贴与六款开源剪贴板工具对随式贴的启发

**建议先防止历史回放被二次转换，再让手动确认框说明本次会保留和丢失什么。** 前一项来自 Ditto、CopyQ 和 TieZ 的共同约定，后一项借鉴 PowerToys 按动作预览的设计。两项都能沿用随式贴现有的快照、离线转换和恢复协议。

| 建议顺序 | 用户遇到的场景 | 建议改动 | 主要取舍 |
|---|---|---|---|
| 先做兼容性决策 | 从 Ditto 选出旧条目，随式贴可能再次转换它 | 将 `Clipboard Viewer Ignore` 纳入读取前检查，见下方对照实验 | 部分历史条目也无法手动补转 |
| 优先做交互 | 手动转换含对象的选区，只看到通用警告 | 显示本次公式数、风险原因和能恢复的格式 | 只用现有摘要，不展示正文 |
| 优先补测试 | 提示已写入，Word 里却仍是文字 | 把再次粘贴、格式选择、恢复失效串成一个验收场景 | 真实 Office 导入需要单独验证 |
| 可选试做 | 自动模式偶尔想保留源应用的全部格式 | 增加「跳过下一次复制」，到期自动取消 | 系统通知可能合并，不能按按键次数承诺 |
| 暂缓 | 动作面板、AI 改写、持久历史、自动代按粘贴 | 仅吸收动作说明、按需预览和隔离测试 | 控制额外读取、焦点误投与正文留存 |

调研基线为随式贴 v0.10.0（`93ee90f`）和指定的 `PowerToys-0.103.3551` 源码目录。抽查 `src/modules/AdvancedPaste/` 下 25 个文件，统一行尾后与 [PowerToys v0.103.3551 对应提交](https://github.com/microsoft/PowerToys/tree/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste) 的 Git 文件对象一致。以下按该版本讨论，功能入口可对照 [Microsoft 使用说明](https://learn.microsoft.com/en-us/windows/powertoys/advanced-paste)。外部软件采用静态分析，随式贴实验使用伪剪贴板。

## PowerToys 的高级粘贴如何工作

高级粘贴让用户指定动作和输出。随式贴需要在目标应用还未知时，让一份复制同时适用于富文本和纯文本。它先发布嵌有 MathML 的 HTML，再发布 Unicode 原文，由目标应用取用。Windows 支持按发布顺序枚举多种表示，目标程序仍有自己的选择规则。[Windows 格式说明](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats#multiple-clipboard-formats) · [随式贴写入与补救](../src/core/clipboard.cpp#L197-L245) · [产品与隐私边界](../PRIVACY.md)

### 分清三条执行路径

| 入口 | 指定版本的实现 | 对随式贴的意义 |
|---|---|---|
| 直接粘贴纯文本 | [原生热键分派](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPasteModuleInterface/dllmain.cpp#L1071-L1138)把工作交给线程。[读取与重写](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPasteModuleInterface/dllmain.cpp#L719-L833)只取 Unicode，关闭后再打开，写纯文本并尝试设置排除监控标志，随后[发送按键](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPasteModuleInterface/dllmain.cpp#L835-L913) | 随式贴转换后再用此动作，若重写成功，用户得到原文，剪贴板中的公式 HTML 也随之消失。排查「公式又变回源码」应先问最后按了哪个快捷键 |
| 窗口、Markdown、JSON 等 | [进程管理器](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPasteModuleInterface/AdvancedPasteProcessManager.cpp#L47-L52)经命名管道发送动作，[应用端](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/AdvancedPasteXAML/App.xaml.cs#L130-L161)分派。[视图模型](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/ViewModels/OptionsViewModel.cs#L712-L790)检查忙碌状态和可用性，交给[执行器](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Services/PasteFormatExecutor.cs#L25-L47)，再决定预览还是写回并粘贴 | 可以共享动作规则。自动监听时若用户紧接着复制 B，应取消尚未提交的 A 并处理 B |
| 命令行 | [输入输出各自互斥，默认使用剪贴板](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.CLI/Program.cs#L364-L433)。[运行时](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.CLI/AdvancedPasteRuntime.cs#L94-L109)也走同一执行器。[原生写入](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.CLI/NativeClipboard.cs#L74-L142)先准备内存，移交后清除本地句柄，失败时释放未移交部分 | 复用转换核心与可替换的输入输出边界。随式贴已有[离线重放工具](TESTING.md#分析和重放选区)和[伪端口](../tests/fake_port.hpp)，优先扩展它们，测试默认不访问系统剪贴板 |

窗口路径用[序号辅助更新预览时间和复用图像](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/ViewModels/OptionsViewModel.cs#L470-L542)。[写回函数](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Helpers/ClipboardHelper.cs#L18-L33)检查结果可用性、调用 `SetContent`，记录 `Flush` 结果后继续发送粘贴。此处未见把原输入版本与提交前版本绑定的检查。可选的[复制当前选区](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPasteModuleInterface/dllmain.cpp#L664-L717)还会尝试 `WM_COPY` 和 Ctrl+C，若没有观察到变化，热键流程继续使用当前剪贴板。随式贴应保留[版本、所有者、格式和取消复核](../src/core/clipboard.cpp#L301-L350)，也不替用户把内容送到焦点可能已变化的窗口。

这里还有两个工程细节。原生纯文本路径使用 `OpenClipboard(NULL)`，同时尝试用空句柄设置排除监控格式。[Win32 文档](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setclipboarddata)明确提示空所有者问题，空数据句柄还有延迟呈现语义。因此不能仅凭这次调用认定系统历史一定排除了内容。命令行路径则显式创建所有者窗口，且有[剪贴板适配器测试](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.Cli.UnitTests/ProgramTests.cs#L128-L147)，更适合作为写入前准备和隔离测试的参考。

### 从动作设计中借什么

1. **动作可用性与执行分开。** [动作表](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Models/PasteFormats.cs#L10-L64)声明输入格式、预览能力、AI 依赖和文案。[可用性判断](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Models/PasteFormat.cs#L16-L25)与[格式相交判断](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Models/PasteFormat.cs#L69-L72)用于筛选。例如 Markdown 接受文字或 HTML。随式贴可让托盘、快捷键和详情共用由暂停状态、有效任务和恢复资格推导的操作说明。不要为刷新菜单额外读正文，也不能凭「有 HTML」承诺可转。
2. **按风险提供预览。** 高级粘贴区分当前输入预览和结果预览。后者通常需动作支持、用户启用、有输出文字且非全局热键，纠错指导模式有例外。[预览分支](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/ViewModels/OptionsViewModel.cs#L749-L781) 随式贴可仅在已有手动降级确认框中预告结果，热键不能绕过授权，正常自动转换保持原有提示节奏。
3. **只在最后一步写系统剪贴板。** 在 AI 编排路径中，[每一步读取上一步的数据包并替换它](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Services/KernelServiceBase.cs#L391-L417)，[缓存命中会重放动作链](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Services/KernelServiceBase.cs#L49-L74)，[只有指定提示可写入缓存，版本不符时舍弃旧缓存](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Services/CustomActionKernelQueryCacheService.cs#L65-L112)。若以后增加 Office 适配步骤，应沿用一次取样、内存转换、一次提交。保持[内置脚本字节码](../src/engine/quickjs_engine.cpp#L194)与[单文档公式缓存](../scripts/convert.js#L150-L167)的边界，避免跨任务保存正文或复用上次的放行结论。

### 公式转换有两处不能直接沿用

- **HTML 转 Markdown 会舍弃数学信息。** [入口优先选 HTML 片段](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Helpers/MarkdownHelper.cs#L18-L26)，[清洗器](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.Core/MarkdownConverter.cs#L15-L63)删除 `sup` 整棵子树、清理样式和空白，符合其[移除脚注的测试](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.UITests/AdvancedPasteTextTests.cs#L114-L121)。但 `x<sup>2</sup>` 会在清洗时失去指数。随式贴应继续按 [CF_HTML 字节偏移](https://learn.microsoft.com/en-us/windows/win32/dataxchg/html-clipboard-format)取[准确选区](../src/core/cf_html.cpp#L158-L181)，并在[核对上下标](../scripts/rich-input.js#L415-L425)后再简化样式。原文与数学树冲突仍应停止。
- **OCR 只给出识别文字。** [Windows OCR 路径](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste/Helpers/OcrHelpers.cs#L19-L41)返回 `ocrResult.Text`，不足以证明分式、根号和矩阵层次。图片仍按[现有对象风险规则](../src/core/format_policy.cpp#L156-L174)处理。云端改写或持久保存原文历史也会改变[当前隐私承诺](../PRIVACY.md)。

## 其他开源项目

选取了能从实现中核对关键行为的六款工具。Ditto、CopyQ 和 TieZ 可以交叉核对 Windows 下的工具约定，Maccy 有一次性忽略的自动化测试，另外两款检查器能解释格式筛选和系统合成。以下按源码可验证性与适用场景选择，未对速度、稳定性或流行度做排名。链接固定到所读提交，建议独立实现。

### Ditto · 历史回放如何避免再次收录

[Ditto（GPL-3.0）](https://github.com/sabrogden/Ditto/blob/a80fd3536bc407cac8cce43b5682022282ace983/LICENSE#L1-L2) [注册 `Clipboard Viewer Ignore`](https://github.com/sabrogden/Ditto/blob/a80fd3536bc407cac8cce43b5682022282ace983/src/CP_Main.cpp#L168-L173)。它在[回放单项记录或关闭多项保存时](https://github.com/sabrogden/Ditto/blob/a80fd3536bc407cac8cce43b5682022282ace983/src/ProcessPaste.cpp#L37-L56)及[恢复备份时](https://github.com/sabrogden/Ditto/blob/a80fd3536bc407cac8cce43b5682022282ace983/src/ClipboardSaveRestore.cpp#L61-L83)附上这个标志，[监听端见到就跳过](https://github.com/sabrogden/Ditto/blob/a80fd3536bc407cac8cce43b5682022282ace983/src/ClipboardViewer.cpp#L249-L269)。普通公式从历史中重新选出时也可能带标志，所以不能据此断言内容为密码，或认定是随式贴自己写的。

随式贴应保留现有的所有者与版本核对。若默认给转换结果也加此标志，Ditto 可能只保留转换前的副本，用户再次选取时会丢掉可编辑公式。建议先处理输入端的标志，维持输出不变。

### CopyQ · 将跨工具约定纳入读取前检查

[CopyQ 的 Windows 后端（GPL-3.0-or-later）](https://github.com/hluk/CopyQ/blob/d2f24b4082aa52955a8ee9cbe9b3ca0ef04d59ae/src/platform/win/winplatformclipboard.cpp#L1-L59)同时识别上述标志和 [Windows 历史及云剪贴板格式](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats#cloud-clipboard-and-clipboard-history-formats)。[项目文档](https://github.com/hluk/CopyQ/blob/d2f24b4082aa52955a8ee9cbe9b3ca0ef04d59ae/docs/security.rst#L47-L63)将前者列为应用约定。[取数路径](https://github.com/hluk/CopyQ/blob/d2f24b4082aa52955a8ee9cbe9b3ca0ef04d59ae/src/platform/dummy/dummyclipboard.cpp#L38-L49)在判定后仍调用 `cloneData`，再标记敏感。随式贴可借用格式识别规则，把停止决定放在读取正文之前。

当前 [Win32 枚举](../src/win32/clipboard.cpp#L95-L117)把该名称交给[格式分类器](../src/core/format_policy.cpp#L22-L61)，落入 `unknown`。[快照读取](../src/core/clipboard.cpp#L78-L132)会先取正文再评估风险，[匹配的纯文字 RTF 副本](../src/core/format_policy.cpp#L160-L173)和[可核对的富文本路径](../src/app/worker.cpp#L291-L299)都可能消除附加格式风险，实际结果见下方对照实验。

### TieZ · 多格式写回和延迟呈现

[TieZ（GPL-3.0）](https://github.com/jimuzhe/tiez-clipboard/blob/a3d3c39c63a2ca9799a826eb8b3c5edc64ed3b74/LICENSE#L1-L4)的 Windows 后端记录了一个与公式直接相关的例子。图片、文字和 HTML 分步写入，文字又从 HTML 提取，历史里出现了数字串和空项。[实现用写入中的计数和结束时的序号识别自写](https://github.com/jimuzhe/tiez-clipboard/blob/a3d3c39c63a2ca9799a826eb8b3c5edc64ed3b74/src-tauri/src/infrastructure/windows_api/win_clipboard.rs#L610-L644)，[监听端](https://github.com/jimuzhe/tiez-clipboard/blob/a3d3c39c63a2ca9799a826eb8b3c5edc64ed3b74/src-tauri/src/services/clipboard/mod.rs#L400-L458)还检查[包括 `Clipboard Viewer Ignore` 在内的标志](https://github.com/jimuzhe/tiez-clipboard/blob/a3d3c39c63a2ca9799a826eb8b3c5edc64ed3b74/src-tauri/src/infrastructure/windows_api/win_clipboard.rs#L646-L669)。随式贴已有[自写、重复通知和已捕获版本判断](../src/app/tray.cpp#L406-L439)，应增加「两次外部复制内容完全相同，夹着自写通知」的回归，继续按版本和所有者判断。

另一个实用细节是[先按名称排除部分 OLE 链接格式](https://github.com/jimuzhe/tiez-clipboard/blob/a3d3c39c63a2ca9799a826eb8b3c5edc64ed3b74/src-tauri/src/services/clipboard/mod.rs#L1268-L1338)，[通过后才调 `GetClipboardData`](https://github.com/jimuzhe/tiez-clipboard/blob/a3d3c39c63a2ca9799a826eb8b3c5edc64ed3b74/src-tauri/src/infrastructure/windows_api/win_clipboard.rs#L716-L748)。注释提到未保存文档和链接生成的副作用，[Excel 问题报告](https://github.com/jimuzhe/tiez-clipboard/issues/291)只能作为复现线索。随式贴应继续只记录未知格式是否存在，新增兼容规则时应标明哪些数据实际读取，避免为追求完整恢复而请求所有 OLE 数据。

### Maccy · 自动模式下只跳过一次

[Maccy（MIT）](https://github.com/p0deje/Maccy/blob/4f63376667ef8f104f3e211d615551b1983df0ef/LICENSE#L1-L5)在 [macOS 剪贴板变化后先更新计数，再消费一次性忽略状态](https://github.com/p0deje/Maccy/blob/4f63376667ef8f104f3e211d615551b1983df0ef/Maccy/Clipboard.swift#L161-L192)，后面才判断格式和应用。[测试](https://github.com/p0deje/Maccy/blob/4f63376667ef8f104f3e211d615551b1983df0ef/MaccyTests/ClipboardTests.swift#L97-L164)同时检查本次无记录、两个开关均已复位，并覆盖文字与忽略标志并存。

纯文本框已经能取回 LaTeX。这个操作主要方便自动模式用户偶尔原样粘贴到富文本目标，保留来源的专用对象。可在[托盘事件处理](../src/app/tray.cpp#L406-L439)中试做「跳过下一次复制」，沿用[单次模式的 30 秒期限](../src/core/scheduler.hpp#L22-L37)。只消费首次观察到的外部新版本，自写、重复通知不消耗。跳过时仍令旧任务、确认和恢复失效，下一次新复制恢复自动转换。Windows 通知可能合并，界面应显示是否仍在等待，并允许取消。

### Simply.ClipboardMonitor · 先判断整次复制，再筛单个格式

[Simply.ClipboardMonitor（MIT）](https://github.com/dbakuntsev/simply.clipboard-monitor/blob/1dd8b03cc01a32e6bf1ad6ace2f92ac028ef5ade/LICENSE.txt#L1-L3)的[历史采集路径](https://github.com/dbakuntsev/simply.clipboard-monitor/blob/1dd8b03cc01a32e6bf1ad6ace2f92ac028ef5ade/Simply.ClipboardMonitor/Views/MainWindow.xaml.cs#L1851-L1895)先在原始格式全集上决定是否接受整次复制，再筛出可取值的格式，最后比较读取前后的序号。它还[独立测试空名单与名单匹配](https://github.com/dbakuntsev/simply.clipboard-monitor/blob/1dd8b03cc01a32e6bf1ad6ace2f92ac028ef5ade/Simply.ClipboardMonitor.Tests/ClipboardFormatFilterTests.cs#L87-L155)。这只描述写入历史的分支，实时查看有单独入口。

随式贴可以据此整理格式策略表，分开列出「整次停止」「仅识别名称」「可限量读取」「可备份恢复」。先判断保护标志，后面即使发现匹配的 RTF，也不能撤销前面的停止决定。遇到[延迟呈现](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getclipboardsequencenumber)，继续用[同次打开内复核](../src/core/clipboard.cpp#L58-L65)，避免把下一条通知当作一定会到来的补救。

### Edit Clipboard Contents · 解释系统补出的格式

[Edit Clipboard Contents（GPL-3.0）](https://github.com/ThioJoe/Edit-Clipboard-Contents/blob/70a3f54a4c99226996a7966ff0c9c19a6b6bdcd7/LICENSE.txt#L1-L2)从[格式转换表](https://github.com/ThioJoe/Edit-Clipboard-Contents/blob/70a3f54a4c99226996a7966ff0c9c19a6b6bdcd7/MainForm.cs#L82-L105)和[枚举顺序](https://github.com/ThioJoe/Edit-Clipboard-Contents/blob/70a3f54a4c99226996a7966ff0c9c19a6b6bdcd7/MainForm.cs#L1302-L1358)推测哪些表示可能由系统合成，用 `AssumedSynthesized` 标记。[Windows 文档](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats#synthesized-clipboard-formats)解释了原始格式与可转换格式的枚举关系。

这一点适合排查「只写两种视图，为什么检查器里有更多项」。建议技术详情区分「观察到」「随式贴写入」「能恢复」三列，只列有限格式类别。推测出的来源只能解释现象，不参与放行，不导出私有格式名、原始字节或网页地址。

## 对照实验 · 同一条历史记录会不会被二次转换

`Clipboard Viewer Ignore` 是工具之间的约定，可表示「这条已经收录」。[Windows 正式定义的三种标志](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats#cloud-clipboard-and-clipboard-history-formats)分别涉及排除监控、是否进入历史和是否允许云同步。随式贴对后两者已有[更保守的读取规则](../src/core/clipboard.cpp#L78-L94)。本实验没有发现这些正式限制失效。

**实验方法**

复用 [Pipeline](../tests/unit/automatic.cpp#L15-L42) 和 [Fake](../tests/fake_port.hpp#L35-L118)，让实际工作线程处理合成的 `$x$`。HTML 为 `<p>$x$</p>`，纯文字 RTF 为 `{\rtf1\ansi $x$}`。比较原版与仅将完整名称（忽略大小写）映射到 `excluded` 的独立构建。每个版本按手动、单次、自动跑 10 种组合，共 30 组对照。下表每格的数字是每次任务读取 Unicode 和 HTML 的合计次数，RTF 与标志读取另计。「发布」只指伪端口报告 `Published`。

| 随 Unicode 一起提供的格式 | 原版 | 实验版 |
|---|---|---|
| Windows 排除监控标志 | 0，受保护 | 0，受保护 |
| `Clipboard Viewer Ignore`，下称忽略标志 | 1，手动等待确认，单次和自动不写 | 0，受保护 |
| 忽略标志 + 匹配 RTF | 1，发布 | 0，受保护 |
| 忽略标志 + 匹配 HTML | 2，发布 | 0，受保护 |
| 仅匹配 HTML | 2，发布 | 2，发布 |
| 近似名称 `Clipboard Viewer Ignore Extra` + HTML | 2，发布 | 2，发布 |
| 忽略标志 + HTML + 禁止历史的 DWORD 0 | 0，受保护 | 0，受保护 |
| 已有未知格式和 HTML，再加大小写混排的忽略标志 | 2，发布 | 0，受保护 |
| 同上，第一次读正文后才加标志并推进序号 | 2，发布 | 2，复核时受保护，未写 |
| 同上，提交重开时才加标志，故意保持序号不变 | 2，发布 | 2，判过期，未写 |

最后两行模拟格式变化。原版将多个未知名称压成[同一个存在位](../src/core/format_policy.cpp#L7-L13)，若之前已有其他未知格式，新增标志可能不改变分类。实验版把该标志独立识别，利用现有的[读后复核](../src/core/clipboard.cpp#L124-L133)和[提交复核](../src/core/clipboard.cpp#L332-L346)终止写回。**标志晚到时无法撤回已发生的读取。** 固定序号是故障注入，未证明真实来源会按此顺序操作。

**建议三种模式一致跳过。** 单凭名称无法判断发送方想阻止重复收录，还是想保护内容。若要与[现有受保护提示](../resources/messages.inc#L107)区分，可另设原因码，显示「来源请求跳过处理」。若仅对自动和单次模式跳过，用户可以手动补转 Ditto 条目，但必须接受手动操作会读取此类内容的代价。无论选择哪种方式，都应继续独立检查 Windows 限制，保持输出不变。若采纳，先把上述组合加入 [T33](../tests/unit/automatic.cpp#L70-L90)、[T109](../tests/unit/automatic.cpp#L767-L790) 和 [T110](../tests/unit/clipboard.cpp#L668-L690)，再同步隐私说明与用户指南。

**验证范围。** 两个构建分别通过全部 138 项默认 CTest。30 组对照单独运行，手动待确认时选择取消。实验源文件、分类器副本、逐项对照表 `comparison.csv` 和测试日志留在本机 `out/verify/clip-research/`。未改产品代码，未使用真实剪贴板，未运行 PowerToys、其他管理器或 Office。实机共存时序、历史收录与粘贴效果仍需验证。

## 下一步如何验收

### 让降级确认说清本次代价

[当前窗口](../src/app/confirmation.hpp#L7-L28)只接收任务号，显示[通用警告](../resources/messages.inc#L263-L271)。[工作线程报告](../src/app/worker.hpp#L16-L37)已有公式数、保留源码计数、风险类别和是否有 HTML。[候选生成](../src/app/worker.cpp#L291-L334)也已完成必要核对。可由托盘按任务号维护一份临时摘要，窗口仍只用任务号查询，切换语言时重新格式化。

> 可转换 3 个公式，另有 1 个将保留源码。选区含对象，继续后可能丢失。恢复仅能取回文字和网页格式。

示例中的数量、风险和恢复范围必须按本次结果生成。没有 HTML 就只写「文字」。不同风险分别显示「附加格式未核实」「可能丢失排版」「含聊天内容」等，不能将未知格式断言为对象。确认后沿用[60 秒时限与重新读取比较](../src/app/worker.cpp#L340-L376)。切换语言应保留当前候选，取消或超时应放弃写入，确认前复制 B 后旧按钮必须失效。

### 把再次粘贴也纳入验收

PowerToys 的[纯文本测试](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.UITests/AdvancedPasteTextTests.cs#L20-L59)先证实目标控件能收到粗体，再分别从三种入口触发动作，最后再做一次普通粘贴。[测试说明](https://github.com/microsoft/PowerToys/blob/3f1f71a756d6d266ae296989dc00d2208ab79870/src/modules/AdvancedPaste/AdvancedPaste.UITests/README.md#L5-L28)还标明哪些历史用例被跳过。随式贴 [T78](../tests/unit/automatic.cpp#L299-L319) 已验证三种模式输出相同且可恢复。建议在[现有 Office 验收](TESTING.md#再验证真实粘贴)中追加以下连续场景。

1. 用含加粗正文、一个分式和上下标的固定样例，先检查来源的 Unicode 和 HTML 预期，再转换一次。在纯文本框与 Word 正文各粘贴两次，分别核对原文逐字符一致、公式可编辑和正文样式。OneNote 单独记录。
2. 恢复后再次粘贴，核对已备份格式。另起一轮，在转换后用高级粘贴的纯文本动作或历史管理器替换剪贴板，验证旧恢复入口失效。记录最后一个写入工具、触发方式和粘贴选项，区分源格式已被替换和目标导入差异。
3. 使用真实剪贴板前先取得当次授权与可替换输入。出现其他外部复制立即停止，不补写旧内容。把内存实验、文件导入和真实粘贴按[兼容性矩阵](COMPATIBILITY.md)分开记录。
