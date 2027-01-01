# 测试指南

先选择能复现问题的最小测试层。默认回归使用仓库内的样例、伪剪贴板和临时配置，无需启动 Word、OneNote 或托盘程序。构建步骤见[开发指南](DEVELOPMENT.md)。

## 定位回归

在仓库根目录按需运行。第一条示例选跑讲义排版、跨模式一致性和工作线程的保护路径。

```powershell
ctest --preset release -R '^(T45|T60|T68)$'
ctest --preset release
node --test tests/js/convert.test.cjs
```

| 改动 | 推荐对照 | 要检查的内容 |
|---|---|---|
| 数学边界和渲染 | [电磁学六式](../tests/fixtures/electromagnetism.md)、T01–T06、T15–T23 | 公式顺序、三处分式、根式、方框、表格末列及转义。只数公式无法发现分母缺项 |
| 选区及排版 | [讲义 HTML](../tests/fixtures/lecture.html) 与[同源文字](../tests/fixtures/lecture.txt)、T45–T56 | 三项列表后另起普通段落。「因此，」为普通字重，从「只有」开始加粗，L 仅出现一次且两侧仍加粗，下一节仍为小标题 |
| 容错与回退 | T46、T57–T60、T66–T68 | 对照普通单式错误、未闭合、来源冲突和预算耗尽。分别检查新转换、保留已有、原位保留源码的数量，以及拒绝时零清空 |
| 剪贴板与调度 | [伪剪贴板](../tests/fake_port.hpp)、T24–T37、T41、T44 | 注入延迟读取、版本变化、写入失败与外部复制。核对敏感路径零正文读取、自写不循环、暂停后恢复、旧备份失效 |
| 复杂公式 | [复杂六式](../tests/fixtures/complex.md)、T61–T65 | 三行对齐点、矩阵九个位置及空格、分段函数左括号与中文条件、积分上下限、矢量与嵌套层级 |
| 公式标注和编号 | T238–T240、[脚本回归](../tests/js/convert.test.cjs)、[原生富文本](../tests/unit/rich.cpp) | 检查两种嵌套次序下的箭头方向和上下标签、中文下标归属、重复圈号及两种 WPS 输出。调换来源、损坏数学树或混入未知字符时，仍应拒绝或原位保留失败式 |
| OneNote 跨段推导和折行 | T241–T243、T109、T239 | 比对混合折行与纯文本的数学树、对齐点、两份 WPS 输出和重复公式次序。模拟三种入口的写回与恢复。验证截断、符号冲突、普通跨段文字、隐藏对象和单元格边界均不会误合并 |
| Markdown 与 HTML 表格、摄氏度和中文标点 | T244–T247、T05、T233 | 对照制表符和 Markdown 两种原文，检查空单元格、错行错列、同格内公式与字面量互换、合并单元格和竖线歧义。核对 `mtext` 中的字符及两份 WPS 输出，模拟三种入口的写回、恢复和冲突时零清空 |
| 列表项中的多行独立公式 | T248–T249、T79 | 对照带列表缩进和无缩进的同一公式，检查换行、命令间空格、正文空格及闭合定界符。验证三种入口保留原文、可恢复，公式冲突时不清空剪贴板 |
| 连续发布失败 | T29、T185–T188 | 伪端口验证两份独立文字块、持续失败、关板失败、合成版本、自动与单次不重入、手动重试及失败时无新恢复资格 |
| 部分保存与名单 | T41、T217–T226、T232、离屏设置 | 检查锁后解锁、冲突第五键、显式清除、登录项失败后撤回和重试、主配置不可读时核对范围、捕获拒绝与额外读取计数 |
| 来源核实和手动确认 | T250–T255 | 逐格核对空列和空行、显示序号、属性错误与代码区换位。测试 Unicode 候选、明确冲突、取消、保护标志、同序号内容变化和确认后恢复 |
| 两种 WPS 包 | T256–T257 | 分别计数换行节点，检查三种换行编码、代码、保留式、零起点、重新指定序号和表格内列表 |

修复缺陷时用最小脱敏样例覆盖触发条件和邻近反例。选区问题应同时提供 HTML 与 Unicode，加入中文、表情和实体，再故意交换公式或截断边界。比较原始文本和恢复后的字节，避免只比对渲染结果。

