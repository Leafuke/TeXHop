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

修复缺陷时用最小脱敏样例覆盖触发条件和邻近反例。选区问题应同时提供 HTML 与 Unicode，加入中文、表情和实体，再故意交换公式或截断边界。比较原始文本和恢复后的字节，避免只比对渲染结果。

新增原生用例时检查 [CTest 注册](../CMakeLists.txt)。新增内嵌样例时同步[资源编号](../resources/ids.h)与[测试资源](../tests/fixtures.rc)。修改脚本后重建原生目标，验证 Node 和实际 QuickJS 宿主两条路径。

T84–T87 覆盖 HTML 上下标和跨样式定界符、KaTeX 图形及六式恢复。[富文本六式](../tests/fixtures/complex-katex.html)由内置 KaTeX 从 [Markdown 六式](../tests/fixtures/complex.md)生成，Node T86 对比每个字节，并验证图形被替换时拒绝写回。

## 双语和状态验证

T69–T71 覆盖正负号和脚标冲突、重复公式及部分转换序号。T76–T78 检查语言偏好隔离、双语文案格式、三种模式的转换和恢复一致性。T79–T80 检查选区列表编号、段落间距和合并单元格。T81–T83 检查最近一次结果、过期任务、来源过滤和恢复告警。

交互构建的 `texhop_settings_test.exe --hidden` 使用临时状态，对离屏窗口切换语言并检查真实控件文字。按 96、144、192 逻辑 DPI 测量字体和可用空间，并在当前目录生成设置与详情截图。建议在 `out/verify/` 下的测试目录运行。此检查不改变系统缩放，真实跨屏移动需另测。

T88–T92 使用伪剪贴板、可控时钟和临时目录检查受保护输入、缺失阶段、限时记录、脱敏与降级、写入失败清理、取消和 200 条上限。离屏测试在当前目录额外生成诊断中心、技术详情和预览截图及两个合成 ZIP，务必使用独立的 out/verify/ 子目录。核对 ZIP 每个条目的内容和 CRC，解压后用下方的重放命令检查 cases/case-001。若存在 expected.json，工具逐字节比对本版本生成的结构化预期，差异返回 8。此项不涉及真实剪贴板。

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

## v0.9.1 发行回归

- T107 使用固定的 v0.9.0 脱敏配置字节验证自动模式、应用范围、快捷键、语言、主题和首次启动标记。
- Node 测试读取两种语言首页和使用指南中的同一段示例，验证纯文本生成一行内、一独立公式及完整分母，模拟 pre/code 选区应跳过。
- 交互构建的 `texhop_settings_test.exe --hidden` 会逐页核对关于窗口的双语隐私、Apache-2.0 和第三方文本。只在独立验收目录运行，避免覆盖截图。
- `texhop_settings_test.exe --login-test` 仅对临时注册表树执行添加、路径变化、修复及删除，不注册全局快捷键，不操作实际启动项。
- [发行指南](RELEASING.md)列出安装比对及清单验证步骤。用错误标签和更改过的临时副本分别验证打包、哈希校验能拒绝错误。不要修改原始附件。
