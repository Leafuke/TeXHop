# 开发者诊断与离线重放

诊断中心的列表中，选中一行先看处理结果和建议，点击「展开详情」查看耗时、原因码和监听统计。没有选中记录时仍可查看会话统计。列表显示时间用于本机定位，导出时只保留次序和相对时间。切换语言或出现新任务不会把已有选择替换为另一条记录。

「单次捕获」需要单独授权。每种模式都要求来源可识别且通过应用范围。手动转换允许的名单例外只适用于转换。原件资格被拒后，本次授权结束，不保留输入、格式清单和生成的输出。等待期间可取消捕获，原件就绪后才出现「查看原件」和「丢弃原件」。确认清空记录会清除当前摘要、统计和原件，但不停止限时记录。

先看 `summary.json` 的 `schema`、`kind` 和所选现象，再看 `events.json` 的 `state`、`stage`、`clipboard` 和 `input.issue`。例如 `published`、`publish`、`wps-failed` 可以同时成立。此时 HTML 和原文已写回，需分别检查 `wps.written` 和 `wpp.written`，不能据此判断目标应用是否导入成功。

[使用指南](user/README.md#需要重现真实输入时)说明用户如何授权和逐项审核。公开反馈只用合成样例。不要要求用户通过公开 Issue 提供原件。处理获准私下提供的报告时，避免使用同步目录。不要运行包内文件、加载网页或把原件提交到版本库。修复缺陷时另外编写最小脱敏回归样例。

## 重放

开发工具只在交互构建中提供。使用自己编译的 EXE。将已核对的 ZIP 解压到单独目录，传入单个样例目录。

```powershell
cmake --preset interactive
cmake --build --preset interactive --target texhop_selection_test --parallel
.\out\interactive\Release\texhop_selection_test.exe --replay .\out\verify\report\cases\case-001
```

该命令使用固定文件名读取本地样例，按原选项调用转换器。不会读取系统剪贴板、执行报告中的脚本或调用 Office。不要混用工具的 `--inspect`、`--export`、`--convert-fixture` 等真实剪贴板入口。

| 输出 | 解释 |
|---|---|
| MATCH | 当前项的字段或文件匹配 |
| DIFFERENT | 指出的字段、判定或输出字节有差异。跨版本先查预期变更 |
| NOT VERIFIED | 缺少原输入、原输出或可验证条件。部分项匹配时仍可能有其他未验证项 |
| NOT GENERATED | 原任务没有生成该格式 |

返回值 0 表示可执行的比较通过，仍要逐项查看覆盖范围。8 表示差异，9 表示原输入不足或版本不支持完整重放，1 表示缺件、非法包或读取错误。旧合成目录保留 `input.txt` 和可选 `input.cfhtml` 的试跑方式。无预期文件时只显示本次结果，不宣称匹配。

例如一条 WPS 任务含两式，第二式保留源码。重放应显示 `WPS editable=1 additional_literal=1 first=2`。若附带了实际输出，可逐份比对。只附原文的网页任务无法还原样式和选区，工具会明确跳过完整重放。原始 ZIP 也不具备重现系统争用、延迟呈现、应用私有对象、粘贴选项和 Office 导入的条件。

## 包版本 2

- 根目录的 `README.txt` 说明范围和风险，`environment.json` 记录程序版本、Windows 内部版本和体系结构。文件名由程序生成。文本采用 UTF-8。
- `summary.json` 的 `kind` 为 `sanitized` 或 `original`。`target`、`symptom` 是用户选择。`events` 是所选行数。`extended` 与 `synthetic_cases` 分别指请求合成和实际附带的样例数。
- `session` 存在时描述最近一轮限时记录的统计，独立于选中的行数。包含当前模式、是否监听、是否暂停、读取进程状态，以及通知、忽略、提交、排队被替换、完成及超量淘汰数。即使没有任务也能导出。通知会合并。忽略分为未监听或暂停、无效版本或超时、自写、重复或已绑定版本、用户主动跳过。主动跳过计入 `ignored` 和 `ignored_skip`，不生成任务或原件。旧包可能没有 `ignored_skip`。`listener_failed` 表示监听注册失败，`inbox_lost` 是界面收件队列溢出时丢失的结果数，`evicted` 是历史容量淘汰数。队列替换数不能当作任务失败数。
- `events.json` 是所选摘要数组。`ordinal` 是本地记录次序，跳号可能来自未选中或淘汰。`relative_ms` 是相对于本轮记录序列起点的完成收件时间。保留旧记录再次开始时沿用其时间基准。不导出系统剪贴板序号、任务号和本地绝对时间。
- `total_ms` 从任务提交开始，含排队和确认，不含 Office 粘贴。`read_ms` 包含读取重试和可能的确认后复查。`convert_ms` 包含选区准备和转换。`write_ms` 包含写前准备和重试。`confirmation_ms` 表示等待决定。子项 `selection_us`、`engine_load_us`、`script_us`、`validation_us`、`fallback_us`、`prepare_us` 为微秒，校验包含原生文档生成，二次纯文本转换另列。子项已经包含在总耗时内。未测阶段用 null，0 表示执行过但舍入后为零。
- `input` 可以为空。对象中的 `validated` 表示转换结果通过校验。`first`、`conflict`、`literal` 分别标明通用首个问题序号、冲突类别和保留源码数。布局和结构是概括。`first_wps_issue` 与 `additional_literal` 描述 WPS 额外回退。`new_html` 区分新 HTML 与补救时重新发布的旧 HTML。
- 标准报告仅有摘要。扩展报告目录 `cases/case-NNN` 对应从 1 起算的所选行，可能跳号。仅从类别和计数合成，核对已列出的转换字段后才加入。开启 WPS 时还匹配生成选项、数量和首个问题位置。无原文件的旧版合成样例不能验证 WPS。

### 原始报告

每包只有 `cases/case-001`。读取原件时使用 `manifest.json` 的固定清单。每个文件为 `absent`（原任务没有）、`omitted`（未选）或 `included`（必须存在）。`options.json` 记录模式、两项 WPS 开关、纯文字复核、专用数学格式和转换前跳过原因。`expected.json` 是转换预期字段，未进入转换时可为 null。其中 `plain_fallback` 表示尝试过纯文本复核，`plain_eligible` 表示逐式核对通过，`unicode_only` 表示表格位置未完全核实，`manual_confirmed` 仅记录用户的确认动作。确认后仍可能因复核失败而未写回。旧包没有这些新增字段时，不能由尝试或生成结果推断授权。重放可核对候选资格，不能验证历史用户动作。摘要、清单、选项和预期不携带原文。

| 可选文件 | 语义 |
|---|---|
| input.txt | Unicode 原文的 UTF-8 表示，保留换行及定界符 |
| input.cfhtml | 完整 CF_HTML，包含来源可能附带的上下文、偏移和网址，去除末尾终止符和分配器填充 |
| formats.json | 有序格式名称，`incomplete` 表示清单不完整。不采集未知格式值 |
| output.html | 转换产生的 HTML 片段，包含 MathML，不是含偏移头的 CF_HTML |
| output.docx | 本次生成的 WPS 文字包 |
| output.wpp.zip | 本次生成的演示绘图包 |

## 按原因码定位

| 线索 | 先看哪里 |
|---|---|
| 无任务、没有监听、排队被替换 | [托盘与任务提交](../src/app/tray.cpp)、[调度器](../src/core/scheduler.cpp) |
| preflight / protected、missing-text、embedded-content | [预检](../src/core/format_policy.cpp)与[快照](../src/core/clipboard.cpp) |
| source-denied | `read_detail` 区分 source-unknown、source-excluded、source-not-listed、invalid-policy |
| read / reader-failed | [读取客户端](../src/app/reader_client.cpp)的 reader-start、reader-signal、reader-wait、reader-exited、reader-protocol、reader-internal。旧包中的 reader-crashed 不能证明实际崩溃 |
| read-timeout、reader-backoff、busy | 区分读取预算、服务退避与打开剪贴板争用，查看读写重试和读取进程是否重启 |
| selection / source-mismatch、invalid-html、no-math | [选区](../src/core/selection.hpp)、[网页解析](../src/core/rich/selection.cpp)以及输入预检 |
| render、validation、wps-generate | [转换入口](../src/core/converter.cpp)、[校验器](../src/core/validate.cpp)、[原生文档](../src/core/omml/document.cpp) |
| confirmation、confirmation-recheck / stale | [确认逻辑](../src/app/worker.cpp)检查期限、再次读取和版本一致性 |
| publish、restore | 分别检查新格式、原文、WPS 格式与恢复状态。text-only 和 unconfirmed 需要优先排查 |

代码中的完整映射见[剪贴板和读取错误](../src/app/diagnostics.cpp)及[转换错误](../src/core/inspection.cpp)。新增字段应保留旧样例解析，禁止把用户字符串、路径、序号或错误原串放入普通事件。