新增原生用例时检查 [CTest 注册](../CMakeLists.txt)。新增内嵌样例时同步[资源编号](../resources/ids.h)与[测试资源](../tests/fixtures.rc)。修改脚本后重建原生目标，验证 Node 和实际 QuickJS 宿主两条路径。

T84–T87 覆盖 HTML 上下标和跨样式定界符、KaTeX 图形及六式恢复。[富文本六式](../tests/fixtures/complex-katex.html)由内置 KaTeX 从 [Markdown 六式](../tests/fixtures/complex.md)生成，Node T86 对比每个字节，并验证图形被替换时拒绝写回。

## 双语和状态验证

### v0.12.0 原生窗口

```powershell
cmake --preset interactive
cmake --build --preset interactive --target texhop_settings_test
$tool = (Resolve-Path out/interactive/Release/texhop_settings_test.exe).Path
$dir = New-Item -ItemType Directory -Path ("out/verify/ui-" + [guid]::NewGuid())
Push-Location $dir.FullName
try {
    & $tool --hidden
    if ($LASTEXITCODE) { throw "Window checks failed" }
    & $tool --ui-bench
    if ($LASTEXITCODE) { throw "UI timings failed" }
} finally { Pop-Location }
```

- T237 核对四种手动确认风险、单次转换和跳过的本地截止时刻。T42、T105、T232 分别检查启动时部分按键被占用、快速上手屏蔽以及快捷键文件独占时拒绝误报保存成功。离屏用例检查默认取消、按原值重新应用、选项卡首次创建、按需枚举来源、清除和保存快捷键、跨页草稿以及 101 组窗口关闭后的句柄变化。
- 用满 200 条的内存记录检查多选、前部淘汰、整批替换、过期和切换语言。选中内容失效后不能导出替补行。连续 100 次无变化刷新不得重写列表条数、摘要、技术详情或捕获提示。
- 在独立桌面复验 `Ctrl+Tab`、反向切换和快捷键录入。检查等待时的蓝色 π、截止时刻、不同缩放的屏幕之间移动以及高对比度配色。两种模式都要在打开托盘菜单后等到超时，再点取消，确认没有重新进入等待。使用实际剪贴板前遵守下方授权条件。

### 语言及历史回归

T69–T71 覆盖正负号和脚标冲突、重复公式及部分转换序号。T76–T78 检查语言偏好隔离、双语文案格式、三种模式的转换和恢复一致性。T79–T80 检查选区列表编号、段落间距和合并单元格。T81–T83 检查最近一次结果、过期任务、来源过滤和恢复告警。

交互构建的 `texhop_settings_test.exe --hidden` 使用临时状态，对离屏窗口切换语言并检查真实控件文字。按 96、144、192 逻辑 DPI 测量字体和可用空间，并在当前目录生成设置与详情截图。建议在 `out/verify/` 下的测试目录运行。此检查不改变系统缩放，真实跨屏移动需另测。

T88–T92 使用伪剪贴板、可控时钟和临时目录检查受保护输入、缺失阶段、限时记录、脱敏与降级、写入失败清理、取消和 200 条上限。离屏测试在当前目录额外生成诊断中心、技术详情和预览截图及两个合成 ZIP，务必使用独立的 out/verify/ 子目录。核对 ZIP 每个条目的内容和 CRC，解压后用下方的重放命令检查 cases/case-001。若存在 expected.json，工具逐字段比较本版本生成的结构化预期，差异返回 8。此项不涉及真实剪贴板。

T93–T96 对照同组六式的四种输入、整段与局部复制、三模式回读恢复、带数学角色的属性和嵌套 KaTeX。已结构化的单独 MathML 允许免写，使用混排样例检查输出树。当前范围见[兼容性矩阵](COMPATIBILITY.md)。

## Office 验证

### 先检查内存中的格式

```powershell
cmake --preset interactive
cmake --build --preset interactive --parallel
.\out\interactive\Release\texhop_office_probe.exe --check
```

