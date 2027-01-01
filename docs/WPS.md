# WPS 文字整段粘贴与公式编辑

v0.11.0 在「设置 → 常规」提供 **兼容 WPS 文字**，默认关闭。应用后重新复制，等待转换完成再向 WPS 文字正文粘贴。Word 和 OneNote 仍可取用 HTML，纯文本编辑器仍可取用原文。转换及打包在本机完成，无需启动办公软件。

WPS 演示使用另一种剪贴板格式。在「设置 → 常规」单独开启「兼容 WPS 演示」。实现及对 PowerPoint 的影响见 [WPS 演示适配](WPS-PRESENTATION.md)。

## v0.11.0 的验证结果

[测试工具](../tests/integration/office_probe.cpp)从原始合成选区生成 HTML、Unicode 原文和 WPS 数据，经核心提交逻辑写入内存端口。验收工具按相同顺序将各块放入系统剪贴板，另设测试专用的监控、历史与云同步排除标记。逐字节核对合成样例后，在空白临时文档正文调用 WPS 自身的粘贴命令。此步骤验证客户端导入，实际托盘监听和 Win32 端口需另验。

| 内置样例 | Windows 版 WPS 文字 12.1.0.29158 的结果 |
|---|---|
| laplace | 9 段、4 个原生公式、0 张图片。标题、分母、上下限、负指数和矩阵空位保留 |
| complex、complex-rich | Markdown 和 KaTeX 分别导入 6 个原生公式。两组都保留分列、空格、条件、向量和嵌套结构 |
| native | 仅含已有 MathML 的网页选区，2 式均可编辑和撤销 |
| fallback | 2 式可编辑和撤销。中间无法写出的幻影占位公式带定界符原位保留，前后正文完整 |
| layout、lecture | 分别导入 2 式、3 式。可见局部编号 5、内层 8、外层 6，超链接、正文下标和跨行表格。讲义保留分段和加粗 |
| mixed、base | 分别导入 2 式和 6 式，均无图片。已知的普通语法错误保留文字 |

前三组文档（四式、Markdown 六式、KaTeX 六式）逐式改动、撤销、重新改动并保存，核对 DOCX 后关闭重开，再编辑及撤销。Word 16.0.20625 对同次剪贴板的两组六式分别通过粘贴、编辑、撤销和零图片检查。

