# WPS 演示与 PowerPoint 的公式粘贴

**v0.11.0**　PowerPoint 默认支持。WPS 演示需在「设置 → 常规」勾选「兼容 WPS 演示」，应用后重新复制。该选项与[文字兼容](WPS.md)分别保存，均默认关闭。两项可同时开启。只使用 PowerPoint 时建议保持演示兼容关闭。详见[使用指南](user/README.md#粘贴到-powerpoint-或-wps-演示)。

## 正式实现

[转换入口](../src/core/converter.cpp)先校验网页选区、公式结构和源码。只要开启任一 WPS 选项，就使用同一棵经过核对的树。[段落处理](../src/core/omml/document.cpp)按需向 WordprocessingML 和 [DrawingML](../src/core/omml/presentation.cpp) 写出正文，[OMML 公式](../src/core/omml/equation.cpp)只生成一次。单式无法转换时只使用核对过的源码。缺少可用源码或没有成功的公式时，保留原始剪贴板。

每个数据包最多 8 MiB，均在内存中生成。只开启演示时无需生成 DOCX。各包独立检查 XML 和公式数量。[写回逻辑](../src/core/clipboard.cpp)先准备好全部内存块，依次提供 HTML、Unicode 原文、已开启的文字和演示格式，再写标记。如果某个额外格式交付失败，其他格式仍会继续尝试。客户端自行决定读取哪一种。

## 复制范围决定粘贴行为

在 Windows 版 WPS 演示 12.1.0.29158 中，先打开含原生公式的 PPTX，再分别复制整个形状、框内整段文字和单个分式。关闭来源进程后，将合成选区的格式拆开，在新建的临时演示文稿里用默认粘贴复核。测试段落包含加粗标题、行内分数、两条积分和带空位的矩阵。

| 写入 Windows 剪贴板的格式 | 空白画布 | 已有文本框的光标处 |
|---|---|---|
| 现有 HTML、Unicode 原文及 WPS 文字数据 | 分式与矩阵展平成字符 | 插入原始 LaTeX |
| `WPS Drawing Shape Format` 单独回放 | 图片 | 另添图片 |
| `Art::GVML ClipFormat` 单独回放 | 新建含 4 式的文本框 | 另添文本框，原来的前后文未拆开 |
| `Art::Text ClipFormat` 单独回放或只配 HTML | 无有效正文 | 未插入内容 |
| `Art::Text ClipFormat` 配 Unicode 原文 | 新建含 4 式的文本框 | 4 式插在原有前后文之间 |

后两行使用同一份框内选区数据。Unicode 放在演示格式之前或之后均通过。按名称注册格式，不能把本机的数字 ID 写进实现。第三方应用的格式优先级和读取条件以实测版本为准。

## 演示数据包结构

将下列三个 XML 部件打成无压缩 ZIP，按注册名称 `Art::Text ClipFormat` 写入二进制数据。若有已核对的 HTTPS 链接，还会加入 `clipboard/drawings/_rels/drawing1.xml.rels`。不需要来源应用的描述符、主题、图片或本地模板。

| 部件 | 内容 |
|---|---|
| `[Content_Types].xml` | 为绘图部件声明 `application/vnd.openxmlformats-officedocument.drawing+xml`，声明关系与 XML 默认类型 |
| `_rels/.rels` | 通过 `http://schemas.openxmlformats.org/officeDocument/2006/relationships/drawing` 关系指向绘图部件 |
| `clipboard/drawings/drawing1.xml` | 主体层级为 `a:graphic → a:graphicData → lc:lockedCanvas → a:sp → a:txSp → a:txBody`，内含段落和公式 |

正文用 `a:p`、`a:r`、`a:t`，公式与文字在同一段中按原顺序排列。行内用 `a14:m` 包住 `m:oMath`，独立公式可包住 `m:oMathPara`。绘图对象中的数学结构及样式约定见微软的 [DrawingML 数学扩展](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-odrawxml/a2d24a62-1cc5-4079-8196-acd517dbfb61)和 [TextMath 元素](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.office2010.drawing.textmath?view=openxml-3.0.1)。这些资料说明 XML 结构，剪贴板格式名称和导入条件来自本机实验。

**结构细节。** [复杂六式](../tests/fixtures/complex.md)中，矢量作为积分的首个操作数时，若 `m:nary/m:e` 为空且矢量紧随积分，WPS 演示会多出虚线框。写出器把紧邻的单标识符矢量 `m:acc` 放入该操作数，保存后仍能核对箭头和上下限。此规则只验证了上述结构，不能泛化为吞并后续运算符、微分项或相邻积分。

## 与其他客户端共存的代价

- Windows 版 PowerPoint 16.0.20625 同样采用这一演示格式。加上它后，多行对齐的内部结构从公式数组变成数学矩阵。对于 `甲 $x$ 乙 $\phantom{x}+a$ 丙 $y$`，原 HTML 路径产生 3 个公式，演示兼容格式产生 2 个公式并保留中间源码。把演示格式排在 HTML 后面也不能避免。用户仅粘贴到 PowerPoint 时建议沿用默认输出。
- 实测的 Word 和 WPS 文字在保留各自原有格式时，加上演示数据后，四式、六式和部分失败三组的公式文本与段落数量保持一致。移除 `Kingsoft WPS 9.0 Format` 后，WPS 文字三组均未导入原生公式。两个兼容选项应能同时启用。
- WPS 演示的占位符会随内容长度缩小字号。测试公式可编辑不代表长讲义一定能在单页清晰呈现。表格内容按行及制表符保留在文本框中，不保留合并单元格结构。任意网页样式、OneNote 开启额外格式时的行为和其他版本仍需单独验证。

## 回归方式

用[测试指南](TESTING.md)中的四个数据包命令对比开关组合。在临时文稿中分别向空白画布、已有文本框和正文占位符执行默认粘贴。检查公式位于原有前后文之间，矩阵空格与分母完整，修改后可以撤销、保存和重开。查看 PPTX 的主内容时排除兼容性备用图层，避免把回退预览当成实际粘贴的图片。客户端版本和验证范围见[兼容性矩阵](COMPATIBILITY.md)。