`--check` 只在内存中编码和回读 CF_HTML。需要验证 Word 的 HTML 导入时，在没有打开的 Word 实例且具备桌面版 Word 的环境中，用 PowerShell 7.4 以上运行下列脚本。默认使用临时文件，不写系统剪贴板。

```powershell
pwsh -NoProfile -File tests/integration/Test-WordRich.ps1
```

文件导入脚本同时检查 `complex` 和 `complex-rich` 两组来源。两组均应导入六个公式、零张图片，逐式编辑并撤销，重开后复验。XPS 中前三个等号横坐标极差应不超过 0.2。验证空格、对齐、积分上下限、向量与嵌套根式时保留 Word 版本和实际结构，用于排查版本差异。

### 分析和重放选区

交互构建包含 [texhop_selection_test](../tests/integration/selection_test.cpp)。在仓库根目录运行，工具不会随程序发布。以下命令仅使用合成数据，`--example` 输出可供重放的目录。

```powershell
$tool = '.\out\interactive\Release\texhop_selection_test.exe'
$case = & $tool --example
$case
& $tool --replay ($case[-1] -replace '^Synthetic case: ', '')
```

`--inspect` 和 `--export` 会读取真实剪贴板，须先取得本次授权。两者只读，沿用格式、隐私与版本检查，使用与正式程序相同的 Unicode 和 CF_HTML 选区。摘要包含 UTF-8 选区在 HTML 上下文内的起止位置、布局类别、处理阶段及首个问题。布局只是概括，不代表还原了原始页面。

`--export` 只根据类别和计数生成新的 `input.txt` 与可选的 `input.cfhtml`，放入 `out/verify/case-*/`。结构类别、处理路径、错误和计数重放不一致时仅保留摘要。不要将原文或网页直接写入测试目录。`--convert-fixture` 是单独的真实写入入口，只接收完全匹配的三式测试文本，遵守下方的真实桌面约束。

按 Codex 桌面端、ChatGPT 网页和其他可用网页分别对照选中整段、局部选区和复制回答。把 Unicode 与 HTML 的配对差异、脚本生成结果、实际粘贴效果分开定位。KaTeX 的视觉副本、带注释的原生公式和 Unicode 脚标可用 T72–T75 做离线复验。

### 再验证真实粘贴

真实剪贴板测试会替换当前内容。仅在本次任务已授权、已有可替换输入且没有其他转换程序干预时执行。不要为测试擅自退出用户的常驻实例。遇到新的外部复制立即停止，不把旧内容写回。

- [真实剪贴板工具](../tests/integration/live_test.cpp)和 [Word 脚本](../tests/integration/Test-WordRich.ps1)的 `-Live` 路径需要一次性纯文本标记 `TeXHop-QA-030`。工具只还原标记文字，无法恢复来源程序的额外格式。系统历史可能保留样例。
- 在临时 Word 文档或可丢弃的 OneNote 测试页中分别粘贴原始选区和转换结果。先用默认粘贴，再按需试「保留源格式」。逐式检查能否修改、撤销、保存重开。加长等号左端后检查对齐，在矩阵空单元格填入数字再撤销。
- 区分打开 HTML 文件、受控窗口发布样例和从实际来源复制。记录应用版本、复制方式、粘贴选项和可编辑数量。Word 的结果不能代替 OneNote 的验收。

## 性能与记录

`out/build/Release/texhop_bench.exe` 默认测试直接转换。加 `--pipeline` 或 `--rich` 分别测纯文本和富文本的内存剪贴板路径。真实延迟另用交互构建的 `texhop_live_test.exe --qa-marker` 测量，`--rich-paced` 和 `--rich` 分别对应间隔 300 ms 和无间隔连续复制，均受上述授权与标记条件限制。

区分首笔、重复请求中位数和 P95。常规六式的目标是从观察到更新到写回完成的重复请求 P95 低于 50 ms，Office 导入耗时单独计算。高频轮次同时检查读写重试，避免把系统争用归因于渲染器。

单次运行的报告、截图、计时和日志放在 `out/verify/`。有长期价值的发现优先写成可执行的回归用例。改变设计约束时更新[架构说明](ARCHITECTURE.md)，影响用户操作的限制写进[使用指南](user/README.md)。