本机安装了 Microsoft Office。把测试程序单独放进空目录、仅保留系统搜索路径，16 组输出与实测时生成的对应数据逐字节一致。尚未在仅安装 WPS 的干净系统检查完整托盘流程。本轮未操作 OneNote 笔记，其他版本、WPS 智能文档等在线目标仍需复验。当前选项的适用范围和故障处理见[使用指南](user/README.md#粘贴到-wps-文字)。

## 选型时的格式对照

通过 Windows 系统剪贴板向独立的 WPS 文字实例粘贴，目标是空白文档的正文。用 WPS 自身的「粘贴」命令（`ExecuteMso("Paste")`）和自动化接口验证，每组内容只粘贴一次。未向用户窗口发送按键。下表以带加粗标题、行内分式、两条拉普拉斯积分和三阶矩阵的九段内容为准。

| 剪贴板内容 | WPS 原生公式 | 实际结果 |
|---|---:|---|
| HTML 内嵌 MathML | 0/4 | 标题保留，分式变成 `12d`，积分上下限和指数排成一行。「保留源格式」也未改善 |
| [HTML 内嵌 OMML](https://devblogs.microsoft.com/math-in-office/richedit-html-support/) | 0/4 | 测过两种命名空间、Office 风格文本和条件注释。出现扁平文字或公式缺失 |
| [含数学结构的 RTF](https://devblogs.microsoft.com/math-in-office/officemath/) | 0/4 | Word 导出的 RTF 包含数学控制字和图片，WPS 导入 4 张图片。WPS 导出的 RTF 也得到 4 张图片 |
| 带定界符的 LaTeX 纯文本 | 0/4 | 保留源码 |
| `Kingsoft WPS 9.0 Format` 与 Unicode 原文 | 4/4 | 正文、加粗标题和公式顺序保留，0 张图片 |
| 上一行再加原有 HTML | 4/4 | 两种富文本的写入顺序均通过。另用 Word 实测，也能编辑 4 个公式 |

**验证可编辑性。** 选中公式内部的内容再输入，分别把分母 `2d` 改成 `3d`、积分下限 0 改成 1、指数中的 p 改成 q、矩阵第一行第二列空位填入 9。逐式撤销后重新改动，保存为 DOCX，检查 `word/document.xml` 的对应节点，关闭重开后再次编辑和撤销。直接给未选中的 `Range.Text` 赋值在部分测试中会把新字符写到分母或下限节点外，不能只比对公式的可见文字。

**复杂六式。** 用[仓库样例](../tests/fixtures/complex.md)验证多行等式、矩阵空位、分段函数、积分与向量、根式内分式及嵌套矩阵。每式均通过相同的编辑与重开流程。Word 的 `m:eqArr` 对齐点在 WPS 中会错位，分段条件也会挤在一起。按原分列点改为两列的 Office 数学矩阵后，WPS 导出的页面上三个等号横坐标一致，条件与表达式分开。Word 16.0.20625 直接粘贴同一次写入的内容，六式也通过编辑与撤销。尚未验证 OneNote、其他 WPS 版本或所有输入来源。

## 为什么只提供 HTML 会丢失结构

随式贴 v0.10.0 的[转换器](https://github.com/Leafuke/TeXHop/blob/v0.10.0/scripts/convert.js)把公式写成 Presentation MathML，和正文一起放在 HTML 中。[写回时](../src/core/clipboard.cpp)同时提供这份 `HTML Format` 和 Unicode 原文。现有的 [Office 适配](../src/core/math/office.cpp)处理对齐点、分段函数和矩阵空位，Word 与 OneNote 共用输出。v0.11.0 在关闭 WPS 兼容时仍沿用这条路径。

[Microsoft 365 的 MathML 导入说明](https://learn.microsoft.com/en-us/office/math/mathml#html)明确描述了从 HTML 中提取数学块的行为。能解析标题和段落的应用未必也会解析这些数学块。

## 最小复现

用[转换器](../src/core/converter.cpp)分别处理下列纯文本和对应的富文本选区。两条路径都应得到一个带上下限的积分（`msubsup`）和一个指数（`msup`）。若只拼接数学节点里的文字，便得到 `F(p)=∫0∞f(t)e−pt dt`。这个对照能解释截图中的差异，无法代替在 WPS 里实际粘贴。

```text
由定义可得
\[ F(p)=\int_0^\infty f(t)e^{-pt}\,\mathrm dt \]
```

## WPS 官方资料能确认什么

以下只讨论 WPS 文字。[WPS 智能文档](https://bbs.wps.cn/topic/36975)有独立的在线编辑器和公式入口，需另行验证。

| 操作 | 官方说明 | 对随式贴的意义 |
|---|---|---|
| 在公式框粘贴 LaTeX | [WPS 文字产品团队的《公式助手》](https://forum.wps.cn/topic/59321)以 Windows 12.1.0.21541 及以上为例。选择「插入 → 公式 → 插入 LaTeX」，粘贴一条公式的代码，按 `Ctrl+=` 转为专业格式。 | 可手动处理单式，无法由此确认正文会自动拆分多条公式。 |
| 打开 Word 文档 | [WPS 官网的文档兼容说明](https://www.wps.cn/article/wps-word-document-compatibility.html)称常见的 Office 数学标记语言（OMML）分式、根式、积分和矩阵通常可显示和编辑。 | 可用含同一公式的 DOCX 文件做对照。打开文件成功仍需单独验证粘贴。 |
| 将富文本粘到正文 | [WPS 开放平台的粘贴格式枚举](https://open.wps.cn/documents/app-integration-dev/wps365/client/wpsoffice/jsapi/wps/enum/WdPasteDataType)列出 HTML、RTF 和文本等格式。[WPS 学堂](https://bbs.wps.cn/topic/11265)说明默认粘贴方式可配置。 | 枚举未说明格式优先级，也未保证能保留其中的数学结构。 |
| 从 WPS 复制公式 | [OMathCopyLF 属性](https://open.wps.cn/documents/app-integration-dev/wps365/client/wpsoffice/jsapi/wps/Options/member/OMathCopyLF)描述公式复制为纯文本时可选线性形式或 MathML。 | 该属性只涉及复制方向，不能据此推断正文粘入 MathML 的结果。 |

## 原生格式与实现边界

从 WPS 复制合成段落时观察到注册格式 `Kingsoft WPS 9.0 Format`。这次的内容是含 Office 数学标记（OMML）的 DOCX 包。另行构造只含 `[Content_Types].xml`、`_rels/.rels` 和 `word/document.xml` 的 ZIP，直接把字节放到这个注册格式下，无需复制 WPS 的描述符或图片。未压缩和 Deflate 压缩都通过。末段加 `w:doNotImportParagraphEnd` 可避免空白文档末尾多出一段。以上是特定版本观察到的行为，不能当作 WPS 公开承诺的稳定接口。

选型阶段曾用本机 Office 的 MML2OMML.XSL 和 Word 导入能力生成对照样例。正式路径复用 KaTeX 和已有来源核对，在 Word 调整对齐点之前取得原始分列，用项目内的 [C++ 公式写出器](../src/core/omml/equation.cpp)生成 OMML，[正文写出器](../src/core/omml/document.cpp)按需添加编号与链接部件。运行时不使用 Office 自动化、外部样式表或现成 DOCX。

## 切换与失败处理

- [接收应用选择格式](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats#multiple-clipboard-formats)。应用范围依旧按复制来源过滤。改变兼容选项会取消尚未提交的旧任务，不追溯改写当前剪贴板。旧版主设置保持原编码，独立偏好缺失或损坏时关闭。
- 能核对的原 LaTeX 可随单式退回。禁止把仅有的可见数学文字当作源码。单式不能表示且没有可靠源码时，整段在清空前退出。无法生成任何原生公式时同样退出。隐私、结构、来源冲突和超限检查始终有效。
- 只有 HTML 与 Unicode 都已经写入，才尝试发布 WPS 数据。若 WPS 写入失败，明确提示并保留已写入的两种格式。恢复前仍须核对版本和所有者，不恢复第三方私有格式。见[架构说明](ARCHITECTURE.md)和[真实剪贴板测试规则](TESTING.md#再验证真实粘贴)。
