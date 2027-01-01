# 随式贴的公式转换方案

**保留 KaTeX 做正向解析。反向先提取可核对的原始源码，缺少源码时再从数学结构生成 LaTeX。** 建议先复用轻量开源库，自己掌握数学结构校验和不同目标的输出规则。目前没有足够依据用 C++ 重写整套 TeX 解析器。

## 现有能力

[内嵌依赖](DEPENDENCIES.md)中的 markdown-it 与数学插件通过[适配器](../scripts/markdown.js)提供解析状态和令牌。[项目规则](../src/core/markdown/syntax.cpp)核对公式边界，parse5 为[网页选区](../src/core/rich/selection.cpp)提供原始位置。[QuickJS-NG](../src/engine/js_host.cpp) 在本机运行内置脚本。[KaTeX 0.19.1](https://katex.org/docs/options.html) 把支持的 [TeX 数学语法](https://katex.org/docs/supported.html)转为展示型 MathML，涵盖分式、根式、脚标、积分、矩阵和多行公式。完整 LaTeX 文档和任意宏包不在处理范围。

[原生写出器](../src/core/writer.cpp)使用[逐式校验](../src/core/math/render.cpp)提取的数学树，核对来源、去掉注释，再做[对齐和矩阵适配](../src/core/math/office.cpp)。C++ 负责[结构校验](../src/core/validate.cpp)、限额与[剪贴板提交](../src/core/clipboard.cpp)。程序写入 HTML 内嵌 MathML 和 Unicode 原文，[Microsoft 365](https://learn.microsoft.com/en-us/office/math/mathml#html) 导入时生成 Office 公式。KaTeX 本身没有提供 MathML 反解或 OMML 输出接口。开启 [WPS 文字兼容](WPS.md)或 [WPS 演示兼容](WPS-PRESENTATION.md)后，本项目的 [C++ 写出器](../src/core/omml/equation.cpp)从校验后的数学结构生成 OMML，再与正文打包。这个过程没有增加 TeX 解析器，也不涉及反向还原。

## 三种反向输入

| 能取得的输入 | 建议处理 |
|---|---|
| 网页中的可信源码 | 优先用 [TeX 注释](https://www.w3.org/TR/MathML3/chapter5.html)和受支持的源码属性。复用[来源核对](../src/core/rich/shape.cpp)，重渲染后再采纳。结构与注释冲突时保留原剪贴板 |
| 只有展示型 MathML | 生成结构尽量等价的 LaTeX，核对符号、脚标、分母、界限、矩阵空位和分列点。原文中的空格、括号写法、宏名可能已经丢失 |
| Word 或 WPS 原生公式 | 先辨认实际格式。有可核对的 MathML 时走上一条。只有 DOCX 中的 OMML 时需要单独读取。仅剩扁平字符或图片时不能可靠重建 |

例如 `x^2` 与 `x^{2}`、`\frac12` 与 `\frac{1}{2}` 在当前输出中分别完全相同。换用另一种编程语言也无法判断原作者选了哪一种写法。随式贴[保留原始文字](ARCHITECTURE.md)有助于取回直接复制的源码，但网页的文字副本未必含有 LaTeX。

## 反向转换对照

把[电磁学六式](../tests/fixtures/electromagnetism.md)、[复杂六式](../tests/fixtures/complex.md)和 WPS 混排四式输出为不含 TeX 注释的 MathML，再用 12 条未参与规则调整的公式复查。共 28 个位置，27 份不同输入。下表只代表本组样例。每条候选结果按原行内或独立模式交给随式贴原生转换器重放。

| 从 MathML 生成 LaTeX 的方法 | 前 16 条可重解析 | 另 12 条可重解析 | 重新生成的 MathML 逐字节一致 |
|---|---:|---:|---:|
| Pandoc 3.11 的 HTML 读取器 | 16 | 11 | 12/28 |
| mathml-to-latex 1.8.0 | 14 | 9 | 8/28 |
| 同一库加四类实验规则 | 16 | 10 | 16/28 |
| [mathml2latex 1.1.3](https://github.com/mika-cn/mathml2latex) | 13 | 8 | 8/28 |

可重解析只说明随式贴接受该写法。字节相同是更严格的检查，字节不同也可能只是间距或等价的分组差异。两项均不能直接当作数学正确率。

- **源码提取更可靠。** [KaTeX 六式选区](../tests/fixtures/complex-katex.html)都有 TeX 注释。提取后重渲染，六式均与目标 MathML 完全一致。面向 Office 的输出已经移除这些注释。
- **分列信息需要保留。** 三种未适配的工具都丢失了随式贴为 Word 生成的 `maligngroup` 分界。分段条件可能和表达式连在一起。对照中保留原来两列后，三种工具均恢复了列分隔符。
- **局部规则有收益。** 实验仅针对已知分列标记、纯中文文本、单字母向量箭头与粗斜体字母。极限和上划线仍有重解析失败，嵌套矩阵也可能多包一层。不可把实验中的文本替换直接用于外部输入。
- **原生公式另测。** Pandoc 从 WPS 保存的四式 DOCX 识别到四个数学对象，其中两条积分包含随式贴当前不接受的细空格写法。将对应间距表示为 `\,` 后两式通过。六式 DOCX 的两列矩阵和等式数组分别被还原成不同的 LaTeX 环境。

## 实现建议

1. **先做手动反向操作。** [当前格式策略](../src/core/format_policy.cpp)会跳过专用数学格式。为明确的反向请求增加受限读取路径，自动模式维持原有保护。保留正文、顺序和行内位置，不把普通的“未转换”当成反向转换请求。
2. **在目标适配之前保留结构。** 给源码、已核对的数学树和行内模式保留对应关系。Word 使用现有 MathML，WPS 单独生成 OMML 和精简 DOCX，反向输出按原分列点生成 LaTeX。外来内容只有 `maligngroup` 时，仅在结构明确时恢复分列。
3. **C++ 优先实现有边界的部分。** 复用现有 XML 校验，按需增加共用的公式节点、结构比较、OMML 读写和打包。先覆盖有限子集，未支持的节点明确报告。只有在固定样例上确认库的覆盖、性能、体积或维护成本持续不达标时，再替换具体模块。对不可信的输入保持[转换限额](../src/core/converter.hpp)和恢复保护。

## 开源候选能接手哪一步

### 从 MathML 或 Office 公式生成 LaTeX

[mathml-to-latex 1.8.0](https://github.com/asnunes/mathml-to-latex/blob/8c103074e8d337aeb0ca1097c610a6f5502655c0/README.md) 提供 `MathMLToLaTeX.convert` 和独立的 UMD 包。[清单](https://github.com/asnunes/mathml-to-latex/blob/8c103074e8d337aeb0ca1097c610a6f5502655c0/package.json)标注 MIT，依赖 `@xmldom/xmldom`。其[节点映射](https://github.com/asnunes/mathml-to-latex/blob/8c103074e8d337aeb0ca1097c610a6f5502655c0/src/data/usecases/mathml-to-latex-convertion/mathml-element-to-latex-converter-adapter.ts)覆盖分式、根式和上下标，但未知标签会退回通用拼接。[多行公式识别](https://github.com/asnunes/mathml-to-latex/blob/8c103074e8d337aeb0ca1097c610a6f5502655c0/src/data/usecases/mathml-to-latex-convertion/converters/mtable/equation-alignment.ts)依赖左右列对齐声明。随式贴的 [Office 适配](../src/core/math/office.cpp)把两列合成一列，用 `maligngroup` 标记分界。该标记没有专用转换器，反向时要单独核对分列点。

[texmath 0.13.5](https://hackage-content.haskell.org/package/texmath-0.13.5) 是 Haskell 库，可读写 TeX、展示型 MathML 和 OMML，可选装命令行工具。[转换接口](https://github.com/jgm/texmath/blob/0.13.5/src/Text/TeXMath.hs)通过共同的表达式树连接读写器，不保证往返完全一致。[Pandoc 3.11 的 HTML 读取器](https://github.com/jgm/pandoc/blob/3.11/src/Text/Pandoc/Readers/HTML.hs#L922-L964)优先提取匹配的 TeX 注释，缺少注释时才调用 texmath，解析失败可能只保留普通文字。测试应分别统计源码提取和纯数学树还原。

Rust 库 [mathema 0.1.0](https://github.com/DevExzh/mathema/blob/main/Cargo.toml) 要求 Rust 1.88，默认不启用渲染和命令行功能。[公共接口](https://github.com/DevExzh/mathema#quick-start)可在 LaTeX、MathML、OMML 等格式之间转换，并报告近似处理或信息损失。需验证 C++ 调用成本、体积和[各类公式的保真度](https://github.com/DevExzh/mathema/blob/main/docs/fidelity.md)。

### 输出 OMML 与选择编辑器

[mathml2omml 0.5.0](https://github.com/fiduswriter/mathml2omml/blob/0ddeb8b59ff1a97796b25d8f682dfb410febde1d/README.md) 用 JavaScript 将 MathML 转成一个 OMML 片段，无需 XSLT。[WPS 整段粘贴](WPS.md)还需要处理正文、DOCX 打包和剪贴板写入，本版未引入这个库。[MathLive 0.111.4](https://github.com/arnog/mathlive/blob/c3f819a501c237a8c04dc5c207162fc04577a30f/package.json) 采用 MIT 许可，其[无浏览器接口](https://github.com/arnog/mathlive/blob/c3f819a501c237a8c04dc5c207162fc04577a30f/src/public/mathlive-ssr.ts)提供 LaTeX 转 MathML，未列出直接反向转换函数。

发行前应按固定版本核对许可。texmath 包元数据标为 GPL-2.0-only，[部分源文件](https://github.com/jgm/texmath/blob/0.13.5/src/Text/TeXMath.hs)允许 GPL 第 2 版或更高版本。[mathml2omml](https://github.com/fiduswriter/mathml2omml/blob/0ddeb8b59ff1a97796b25d8f682dfb410febde1d/package.json) 标注 LGPL-3.0-or-later。[mathema](https://github.com/DevExzh/mathema#license) 的源码采用 Apache-2.0，数据与字体另有许可。