T97–T102 对照预热让位、快照绑定、打开重试的分配次数、长段落与精确输出预算、结果积压、报告取消及异步保存。离屏导出测试还覆盖连续切换扩展预览和生成中销毁窗口。反复创建并关闭 51 组设置、详情、诊断和导出窗口，对比 GDI、USER 和进程句柄。长期负载、资源趋势和同机对照见[性能验证](PERFORMANCE.md)。

T103–T106 覆盖独立偏好回退、提示矩阵、热键消息抑制和按键名称。交互构建的 --hidden 路径在临时状态下测试四页设置、快速上手和辅助窗口，检查主题切换后资源用量与中英文文本宽度。诊断包的合成样例可用 --replay 离线复验。真实跨屏、系统高对比度、通知策略与快捷键实按需独立记录。

## v0.12.0 跳过下一次复制

- T229 覆盖重复通知、自写、已捕获版本、序号回绕、取消、超时和版本不可用。T230 用伪剪贴板验证跳过时零打开、零读取、零清空，下一次相同文字仍能转换。T231 验证跳过新复制时取消旧确认。T232 验证独立快捷键文件、旧配置字节、冲突、损坏回退及保存失败回滚。
- T42、T105–T107 检查五项快捷键的注册、重新绑定、屏蔽、显示与升级。T227 检查主动跳过计数。离屏设置测试使用 `--hidden` 和独立验收目录，核对第五项的推荐、清除、自定义、切换语言、暂存和应用，以及等待跳过时禁用开始捕获。
- 经本次授权后再按[真实粘贴约束](#再验证真实粘贴)检查托盘和物理按键。手动模式应显示「转换下一次复制」，自动模式改为「跳过下一次复制」。观察蓝色图标和悬停提示，分别用菜单和快捷键取消，等候超时后复制一次。再依次验证跳过、恢复自动、暂停、模式切换、单次捕获互斥和旧恢复按钮失效。检查录入组合键时不会触发跳过。

## v0.12.0 转换与内存

- Node T233 统计来源整页与片段的解析次数，Unicode 带 Markdown 标记的重试也只解析一次。T234 核对重复公式中第二式的脚标冲突、选区截断、隐藏子树深度和公式数上限。
- 原生 T233–T235 使用实际 QuickJS 和嵌入脚本，核对重试后的对象标志、选区内外文字、非 BMP 字符边界、损坏编码、限额、取消及后续任务隔离。T236 在手动确认时对比已生成的 HTML、两份 WPS 输出及恢复结果，故意保持序号不变替换 HTML 时必须零清空。
- 同机对照与计时范围见[性能验证](PERFORMANCE.md)。使用 `--ipc-idle` 和 `--ipc-stress` 复核读取端空闲回收、后续重建及混合任务资源归属。

## v0.9.1 发行回归

- T107 使用固定的 v0.9.0 脱敏配置字节验证自动模式、应用范围、快捷键、语言、主题和首次启动标记。
- Node 测试读取两种语言首页和使用指南中的同一段示例，验证纯文本生成一行内、一独立公式及完整分母，模拟 pre/code 选区应跳过。
- 交互构建的 `texhop_settings_test.exe --hidden` 会逐页核对关于窗口的双语隐私、Apache-2.0 和第三方文本。只在独立验收目录运行，避免覆盖截图。
- `texhop_settings_test.exe --login-test` 仅对临时注册表树执行添加、路径变化、修复及删除，不注册全局快捷键，不操作实际启动项。
- [发行指南](RELEASING.md)列出安装比对及清单验证步骤。用错误标签和更改过的临时副本分别验证打包、哈希校验能拒绝错误。不要修改原始附件。

## v0.10.0 离线回归

T108 起覆盖记事本附加格式与多段公式、格式名称大小写、微信单独来源标记、聊天文本副本及对象、RTF、确认和过期提交。T110 验证忽略附加标记后仍尊重明确的监控、历史与云同步限制，T131 验证记事本格式组合只需一次打开和一次正文读取。T109 系列覆盖 OneNote 格式清单与合成正文、模拟 Word 的 RTF 和 HTML、未知格式、媒体类型和嵌入对象信号、手动确认、来源冲突和提交前格式变化。T115 还检查附加格式和图元文件标记跨进程传递。读取协议测试用同一测试 EXE 启动真实子进程，子进程只能取得合成数据。注入延迟、崩溃和取消，核对错误分类、重建、退避和后续成功。T105 覆盖浏览设置期间已应用的快捷键和录入期间的屏蔽。

交互构建的 `texhop_settings_test.exe --hidden` 在独立验收目录运行。检查 100 次窗口激活、重复打开、关闭、草稿和托盘命令路由，另做 101 组窗口资源检查。覆盖双语确认窗口、默认取消、主题和逻辑 DPI。离屏测试不验证 Explorer 菜单的真实显示效果。

`texhop_isolated_test.exe --private` 只允许新建且不可见的独立窗口站。读取子进程也要核对桌面和窗口站。创建失败必须停止，不得回退到用户桌面。跨进程性能命令见[性能验证](PERFORMANCE.md)。

## v0.10.0 人工验收

请在可丢弃测试环境中，使用本次授权的示例。保留日常实例、设置、笔记和聊天内容，发现外部新复制立即停止。聊天输入框测试不发送消息。记录版本、来源入口、目标、模式、实际结果和原因码，避免保存原文。

1. 全新配置、已有自动配置、静默登录、重复启动和 Explorer 恢复时，未复制前就操作托盘。左击唤回最近窗口，右击始终显示菜单。核对最小化、遮挡、多屏、Esc、点击菜单外、录键、文件选择、导出和未保存退出。
2. 分别从记事本、QQ 及微信输入框、聊天消息、OneNote、Word、Codex、Chrome、Edge、Firefox、VS Code 或 Typora 复制普通公式及多段混排。分别试自动、单次和手动。粘贴到 Word 和 OneNote 正文，检查公式可编辑、原文视图和恢复结果。
3. 使用测试表情、引用、@联系人、图片、附件、RTF 和 Office 对象。确认风险内容不会自动丢失。手动确认期间取消、换复制、暂停、超时和重复点击，确认新内容保留。受保护数据不能强制转换。
4. 连续复制公式 A、公式 B、普通文字 C。最后只保留 C。已有自写不循环，不消耗单次机会。重复复制相同公式仍可处理。
5. 在独立测试环境中模拟延迟呈现、来源无响应和读取进程异常。确认托盘可操作、过期任务不能清空、系统剪贴板可以重新打开、其他应用可复制、后续转换恢复、退出不留读取进程。首次启动无响应与已完成的取消记录分别调查。
6. 真实六式写回 P95 目标低于 50 毫秒。分别记录冷启动、预热、稳定运行和异常恢复，报告实际系统等待时间。真实写入工具仍要求专用标记和单独授权。

## v0.11.0 的 WPS 复验

- T136–T155 检查数学结构、XML 与 ZIP、对齐点、矩阵空位、符号和单式源码保留。T156–T175 覆盖讲义、原生编号、链接、合并表格、纯 MathML、来源冲突和读取协议。T176–T200 覆盖偏好损坏、三种入口开关两态、写入顺序、资源归属、失效任务、授权、恢复、诊断及退出。
- Node 对比开关两态下的 Word HTML，检查 WPS 的原分列和逐式源码映射。只有经核对的原式可提供源码。不能从裸 MathML 的可见文字推测源码。
- `texhop_settings_test.exe --hidden` 检查常规页开关默认值、未应用草稿、应用与语言切换。核对离屏截图中三个复选框与说明、分隔线和语言下拉框，另查深色主题。

### 先生成离线样例

以下使用 PowerShell 7.4 以上的原生二进制重定向。两个命令均不访问系统剪贴板，不依赖 Word 或 WPS。请在新的验收目录保存输出。

```powershell
cmake --preset interactive
cmake --build --preset interactive --target texhop_office_probe --parallel
$probe = (Resolve-Path out/interactive/Release/texhop_office_probe.exe).Path
$folder = New-Item -ItemType Directory -Path ("out/verify/wps-" + (Get-Date -Format yyyyMMdd-HHmmss))
& $probe --wps laplace > (Join-Path $folder.FullName 'laplace.docx')
& $probe --packet complex-rich > (Join-Path $folder.FullName 'complex-rich.zip')
```

`--wps` 只写出 WPS 格式的数据，适合打开 DOCX 检查结构与排版。`--packet` 通过内存端口提交并按写入顺序导出 HTML、带终止符的 UTF-16LE 原文、WPS 文档和测试标记。外层 ZIP 仅供验收。只把其中的 `wps.docx` 字节用作 WPS 格式，不能把整个验收包当作文档。检查各 ZIP 的 CRC，解析所有 XML，对照数学节点与段落数量。`--check` 仍验证默认的 HTML 输出。

### 演示格式与组合

T201–T216 覆盖演示数据包、向量积分、逐式回退、列表、链接、表格内容、输出上限、已有 MathML、三种入口、恢复、独立偏好和写入失败。设置测试检查两项独立草稿、应用、语言切换与页面可见性。

给同一个内置样例分别传入 `--default-packet`（默认）、`--packet`（仅文字）、`--wpp-packet`（仅演示）和 `--both-packet`（两项全开）。只有开启演示时，外层验收包才包含 `wpp.zip`。其中的原始字节对应 `Art::Text ClipFormat`。核对主绘图部件 `clipboard/drawings/drawing1.xml`、公式数、链接关系和输出顺序。纯 MathML 样例 `native` 在默认模式下应保持原样。

### 客户端检查

按下方真实剪贴板约束用新建的临时幻灯片检查画布、文本框和正文占位符。对比 PowerPoint 默认模式与 WPS 演示兼容模式，分别检查 `laplace`、`complex-rich`、`single`、`fallback` 和 `layout`。注意分母、矩阵空位、积分矢量、表格制表符和前后文。使用两项全开的同一块剪贴板检查 Word、WPS 文字和两款演示应用。保存 PPTX，排除备用预览后检查原生公式，重开后再次编辑并撤销。

遵守[真实剪贴板规则](#再验证真实粘贴)。在仅安装 WPS 的 Windows 测试环境，从空白配置启动单文件版，验证默认关闭，再开启并应用。用临时文档在手动、单次、自动三种模式分别转换同一组正文，在普通正文只粘贴一次。对照 [WPS 验收样例](WPS.md)，逐式检查分母、上下限、指数、空位、向量与对齐点。保存重开后继续编辑，检查零图片。对照开关两态，并在已授权的独立 Word 文档、可丢弃 OneNote 测试页中复核同一份剪贴板。

`texhop_isolated_test.exe --private` 还会在新窗口站检查 WPS 二进制、HTML、原文和恢复结果。窗口站创建失败时该项未验，不可将模拟测试计作系统端口实测。性能参数见[性能验证](PERFORMANCE.md)。

## 单次捕获和诊断重放

T217–T228 覆盖授权失效、迟到结果、三模式无公式输入、保护标志零正文读取、WPS 第二式回退、来源冲突、仅网页、确认复核、独立数学格式、自写、进程协议、零任务导出、标签大小写和分页边界。使用伪剪贴板和注入样例。授权捕获功能本身不代表允许测试者读取真实剪贴板。

按[开发指南](DEVELOPMENT.md)构建后执行以下离线检查。离屏工具生成含合成原件的 ZIP，校验脚本只改独立副本。检查中英文、明暗两套原件预览截图，核对未勾选的文件、单独选择、勾选变更复位同意、单次状态计时和 200 条预览切换。完整包应重放到 WPS 第 2 式保留源码。只附输入、缺原网页、无公式、字段变化、文件损坏等结果见[重放说明](DIAGNOSTICS.md)。

```powershell
cmake --preset interactive
cmake --build --preset interactive --target texhop_settings_test texhop_selection_test --parallel
$dir = New-Item -ItemType Directory -Path ("out/verify/diag-" + (Get-Date -Format yyyyMMdd-HHmmss))
$ui = (Resolve-Path out/interactive/Release/texhop_settings_test.exe).Path
Push-Location $dir.FullName
try { & $ui --hidden } finally { Pop-Location }
pwsh -NoProfile -File tests/integration/Test-DiagnosticReplay.ps1 -Fixtures $dir.FullName
```
