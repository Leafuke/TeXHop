# TeXHop（随式贴）开发文档

**Copy once. Paste math anywhere.**

TeXHop 是面向 Windows 的离线剪贴板工具。从对话、网页或 Markdown 笔记复制整段文字，转换一次，再在 Word 或 OneNote 的普通正文中按 `Ctrl+V`，目标是保留标题、强调、列表等排版，让公式可以继续编辑。粘贴到纯文本编辑器时仍能取回原始 Unicode 文本。

| 项目 | v0.3.0 约定 |
|---|---|
| 进度 | v0.3.0 本地便携预览版。默认 71 组 CTest 通过，已实测 Windows 剪贴板、恢复、Word 粘贴与重开编辑。OneNote 保留手动验收，见 [验证记录](VERIFICATION.md) |
| 平台与交付 | Windows x64 便携版，先在 Windows 11 验证。以单个 `TeXHop.exe` 为目标，普通用户权限运行，默认不自启动 |
| 工具链 | 自有代码用正式 C++23，QuickJS-NG 保留 C11。基线为 MSVC 14.52、Windows SDK 10.0.26100.0、CMake 4.5.1 和 CTest |
| 转换与桌面 | QuickJS-NG 0.19.0、parse5 8.0.0、entities 6.0.1、markdown-it 15.2.1、@mdit/plugin-tex 1.3.0、KaTeX 0.19.1、Win32 与 Microsoft WIL |
| 作者与版权 | Copyright © 2026 Leafuke。自有代码拟用 MIT，发布前确认最终许可并核对第三方许可证 |

本文是开发和验收依据，已采纳 [2026-12-24 架构评审](ARCHITECTURE_REVIEW.md) 的结论。第 2 节保留原型与选型实验，正式工程的结果和未验证项见 [VERIFICATION.md](VERIFICATION.md)。评审附录只用于复现原始反例。

## 0. 从这里开始

先按 [§7](#build) 编译，然后运行默认 CTest 和可选的 Node 测试。只试用便携版时参见 [README.md](README.md)。项目的固定依赖已入库，无需从评审的临时路径取文件。

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
node --test tests/js/convert.test.cjs
```

核心入口为 [Converter::convert](src/core/converter.cpp)。[工作线程](src/app/worker.cpp)负责读取、转换和提交，[调度器](src/core/scheduler.cpp)负责过期请求和提交边界。新增修复时先加最小反例，按第 8 节在正确层次验证。默认自动化不得接触真实剪贴板或用户笔记。

**阅读路线**　[用户体验](#product) · [实验依据](#evidence) · [技术选型](#stack) · [模块与接口](#architecture) · [转换规则](#conversion) · [剪贴板协议](#clipboard) · [构建](#build) · [测试](#tests) · [Office 验收](#office) · [开发计划](#plan)

<a id="product"></a>

## 1. 项目定位与使用体验

### 1.1 要解决的问题

学生复习时，常常要把一整段解释、推导和列表从 ChatGPT、Codex、Qwen 等来源复制到笔记里。单独复制一个带定界符的公式可能成功，但把它与中文正文一起复制，Office 可能把 `\frac`、`\boldsymbol` 等命令当作普通文字。逐条插入公式会打断学习，截图又无法改动分子和下标。

TeXHop 的核心体验是**一次处理整段内容，保留公式的可编辑性**。验收时请在 Office 中点进一个分式，把分母中的 `d` 改成 `2d`，再撤销修改。漂亮的截图或浏览器预览都不能替代这一步。

### 1.2 用户看到的操作

| 模式 | 用户动作 | 程序行为 | 引入版本 |
|---|---|---|---|
| 手动转换 | 复制回答 → 托盘「转换当前剪贴板」→ 等待成功提示 → `Ctrl+V` | 点击时绑定当前剪贴板版本。若读取或写回前已被替换，提示已跳过 | v0.1 默认 |
| 单次模式 | 选择「转换下一次复制」→ 等待就绪 → 复制 → 等待成功提示 → `Ctrl+V` | 尝试处理下一次观察到的外部剪贴板变化。机会用完或超时后回到手动模式 | v0.1 |
| 快捷键模式 | 复制后按自定义快捷键，再正常粘贴 | 调用手动转换的同一入口。快捷键冲突时保留托盘入口 | v0.2 |
| 自动模式 | 主动启用后照常复制、粘贴 | 监听系统通知，只处理符合规则的新内容，允许随时暂停 | v0.2，默认关闭 |

单次模式注册监听、建立基线后才显示「就绪」，初始时限为 30 秒。首次观察到不同的外部版本就消耗机会，停止接收下一笔。即使这次只有普通文字、遇忙重试失败或内容再次变化，也不会顺延到下一次复制。若连续复制 A、B 都发生在程序处理第一条通知之前，程序可能只能看到 B。详见 [§6.1](#capture)。

程序不拦截 `Ctrl+C` 或 `Ctrl+V`，不模拟按键，不向前台窗口主动输入。立即粘贴可能早于转换完成。托盘区分「转换中」「已转换 6 个公式」「已跳过」「转换失败」和「未能完整恢复剪贴板」。只有确认两种必要格式均已写入后，才显示转换成功。

自动模式首次关闭，开启后只处理下一笔及以后的复制，重启恢复选择。自动模式下手动补转不改变模式，单次入口置灰。暂停停止监听并取消尚未提交的任务，继续时重建基线，不处理暂停期间的复制。暂停仅本次有效。三种模式都支持恢复最近一次原文。

自动模式对普通内容静默。程序识别出公式后向 UI 发送不含正文的进度信号。自任务派发起达到 200 ms 仍在处理时，显示无焦点、鼠标穿透的浮窗。正常转换较快时只更新托盘。若有个别公式保留源码，或已按纯文本重排，即使快速完成也提示用户。恢复不完整时明确告警。设置和应用范围见 §6.5。

### 1.3 当前版本的边界

**纳入范围**

- Windows 桌面托盘程序，支持手动、单次及自动转换，提供恢复、暂停、快捷键、应用名单、设置与登录启动。
- 手动、单次、自动共用富文本优先、纯文本兜底的转换流程。保留常见标题、强调、列表、引用、表格、代码及局部样式，识别四种数学定界符和选区内可核对的公式来源。
- 输出受控 HTML 与 Presentation MathML，另保留原始 Unicode 文本。混排时保留校验通过的现有公式。支持部分多行对齐、矩阵、分段函数和嵌套表达式，单式普通解析错误可原位保留源码。
- 本地处理，无账号、无网络请求、无内容日志、无历史数据库。目标机器无需另装 Node.js、Python、Pandoc、TeX 发行版或浏览器运行时。

**留给后续版本**

- 从任意网页的视觉字符、图片或 PDF 复原公式，完整复制网页样式，支持所有 LaTeX 宏包。
- 编辑 Office 文档、批量改写笔记、反向导出 LaTeX、生成 DOCX、浏览器扩展和 Office 插件。
- 自动识别任意未加定界符的公式。`B`、`R`、`a_b` 等片段可能只是普通文字或程序变量。

<a id="evidence"></a>

## 2. 技术依据与已有实验

### 2.1 为什么选 HTML + MathML

同一次复制提供两种必要格式。`HTML Format`（CF_HTML）按原文顺序承载正文和 Presentation MathML，`CF_UNICODETEXT` 承载原始 Unicode 文本。Office 从 HTML 提取 `<math>` 并导入原生数学对象，内部使用 OMML。由于 Office 会优先检查 `MathML`、`MathML Presentation` 等数学专用格式，混排输出不再额外发布只含公式的格式。可选自写标记只用于去重。

同一个网页上，点击「复制回答」、用鼠标选中后复制、单独复制公式，得到的格式可能不同。Qwen 的成功案例与网页含 MathML 的情形相符，但没有捕获当时的剪贴板，不能据此认定某一产品固定使用某种格式。按数据判断，避免按网站名称硬编码。

[微软的 LaTeX 说明](https://learn.microsoft.com/en-us/office/math/latex)列出可识别的数学定界符。[MathML 导入说明](https://learn.microsoft.com/en-us/office/math/mathml)涵盖命名空间、`display="block"`、`bold-italic` 和 `menclose notation="box"`。[OneNote 公告](https://techcommunity.microsoft.com/blog/microsoft365insiderblog/make-math-inclusive-for-everyone-with-microsoft-365/4489147)把 Windows 网页数学粘贴列为 2601（19628.20000）起分批提供，[完整 MathML 说明的通用基线](https://learn.microsoft.com/en-us/office/math/mathml#requirements)为 Microsoft 365 Windows 版 2606（20131.20000），部分能力要求更新版本。两者范围不同。兼容性按应用、构建、更新渠道和实际粘贴结果记录。

### 2.2 Word 原型对照

前期使用本机 Word `16.0.20625.20254` 和临时文档做了四组粘贴对照，通过 `Document.OMaths.Count` 检查原生公式数量。测试使用第 8 节的电磁学材料，第一组仅取其中一式。

| 剪贴板输入 | 预期公式 | Word 原生公式 | 观察结果 |
|---|---:|---:|---|
| 单条 `\[…\]` 纯文本 | 1 | 1 | 识别成功 |
| 正文与 LaTeX 混合的纯文本 | 6 | 0 | 保留源码 |
| 正文与 LaTeX 混合的 HTML | 6 | 0 | 保留源码 |
| 正文与 MathML 混合的 HTML，附原文 | 6 | 6 | 3 个分式，无公式图片 |

单独用 Word 打开原型导出的 HTML，还检查到 1 个根式、1 个方框。Pandoc 3.11 导出的 DOCX 也能被 Word 识别出 6 个公式，可用作独立对照。

**正式工程补测**　v0.1.1 将真实 Codex 选区经正式工作线程写回，Word 临时文档得到 3 个原生公式，分母可编辑并撤销。v0.3.0 用脱敏讲义和复杂公式夹具实测 Word 默认粘贴，分别得到 3 式和 6 式，均可编辑、撤销、保存重开。讲义中的加粗结论、列表边界及小标题通过检查。该组夹具和原始网页可能有差异。OneNote 桌面版、其他 Office 构建、WPS 等还需独立验收。

### 2.3 前期脚本原型

本机用 Python 的 `quickjs-ng` 绑定 `0.18.0.2`，加载 `markdown-it 15.2.1` 和 `KaTeX 0.19.1` 的浏览器发行脚本，在无 DOM 环境下运行自定义数学规则，生成混排 HTML。绑定版本仅标明实验环境，原生 C 库另按 §7.1 锁定。

| 输入 | 重建上下文、加载脚本并转换 | 复用引擎转换 |
|---|---:|---:|
| 6 式电磁学样例 | 约 26 ms | 约 2.2 ms |
| 同一样例重复 10 次，共 60 式 | 约 45–47 ms | 约 21 ms |

计时为本机多次运行中位数，脚本已从磁盘读入。两份脚本共约 370 KiB。回收后引擎内部统计约 2 MiB，不包括完整进程、系统组件、剪贴板、原生分配和峰值。没有测量 EXE 冷启动、用户点击到写回的总延迟或任意复杂公式的最坏情况。

### 2.4 临时原生程序与独立对照

评审在仓库外使用 x64 Release、`/MT`、C++23 和 C11 编译了测试程序。通过 `RCDATA` 内嵌脚本，在一个 `std::jthread` 上运行 QuickJS-NG，使用 `JS_NewStringLen` 和 `JS_Call` 传递输入。按 [§8.1](#tests) 解析输出结构，得到下列结果。

| 路线 | 行内 / 独立 | 分式 / 根式 / 方框节点 | 差异 |
|---|---:|---:|---|
| QuickJS-NG 0.19.0 + markdown-it + @mdit/plugin-tex + KaTeX | 3 / 3 | 3 / 1 / 1 | 两个矢量均为 `mathvariant="bold-italic"`，测试端去掉 6 条 TeX 注释后展示结构保留 |
| 同一宿主，改用 Temml 0.14.1 | 3 / 3 | 3 / 1 / 0 | 使用 Unicode 粗斜体数学字母，`\boxed` 使用 [CSS 边框](https://github.com/ronkok/Temml/blob/abf3a71247c3b7a7469f533da7025c5dfa6b7056/src/functions/enclose.js#L72-L75)。未验证 Office 对该边框的处理 |
| Pandoc 3.11 直接生成 HTML5 + MathML | 3 / 3 | 3 / 1 / 1 | 适合独立核对，字符表示和标签组织不必逐字节相同 |

KaTeX 与 Temml 的压缩发行脚本分别为 273,081 和 169,123 字节。保留 KaTeX 以满足方框结构断言。QuickJS-NG 0.18.0 与 0.19.0 的基准 HTML 和 31 项边界输入的汇总 JSON 分别逐字节一致。CMake 4.5.1 重建的结果也与 4.4.0 显式指定 C++23 时一致。**一致性包含复现的错误行为**，例如漏掉未闭合公式、拆掉表格末列和输出被拒绝的命令。这些输入已列入第 8 节的回归要求。

### 2.5 转换耗时与适用范围

测试机为 Intel Core Ultra 5 338H、Windows 11 构建 26300.10251，使用 VS 2026 Community 18.13、`cl 19.52.37032`、SDK 10.0.26100.0、CMake 4.4.0 显式 `/std:c++23`、QuickJS-NG 0.19.0 和 KaTeX。引擎内存限制 32 MiB，JS 栈限制 1 MiB。计时覆盖 UTF-8 传入、解析、渲染和结果复制回原生字符串。P95 取升序第 `ceil(0.95 × n)` 项。

| 场景 | 次数 | 中位数 | P95 |
|---|---:|---:|---:|
| 6 式，每次创建、加载脚本、转换并销毁引擎 | 31 | 26.30 ms | 28.85 ms |
| 6 式，复用已运行边界样例的引擎 | 101 | 1.65 ms | 2.07 ms |
| 60 式，原样例重复 10 次，复用引擎 | 31 | 16.53 ms | 19.47 ms |
| 500 式，原样例重复 83 次另加两式，独立压力轮次并逐次比对 | 100 | 211.00 ms | 224.90 ms |

- 500 式连续 100 次与首次结果逐字节一致。开始和结束分别强制 GC，`memory_used_size` 两次均为 2,103,705 字节。500 式加中文短段落至 1,048,247 字节，3 次中位数约 455 ms。
- 临时 EXE 为 1,794,048 字节。`dumpbin /dependents` 仅列出 `KERNEL32.dll` 和 `api-ms-win-core-synch-l1-2-0.dll`。程序不包含完整校验、正式剪贴板、托盘和发布资源。未测进程峰值、句柄趋势、空闲 60 秒、EXE 冷启动和点击至写回总耗时。
- **v0.1 按需创建引擎，只在一次请求内复用，任务结束即释放。** [§8.4](#performance) 用发行构建测量各阶段耗时。只有重复请求的 P95 未达标且主要开销来自加载脚本，才评估跨任务复用和空闲回收。

<a id="stack"></a>

## 3. 技术选型

| 层次 | 采用方案 | 项目约束 |
|---|---|---|
| 宿主 | 正式 C++23、MSVC、Win32、Windows SDK | `std::expected` 分离结果与原因，`std::jthread`、`std::stop_token` 管理工作线程与协作取消 |
| 构建 | CMake 4.5.1、CTest、可选 doctest | C++ 与 C 分目标设置，默认自动测试不需要 Office 或交互桌面 |
| 脚本引擎 | [QuickJS-NG 0.19.0](https://github.com/quickjs-ng/quickjs/releases/tag/v0.19.0) 静态库 `qjs` | 此版本包含安全修复和中断处理修复。只加载内嵌的受控脚本，无需 Node.js 或 WebView |
| 富文本解析 | [parse5 8.0.0 和 entities 6.0.1](third_party/README.md) | 在现有 QuickJS 中离线解析 HTML 和实体，取源位置。由本项目执行选区裁剪、正文对照、样式筛选和重建 |
| Markdown 与公式边界 | [markdown-it 15.2.1](https://github.com/markdown-it/markdown-it/tree/15.2.1) + [@mdit/plugin-tex 1.3.0](https://registry.npmjs.org/@mdit/plugin-tex/1.3.0) | 复用块级和行内规则。TeXHop 处理段中独立式、表格保护、漏式诊断和整段校验 |
| 数学结构 | [KaTeX 0.19.1](https://katex.org/docs/api.html) 的 `renderToString` | 取 Presentation MathML，保留真实数学属性，剔除网页包装与源码注释 |
| 剪贴板 | Win32 + [Microsoft WIL](https://github.com/microsoft/wil/blob/master/include/wil/resource.h#L5156-L5205) | 将剪贴板会话、移动内存和锁的生命周期限制在适配层。两种必要格式按 §6 提交 |
| 桌面与发布 | `Shell_NotifyIconW`、隐藏窗口、GitHub Actions | 自 v0.2 起包含原生设置窗口、快捷键、轻提示和按用户保存的配置。自动构建与对外发布分开 |

### 3.1 复用哪些实现

| 来源 | 具体用途 | 保留在 TeXHop 的责任 |
|---|---|---|
| [parse5](third_party/notices/parse5.txt)（MIT）和 [entities](third_party/notices/entities.txt)（BSD） | 带源位置的静态语法树与实体解码，复用上游的容错解析和隐式表格容器处理 | 不执行网页代码，不访问资源。解析成功仍须核对选区完整性和来源，显式重建输出。选型实测见 [验证记录](VERIFICATION.md) |
| [@mdit/plugin-tex 规则](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/src/plugin.ts)（[MIT](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/LICENSE)） | 复用美元边界、反斜杠奇偶判断、`posMax` 和多行结束位置缓存。4,630 字节的 [UMD 脚本](https://cdn.jsdelivr.net/npm/@mdit/plugin-tex@1.3.0/dist/cdn.umd.js) 已在无 DOM 环境实测 | 通过插件接口接入本地规则。若外围补丁需要重复扫描，改为固定、可追踪的小范围源码改版，带上声明和回归测试 |
| [KaTeX 的 `findEndOfMath`](https://github.com/KaTeX/KaTeX/blob/v0.19.1/contrib/auto-render/splitAtDelimiters.ts#L16-L42)（[MIT](https://github.com/KaTeX/KaTeX/blob/v0.19.1/LICENSE)） | 参考花括号深度和跳过转义字符的逻辑 | 该函数是内部实现。限定到当前 Markdown 节点和容器，避免对整篇文档运行自动渲染器 |
| [WIL](https://github.com/microsoft/wil/blob/master/LICENSE)（MIT）与 [Windows Terminal](https://github.com/microsoft/terminal/blob/main/src/interactivity/win32/Clipboard.cpp#L197-L231)（[MIT](https://github.com/microsoft/terminal/blob/main/LICENSE)） | 使用 `wil::open_clipboard`、`wil::unique_hglobal`、[`wil::unique_hglobal_locked`](https://github.com/microsoft/wil/blob/master/include/wil/resource.h#L6496-L6526)。参考 `_copyToClipboard` 成功后 `release()` 的时机 | 自行检查锁失败，实施有限重试、版本复查、去重与多格式恢复。不要在托盘线程照搬等待循环 |
| [Chromium 的 CF_HTML 实现](https://chromium.googlesource.com/chromium/src/+/main/ui/base/clipboard/clipboard_util_win.cc) | 对照 `HtmlToCFHtml`、`CFHtmlExtractMetadata` 设计外部格式夹具 | 按微软规范独立实现有界编解码，不引入 Chromium |

### 3.2 只取设计经验和对照样例

| 项目 | 用于验证什么 | 采用边界 |
|---|---|---|
| [TeXShift](https://github.com/Victor-Quqi/TeXShift/blob/94929afb9e1402ddbdae3264cb0fea5f03409b0a/src/TeXShift.Core/Math/OneNoteNativeMathRenderer.cs#L92-L128)（[GPLv3](https://github.com/Victor-Quqi/TeXShift/blob/94929afb9e1402ddbdae3264cb0fea5f03409b0a/LICENSE)） | 由 `ConvertFences`、`Space` 提炼高括号、`\qquad` 间距和单边括号用例 | 先测 HTML 粘贴路径。只在复现缺陷后比较 `mfenced` 或 Unicode 空格，不全局替换 |
| [MDpaste 集成测试](https://github.com/yesooner/MDpaste/blob/e468454076643b6d382b1a42db2955f105ea01c8/tests/test_math_conversion_integration.py#L164-L248)（[AGPLv3](https://github.com/yesooner/MDpaste/blob/e468454076643b6d382b1a42db2955f105ea01c8/LICENSE)） | 条件概率竖线、行末换行命令、相邻独立式、占位符残留 | 自编夹具，不猜测损坏的分式，不复制其实现 |
| [Md2Any](https://github.com/EthanWangHaven/Md2Any/blob/ff768579939b6404967bf4f21d5878452b50adfd/md2any.py#L1056-L1103) | 对照 Office 条件注释中的 OMML、对齐占位与刻意留空的矩阵单元格 | [该快照](https://github.com/EthanWangHaven/Md2Any/tree/ff768579939b6404967bf4f21d5878452b50adfd)未见明确再分发许可。仅参考，不一律删除空 `mtd`，不降级成压平文本 |
| [Pandoc](https://pandoc.org/MANUAL.html)、[OneMark](https://onemark.neux.studio/docs/zh-cn/latex/) | 前者提供独立 HTML 与 DOCX 对照。后者用于比较 OneNote 内的编辑体验 | 首版不依赖 Pandoc、浏览器扩展、Office 插件或安装目录中的 XSLT，不捆绑微软转换文件 |
| [Temml](https://temml.org/docs/en/administration)、[MD4C](https://github.com/mity/md4c/blob/master/src/md4c.h#L390-L400)、[markdown-it-texmath](https://github.com/goessner/markdown-it-texmath/blob/1513a2041af4ce5e48a7e5a086e77ec536da9f79/texmath.js#L128-L139) | 未来可用同一夹具评估替换成本 | Temml 的方框见 §2.4。MD4C 内置数学跨度只覆盖美元形式，仍需数学渲染器。markdown-it-texmath 会把渲染异常转为 HTML 错误文字，不满足原位保留源码与分级处理的需求 |

除 §2 明确列出的实验外，这些项目提供的是源码或公开说明中的线索。参考链接不等于已引入依赖，也不表示相关应用已通过本机验收。

<a id="architecture"></a>

## 4. 架构设计与模块接口

### 4.1 数据流

```mermaid
flowchart TD
    A["UI 接收命令或通知，绑定 job_id 与 request_seq"] --> B{"工作线程打开剪贴板，版本与任务仍有效？"}
    B -->|否| Z["若已打开则关闭，保持原样并返回原因"]
    B -->|是| C{"检查来源、格式和隐私标志，允许读正文？"}
    C -->|否| Z
    C -->|是| D["有界复制原文和备份，读完记 snapshot_seq，关闭剪贴板"]
    D --> E{"快照及选区有效且有公式线索？"}
    E -->|否| Z
    E -->|是| F["优先解析富文本，核对正文与公式，必要时用完整纯文本重排。逐式转换并校验"]
    F --> G{"整段通过，编码与恢复资源准备完毕？"}
    G -->|否| Z
    G -->|是| H{"重新打开，核对 snapshot_seq、任务、取消与截止时间"}
    H -->|失效| Z
    H -->|有效| I{"进入提交阶段，EmptyClipboard 成功？"}
    I -->|否| Z
    I -->|是| J["依次提交 HTML 和原文，成功后尝试写标记"]
    J -->|必要格式失败| K["仍持有剪贴板，尝试恢复并记录实际留下的格式"]
    J -->|必要格式完成| L["记录写入版本，关闭后核对所有者及最终版本，保存可恢复副本"]
    K --> L
    L --> M["UI 接收结果并反馈"]
    Z --> M
```

### 4.2 模块职责

| 模块 | 职责 | 边界 |
|---|---|---|
| [托盘与控制器](src/app/tray.cpp)、[进度提示](src/app/feedback.cpp) | 单实例、托盘、监听、模式、请求版本、任务代号与取消 | UI 线程只调度和反馈。不得在窗口过程中取正文、运行脚本或等待工作线程 |
| [设置](src/app/settings.cpp)、[偏好与快捷键](src/app/preferences.cpp) | 配置、名单、登录启动与按键注册 | 仅保存用户选择。应用时向新任务提供只读来源策略，不存剪贴板内容 |
| [剪贴板策略](src/core/clipboard.cpp) | 先检查来源、格式、隐私，再用有界快照检查选区和公式线索 | 专用数学格式或无新源码的现有公式可直接跳过。命中线索仍须完整解析 |
| `WinClipboard` | 工作线程拥有剪贴板窗口。负责会话、内存、快照、重试、提交与恢复 | 对上层隐藏 WIL 和 Win32 句柄，封装可替换的系统调用接口供伪剪贴板测试 |
| [Converter](src/core/converter.cpp) | 接收 UTF-8 原文及可选的 `DecodedHtml`，返回校验后的片段、路径及计数或明确原因 | 不依赖剪贴板和 Office。仅成功对象可进入编码器 |
| [富文本输入](scripts/rich-input.js) | 解析选区、按位置核对正文和公式、筛选样式与回退条件 | 只输出受控节点，不直接拼接外部 HTML |
| [公式与正文输出](scripts/convert.js)、[Office 适配](scripts/office-math.js) | 统一逐式渲染、原位保留和错误分类，处理已识别的对齐结构 | 适配范围限已验证的 KaTeX 展示树，最终片段再经 [XmlLite 校验](src/core/validate.cpp) |
| `QuickJsEngine` | 受控脚本、参数与引擎资源管理 | 运行时只能由创建它的线程使用，捕获异常、实施预算、将返回值复制到自有内存 |
| `HtmlClipboardCodec` | 编码自有 CF_HTML，解码有界的外部字节 | 纯函数。格式错误与数学转换错误分开，不能直接转发外部 HTML |

### 4.3 C++23 接口与数据所有权

只有 `CommitState::Published` 才显示转换成功。转换器只生成可用片段，不接受 HWND、原始剪贴板句柄或格式备份。以下为 [转换接口](src/core/converter.hpp) 与 [编码器](src/core/cf_html.hpp) 的摘要。原始位置采用输入的 UTF-8 字节偏移，公式序号从 1 起计。

```cpp
#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

struct DecodedHtml;
struct Limits {
    bool enable_single_dollar = true;
    std::size_t max_input_bytes = 1u << 20;
    std::size_t max_output_bytes = 8u << 20;
    std::size_t max_formulas = 500;
    std::size_t max_formula_bytes = 30'000;
    std::size_t max_js_heap_bytes = 32u << 20;
    std::size_t max_js_stack_bytes = 1u << 20;
    std::chrono::milliseconds conversion_timeout{2000};
};
enum class ConvertCode {
    NoMath, InvalidInput, AmbiguousTable, UnclosedDelimiter, ParseFailed,
    ForbiddenCommand, InvalidStructure, LimitExceeded, Cancelled, EngineError,
    AlreadyStructured, SourceMismatch, UnsupportedRich
};
struct ConvertReason {
    ConvertCode code;
    std::optional<std::size_t> input_byte;
    std::optional<std::size_t> formula_number;
};

enum class InputPath { Markdown, Rich, Reflow };
struct ConversionReport {
    std::size_t preserved{}, literal{}; // 保留的现有 MathML 数和未渲染的源码数
    InputPath path{InputPath::Markdown};
};
class RenderedFragment {
    friend class Converter;
    std::string html_;
    std::size_t inline_count_;
    std::size_t display_count_;
    ConversionReport report_;
    RenderedFragment(std::string, std::size_t, std::size_t, ConversionReport);
public:
    std::string_view html() const noexcept;
    const ConversionReport& report() const noexcept { return report_; }
    std::size_t converted() const noexcept { return inline_count_ + display_count_ - report_.preserved; }
    std::size_t inline_count() const noexcept;
    std::size_t display_count() const noexcept;
};

using Conversion = std::expected<RenderedFragment, ConvertReason>;
class Converter {
public:
    [[nodiscard]] Conversion convert(std::string_view markdown, const Limits& limits = {},
                                      std::stop_token stop = {},
                                      const std::function<void()>& on_math = {},
                                      const DecodedHtml* rich = nullptr) const noexcept;
};

enum class CodecError { InvalidHeader, InvalidRange, InvalidEncoding, TooLarge };
using CfHtmlBytes = std::vector<std::byte>;
using EncodedHtml = std::expected<CfHtmlBytes, CodecError>;
EncodedHtml encode_cf_html(std::string_view fragment);
```

`DecodedHtml` 的三个视图借用快照中的 CF_HTML 字节。工作线程在同步调用结束前保持快照有效，跨异步边界传拥有存储的值。成功片段至少包含一个有效公式。`inline_count + display_count` 等于新转换数加已有公式数，保留源码另计。`NoMath` 和 `AlreadyStructured` 按跳过处理。错误只带稳定分类和可选位置。`Busy`、`Stale` 属于剪贴板任务。

| 对象 | 持有内容 | 生存期 |
|---|---|---|
| `Request` | `job_id`、模式、`request_seq`、可选截止时间、取消令牌和只读来源规则 | 点击或首次观察到外部变化时创建，重试不能改绑版本 |
| `Snapshot` | 读完的 `snapshot_seq`、不含终止 NUL 的 `std::wstring original`、受支持原格式的有界副本与格式摘要 | 关闭剪贴板后仍可用。保留原空白和换行。系统合成的格式不另算独立备份 |
| `PreparedWrite` | 已填充的 HTML、Unicode 文本、可选标记以及相互独立的恢复句柄 | 清空前准备完毕，成功移交的句柄立即放弃所有权，其他句柄由 RAII 回收 |
| `CommitResult` | 任务代号、失败步骤或原因、最终状态、已确认格式与标记结果 | 关闭剪贴板后交给 UI，不含原文。结果必须能区分 §6.3 的各种恢复状态 |

### 4.4 线程和生命周期

1. **UI 线程**创建隐藏顶层窗口和托盘图标，处理系统通知及命令。Explorer 重启后重建图标。除采集序列号、识别自身窗口等必要元数据外，不接触剪贴板内容。
2. **工作线程**拥有独立的有效窗口和消息循环，串行执行读取、转换、准备与提交。每次会话在同一线程打开、锁定、复制、解锁和关闭。关闭后再做内容分析和计算。即使 `OpenClipboard` 已成功，来源的[延迟呈现仍可能让读取等待约 30 秒](https://devblogs.microsoft.com/oldnewthing/20220608-00/?p=106727)，脚本超时不能中断这个系统调用。
3. 至多保留一笔运行中任务和一笔最新待处理请求。新请求替换尚未开始的旧请求，并使执行中尚未提交的旧任务失效。暂停、用户切换模式和退出同样使旧任务失效。单次模式消耗机会时只解除监听，保持该笔请求有效。提交边界见 §6.3。
4. 通过 [QuickJS-NG C API](https://quickjs-ng.github.io/quickjs/developer-guide/intro/) 只评估固定脚本，用 `JS_NewStringLen` 和 `JS_Call` 调用固定入口。将结果按长度复制后释放临时字符串、值、上下文和运行时。`JSValue` 及其指针不得跨线程。每笔请求独立计时、计数，每式新建宏表和诊断状态。
5. 退出先停收命令、注销监听与已注册快捷键，发出取消。已进入提交的任务须完成提交或恢复。让阻塞的系统调用自然返回，待工作线程释放全部资源并销毁自己的窗口后，再收回线程、删除托盘图标并销毁 UI 窗口。禁止强杀线程或在 UI 消息处理中同步等待。

<a id="conversion"></a>

## 5. 富文本、Markdown 与数学转换规则

### 5.1 输入优先级

剪贴板策略先检查来源和格式。预检通过后，工作线程才按 [§6.1](#capture) 读取有界快照。关闭剪贴板后再解析 HTML 和纯文本。按下表自上而下判断。

| 阶段 | 条件 | 动作 |
|---|---|---|
| 正文读取前 | 暂停、重复任务、自身写入、隐私限制或标志损坏 | 立即跳过，不读取正文 |
| 正文读取前 | 自动或单次模式下无法识别来源，或来源不符合应用名单 | 返回 `SourceDenied`，不读取正文。手动入口不受名单影响 |
| 正文读取前 | 文件、图片、Office 对象、RTF、未知私有格式、无法保留的格式组合 | 跳过。三种入口均精确识别下文两项 Chromium 来源元数据 |
| 正文读取前 | 已有 `MathML` 或 `MathML Presentation` 专用格式 | 返回 `AlreadyStructured`，建议直接粘贴 |
| 正文读取前 | 缺少可用的 `CF_UNICODETEXT` 或格式组合不受支持 | 跳过。即使公式源码只在 HTML 中，也必须有可恢复的 Unicode 原文 |
| 关闭后 | CF_HTML 损坏、选区越界、切断实体或数学结构 | 不写回，不以纯文本绕过完整性检查 |
| 关闭后 | 普通 Unicode 文本及系统合成的文本格式 | 检查定界符候选。无候选不创建引擎，有候选再做完整解析 |
| 关闭后 | 同时有 HTML 和 Unicode 原文 | 优先解析实际 HTML 选区。纯文本没有定界符时也识别明确源码。仅有现成公式且无需消除重复展示时跳过 |

三种入口均允许丢弃 `Chromium internal source RFH token` 和 `Chromium internal source URL`。按注册格式的精确 ID 匹配，仅记录存在性以复查格式变化，不读取或转发值。`data-math-source` 属于 HTML 中的公式线索，须另行核对。自动与单次仍受来源名单限制，手动仍受隐私和格式预检限制。

#### 5.1.1 选区与智能保真

1. 按 §6.2 解码。将上下文中按 UTF-8 字节计算的选区边界换成脚本字符串的 UTF-16 偏移。parse5 保留源位置，先按原始位置裁剪，再解码文本实体。允许继承选区外祖先的样式，不带入其余正文。不能判定的截断、隐藏内容或相互矛盾的来源不写回。
2. 逐段重建标题、普通段落、引用、列表与起始编号、代码、换行及表格，保留受支持的合并单元格。代码内容只转义。编号小标题与有序列表分别处理，列表结束后的结论须脱离列表。保留公式两侧文字的加粗范围，内层显式正常字重可以取消外层加粗。
3. 支持加粗、斜体、删除线、下划线、上下标、受限的局部字色、高亮与相对字号。去掉源站全局字体、深色主题底色和页面布局。富文本链接仅允许通过校验的绝对 HTTPS 地址，其他链接保留文字。事件、脚本、样式表及外部资源均不透传。

#### 5.1.2 公式来源与混排

- 按位置识别带定界符的文本、`data-math-source`、受支持的 `semantics` 中的 TeX 注释及已有 Presentation MathML。核对可见内容、显式源码、行内或独立模式与 Unicode 对应位置。明确源码可以只在 HTML 中，不能从压平的视觉字符推算公式。存在歧义时跳过。
- 对同一位置的 KaTeX 展示副本与语义树只输出一式。相同公式在不同位置分别计数。已有公式必须通过命名空间、节点、属性和子树校验，按白名单重建后原位保留，去掉注释与网页包装。仅存在现成公式时通常不写，确认同一公式有双重展示且可安全合并时可做去重。
- 比对正文和公式顺序时可对 Unicode 中明确的 Markdown 标记做一次解析对照，仍须逐式核对内容与类型。不把两种格式的正文拼接起来。

#### 5.1.3 局部容错与纯文本兜底

| 情况 | 处理与反馈 |
|---|---|
| 没有 HTML，Unicode 有明确公式 | 按 Markdown 解析，路径为 `Markdown` |
| 富文本解析与核对通过 | 走 `Rich` 路径，分别统计新转换、保留已有和保留源码 |
| 仅排版结构不支持，纯文本可以独立覆盖全部正文和每个公式 | 允许 `Reflow`，按纯文本重排并提示格式损失。不能丢失受保护的代码、表格、现有数学结构或仅在 HTML 中出现的公式源码 |
| 边界明确的单式普通解析失败，且至少有一式成功转换 | 仅对 `ParseFailed` 将可定位的源码转义后留在原位，保留原有定界符（若有），提示数量。失败式不计入可编辑数 |
| 全部待转式失败、源内容不一致、标签损坏、未闭合、禁用命令、预算耗尽、校验失败或任务失效 | 不清空剪贴板。禁止借助降级绕开错误 |

恢复使用原始 Unicode 和原始 HTML 的内存副本。即使走了重排路径，输出的纯文本格式也保留原文。

### 5.2 数学节点识别

| 定界符 | 类型 | 样例 |
|---|---|---|
| `\(...\)` | 行内 | `磁矩为 \(m=IS\)` |
| `$...$` | 行内，可配置关闭 | `圆心到导线的距离为 $d$。` |
| `\[...\]` | 独立，允许跨行 | `\[B=\frac{\mu_0 I}{2\pi d}\]` |
| `$$...$$` | 独立，允许跨行 | `$$F_y=-\frac{\partial U}{\partial d}$$` |


**规则顺序决定能否保住原文。** 复用插件的[常规识别规则](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/src/plugin.ts#L483-L540)，在 Markdown 消耗分隔符之前完成以下检查。

1. 先保护代码围栏（包括 `math` 围栏）、缩进代码、反引号和已转义文本。独立起行的多行公式在段落切分前处理。正文换行仅在解析副本中规范化。数学内部的 `_`、`*`、`\\` 原样交给 KaTeX。
2. **表格先检查原始行。** [GFM 允许丢弃多余列](https://github.github.com/gfm/#tables-extension-)。markdown-it 的 [`escapedSplit`](https://github.com/markdown-it/markdown-it/blob/15.2.1/src/rules_block/table.ts#L13-L43) 会消耗转义，随后[按表头列数截取](https://github.com/markdown-it/markdown-it/blob/15.2.1/src/rules_block/table.ts#L180-L209)，等到行内解析已经太晚。检查表头和数据行，保留确定属于数学的原始范围。Markdown 路径把表格公式中的裸竖线和 `\|` 视为分栏或转义歧义，整段返回 `AmbiguousTable` 并报告原行位置。多余列也拒绝。此限制只适用于表格。明确的 `\lvert x\rvert`、`\lVert x\rVert` 必须分别保留单、双竖线及同一行的后续单元格。
3. 行内规则在通用反斜杠转义前识别 `\(...\)` 和段中的 `\[...\]`，在单美元前处理 `$$...$$`。遵守当前容器的 `posMax`、花括号嵌套与反斜杠奇偶性，禁止跨链接标签配对。对段中独立式先生成节点，再拆分前后段落，避免嵌套 `<p>`。若无法安全拆开强调、链接或列表，整次拒绝。
4. 单美元有歧义时保留正文。`\$`、`$10 和 $20`、`US$30` 不能吞成公式。连续的两个美元不能被拆成单美元。明确的起始符未闭合时，要在[上游退回文本](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/__tests__/unclosed-block.spec.ts#L85-L103)之前记录失败。`silent` 探测只判断能否匹配，不写诊断或累加计数。
5. 每个已识别公式关联类型、序号和可用的位置信息。核对展示子树、正文顺序、容器和计数。仅 §5.1.3 允许的局部失败可保留源码，漏式、空表达式、结构损坏和超限均拒绝整段。禁止全局替换或渲染后猜测丢失的列。

### 5.3 无 DOM 渲染与失败检测

下例说明拒绝策略和基础配置。正式代码由 [math-rules.js](scripts/math-rules.js) 适配插件规则、识别节点和定位，[convert.js](scripts/convert.js) 按节点生成受控 XHTML。它们使用 `globalThis`，不依赖 DOM。中间结果还需经过 [XmlLite 校验](src/core/validate.cpp)，不能直接发布。

```js
function renderFormula(tex, displayMode) {
  if (!tex.trim()) throw new Error("InvalidStructure")
  let blocked = false
  let strictIssue = null
  const raw = globalThis.katex.renderToString(tex, {
    output: "mathml", displayMode, throwOnError: true,
    maxExpand: 800, maxSize: 100, macros: {},
    trust() { blocked = true; return false },
    strict(code) {
      if (code === "htmlExtension") blocked = true
      strictIssue = code
      return "ignore"
    }
  })
  if (blocked) throw new Error("ForbiddenCommand")
  if (strictIssue !== null) throw new Error("ParseFailed")
  return raw
}

function createParser(enableSingleDollar) {
  const md = globalThis.markdownit({
    html: false, linkify: false, typographer: false, breaks: true, xhtmlOut: true
  })
  md.use(globalThis.mdItPluginTex.tex, {
    delimiters: "all", allowInlineWithSpace: false,
    mathFence: false, render: renderFormula
  })
  if (!enableSingleDollar) md.inline.ruler.disable("math_inline_dollar")
  md.renderer.rules.link_open = md.renderer.rules.link_close = () => ""
  md.renderer.rules.image = (tokens, i) => md.utils.escapeHtml(tokens[i].content)
  return md
}
```

- **不要用异常与否代替语义校验。** 评审中 `\nonsense` 抛出异常，但 `\href`、`\includegraphics`、`\htmlClass` 在 `trust: false` 和 `throwOnError: true` 下仍可能得到带命令名的红色 `mtext`。`\(x%+y\)` 会只剩 `x`。评审用拒绝标志和 `commentAtEnd` 拦住这四例，6 式基准输出不变。见 [KaTeX 参数](https://katex.org/docs/options.html)与 [`href` 实现](https://github.com/KaTeX/KaTeX/blob/v0.19.1/src/functions/href.ts#L21-L26)。
- 示例中的 `"ignore"` 只抑制 KaTeX 自行输出警告。每式结束时拒绝触发 [`strict` 回调](https://github.com/KaTeX/KaTeX/blob/v0.19.1/src/strict.ts#L21-L75) 的结果，覆盖 `commentAtEnd` 与未分类情形。若有误拒，按分类增加经验证的例外和测试，不保存原始消息。`\text{中文}` 与合法红色公式必须通过，不能按颜色判断失败。单美元开关只禁用 `math_inline_dollar`，不影响 `$$`。解析器配置就绪后不跨请求改动，宏只在单式内有效。
- **只保留展示结构。** [KaTeX 的 MathML 输出](https://github.com/KaTeX/KaTeX/blob/v0.19.1/src/buildMathML.ts#L278-L333)仍可能含 `span`、`semantics` 和 TeX 注释。逐式要求唯一的 `<math xmlns="http://www.w3.org/1998/Math/MathML">`，独立式保留 `display="block"`。取 `semantics` 的首个展示子树，移除外包装、注释和视觉副本，保留数学节点及允许的属性。空展示树、重复根、错误占位、缺失分子或分母等一律拒绝。
- **只输出受控的 HTML。** Markdown 路径中显式链接和图片仍会触发[默认渲染器](https://github.com/markdown-it/markdown-it/blob/15.2.1/src/renderer.ts#L94-L126)，因此去链接保留标签文字，图片只保留转义后的替代文字。允许段落、标题、强调、列表、引用、代码、简单表格和数学结构。校验围栏语言、表格对齐等属性，拒绝脚本、事件、资源 URL 和未批准样式。使用 [XmlLite](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ms752816%28v%3Dvs.85%29) 校验加临时根的自生成 XHTML 子集，禁止 DTD、外部实体并限制深度。网页输入按 §5.1 和 §6.2 处理，富文本链接另有白名单。

#### Office 复杂公式适配

[office-math.js](scripts/office-math.js) 先将独立式最外层无显式标签的 `align`、`align*` 或 `gather`、`gather*` 转为 `aligned` 或 `gathered`，不生成整篇文档的自动编号。取得经验证的展示树后再做以下处理。

- 在单个表格、每行恰有两个单元格的 `aligned` 或 `cases` 中，以原有分列位置为对齐点，每行用一个 `mtd` 和一个 `maligngroup`。分段函数保留可伸展左花括号，不添加右括号。
- 矩阵保留每个坐标，短行只从末尾补空单元格，不删除中间或边缘空位。不改写多锚点和嵌套数组。积分、箭头、粗斜体矢量及嵌套分式按原数学子树校验。
- 默认输出两款 Office 共用的标准 MathML。若出现稳定的兼容性冲突，先做 §8.3 的同源对照，必要时优先保证 OneNote 的编辑体验。

### 5.4 资源预算与隔离

| 预算 | v0.3.0 上限与口径 | 检查时机 |
|---|---|---|
| 输入 / 输出 | 原文及富文本正文投影各 ≤ 1 MiB，最终 HTML 片段 ≤ 8 MiB，按 UTF-8 字节计 | 入参、解析、分批渲染与结果复制时检查。外部 CF_HTML 最多 8 MiB + 64 KiB，原始备份总预算 10 MiB |
| HTML 结构 | 遍历最多 50,000 个节点、深度 96 | 解析后遍历时检查，解析本身也受运行时内存及时间限制 |
| 数学节点 | 每次 ≤ 500 式，每式源码去掉定界符后 ≤ 30,000 个 UTF-8 字节，已有公式也受大小限制 | 保留的 MathML 和源码参与总数检查，不把 JS 字符串长度当字节数 |
| 引擎 | `JS_SetMemoryLimit` 32 MiB，`JS_SetMaxStackSize` 1 MiB | 创建运行时后、加载脚本前设置。进程总内存与线程栈预留另测 |
| 转换时限 | 每次转换 2 秒，含引擎初始化、渲染与校验，不含等待系统剪贴板 | 单调时钟、`JS_SetInterruptHandler`、各式之间和交付前检查取消及期限 |

[QuickJS 中断](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/quickjs.c#L9083-L9104)依赖执行检查点，2 秒是协作取消目标。`maxExpand` 与 `maxSize` 分别约束宏展开和排版尺寸，不替代上述预算。发生中断或内存不足后销毁整个运行时，下一次请求从干净环境开始。禁止把输入拼入 `JS_Eval`，不暴露文件、网络、命令、动态模块加载等宿主能力。[解析异常可能带原文](https://katex.org/docs/security.html)，不得直接记录或显示。

<a id="clipboard"></a>

## 6. Windows 剪贴板协议与故障处理

<a id="capture"></a>

### 6.1 从触发到快照

**每个请求核对两个时间窗口。** `request_seq` 防止点击或收到通知后、首次成功打开前换了内容。`snapshot_seq` 防止读取完成到提交之间换了内容。二者可能因延迟呈现而不同。序列号只比较相等性，不能靠加一推断复制次数，也不作永久标识。必要版本不可用（包括返回 0）时不得清空。

1. 手动模式不常驻监听。点击时读取 [`GetClipboardSequenceNumber`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getclipboardsequencenumber) 并绑定 `request_seq`。单次模式先用 [`AddClipboardFormatListener`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-addclipboardformatlistener) 注册，再记录基线并显示就绪。忽略基线、重复和确认属于本次会话的自写通知。[`WM_CLIPBOARDUPDATE`](https://learn.microsoft.com/en-us/windows/win32/dataxchg/wm-clipboardupdate) 不携带历史内容或对应序列号，首次看到外部新版本即绑定并停止监听。30 秒期限从就绪起算，进入提交前到期即失效。自动模式用同一通知持续接收，按版本和自身窗口去重，保留一笔运行任务和至多一笔最新候补。即便新内容最终被过滤，也会淘汰尚未提交的旧任务。
2. 工作线程用自己的有效窗口调用 [`OpenClipboard(hwnd)`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-openclipboard)。遇忙可通过定时器分别等待 10、30、80 ms 再试。首次读取和最终提交都只做有限重试，每次重试前核对任务和期限。**首次打开成功后、取任何正文前**比较当前版本与 `request_seq`。不符就关闭并报告 `Stale`，不得改为处理新内容。
3. 自动与单次任务从当前剪贴板所有者窗口取得进程名，核对来源规则。按 §5.1 枚举格式及检查[隐私标志](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats)。`ExcludeClipboardContentFromMonitorProcessing` 只要存在就退出。`CanIncludeInClipboardHistory` 与 `CanUploadToCloudClipboard` 分别表示历史与同步，存在时按序列化 `DWORD` 解码。任一为 0、值非法或读取失败即跳过。缺失不等同于 1，显式的 1 不能抵消另一项限制。通过这一关之前不得调用正文格式的 `GetClipboardData`。
4. 仅复制允许的数据。先检查可读范围、各原始格式字节数和合计预算，再锁定、限长扫描并复制。对 Unicode、CF_HTML 和备份分别设置上限，防止大小相加或单位换算溢出。拒绝缺失必要终止符、非法 UTF-16、截断和无法安全备份的内容。[`GetClipboardData` 返回的句柄](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getclipboarddata)归系统所有，禁止释放，解锁后不得继续使用指针，关闭后不得再用句柄。
5. **在完成所需读取后、仍持有剪贴板时**保存 `snapshot_seq`。延迟呈现可能更新版本，若不能确认数据来自同一次打开的快照就放弃。关闭后再解码 HTML、检查候选、转换和分配新内存。期间如有取消或新请求，按 §4.4 失效。

[`CF_UNICODETEXT` 规范](https://learn.microsoft.com/en-us/windows/win32/dataxchg/standard-clipboard-formats)约定 CRLF 与终止 NUL。对实际取得的原文按 UTF-16 码元保真，保留已有 LF、CRLF、空白及反斜杠，写入时另加一个终止 NUL。对比程序发布的数据和编辑器粘贴后自行规范化的结果，分别记录。

### 6.2 CF_HTML 编解码

**写出自有格式**

用 `RegisterClipboardFormatW(L"HTML Format")` 获取格式编号。`CF_HTML` 是惯用称呼，不能假设存在固定数值。包中 HTML 按 UTF-8 编码，头部用 ASCII。以下零值都是待回填的固定宽度占位符，每行使用 CRLF。

```text
Version:1.0
StartHTML:0000000000
EndHTML:0000000000
StartFragment:0000000000
EndFragment:0000000000
<html><head><meta charset="utf-8"></head><body><!--StartFragment--><p>磁矩 <math xmlns="http://www.w3.org/1998/Math/MathML"><mi>m</mi></math></p><!--EndFragment--></body></html>
```

假设 `H` 为含末尾 CRLF 的头部，`P` 为从 `<html>` 到起始注释末尾的前缀，`F` 为正文片段，`S` 为结束注释到 `</html>` 的后缀。`bytes` 表示最终 UTF-8 缓冲区的字节数。

```text
StartHTML     = bytes(H)
StartFragment = bytes(H) + bytes(P)
EndFragment   = StartFragment + bytes(F)
EndHTML       = EndFragment + bytes(S)
```

四个偏移都从缓冲区首字节算起，结束位置指向区间后的第一个字节。固定 10 位十进制回填后头部长度不变。末尾另加一个 NUL，不计入 `EndHTML`。不要添加 BOM，不要用 UTF-16 代码单元数或显示字符数计算。用 `磁场、μ、𝑩、🧲` 做字节切片回归测试。

**读取外部格式**

[微软规范](https://learn.microsoft.com/en-us/windows/win32/dataxchg/html-clipboard-format)允许多种表示。解码器按长度解析头部，不依赖自己写出的十位模板或对整份网页作字符串搜索。

- 支持 `Version:0.9` 和 `1.0`、CRLF / LF / CR、前导零、可选 `SourceURL`。不记录地址，不访问来源。`StartHTML` 与 `EndHTML` 可同时为 `-1` 表示无上下文，不能只缺一个。
- 先检查十进制转换、加减溢出、字段冲突和缓冲区边界。有上下文时要求 `StartHTML ≤ StartFragment ≤ EndFragment ≤ EndHTML`。无上下文时片段仍须在头部之后、有效数据以内。所有切片均按字节并验证 UTF-8 边界。
- `StartSelection` 和 `EndSelection` 成对出现时，要求选区有序且包含在片段内，否则拒绝。缺省使用片段。仅在该范围识别公式来源与数学结构，必要时利用上下文辨认标签并继承样式。范围外的公式、注释和代码示例里的 `&lt;math&gt;` 均不能当作选中的公式。选区切断数学结构或无法可靠区分时跳过。
- 不支持的头部变体、重复冲突的偏移、损坏编码或截断直接退出。原始 HTML 不进入新片段。

### 6.3 提交、恢复与去重

[Windows 建议优先提供描述更完整的格式](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-enumclipboardformats)。多次 `SetClipboardData` 没有原子事务。清空前的错误保持原内容，清空后的错误必须报告实际恢复结果。

| 步骤 | 工作线程的动作 | 失败与取消 |
|---|---|---|
| 准备 | 用 `GMEM_MOVEABLE` 为两种必要格式和独立恢复副本分配内存，锁定、填充并解锁。另准备可选的 `TeXHop.Source.v1` | 必要分配、校验或备份失败则不清空。标记不可用不影响两种必要格式 |
| 复查 | 再次打开剪贴板，持有期间比较当前版本与 `snapshot_seq`。与控制器同步检查 `job_id`、取消和截止时间，并将仍有效的任务切换到提交阶段 | 版本不符、过期或已取消即退出。任务检查与阶段切换不可被另一个请求插入，不跨系统调用持有 UI 锁 |
| 提交 | 检查 `EmptyClipboard` 的返回值。成功后依次写 `HTML Format`、`CF_UNICODETEXT`，二者均成功才尝试写自写标记 | 进入提交后不在格式间响应取消。每次 [`SetClipboardData`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setclipboarddata) 成功才 `release()`。标记失败不清空、不回滚 |
| 恢复 | 必要格式写入失败时，在同一次打开中用尚未移交的独立备份补回原文和可恢复的原格式。若新 HTML 已成功而原文失败，优先补原文 | 不假定新 HTML 已消失。记录确认留下的格式。禁止在关闭后启动迟到的恢复写入 |
| 完成 | 记录写入或恢复产生的版本，成功关闭后仅当工作窗口仍持有该内容时，用关闭后的非零版本校正，再报告 `CommitResult` | 关闭或恢复状态无法确认时按未确认处理。旧任务的普通完成通知不能覆盖新任务的托盘状态，恢复不完整仍须告警 |

`CommitResult` 分别记录操作错误与最终状态。以下名称用于实现和伪剪贴板断言。

| 最终状态 | 判定与用户反馈 |
|---|---|
| `Unchanged` | 未清空，说明跳过、忙、过期或失败原因 |
| `Published` | 已确认新 HTML 和原文均可用（含补写成功），显示公式数。可选标记失败单独记录 |
| `Restored` | 用户主动恢复或提交失败后回滚，受支持原格式全部恢复。根据错误码区分两种路径 |
| `TextOnly` | 只确认原文可用且其他原格式未完整恢复，向用户说明缺失 |
| `Unconfirmed` | 原文或最终状态无法确认，明确警告可能丢失内容 |

自写标记只带随机会话标识与任务号，不能充当信任凭证。结合当前版本、自身窗口与已知提交记录去重，不直接丢弃「下一条通知」。自 v0.2 起只保留最近一次成功写回的内存快照，含 Unicode 原文、已有 HTML 和明确允许的历史／同步标志。主动恢复作为独立任务派发。先分配恢复用句柄，再打开剪贴板，核对任务、当前版本及所有者，符合条件才清空并恢复。原文写入失败时再尝试一次，部分恢复或状态不明须警告。恢复后的同一版本可手动重试，自动和单次不接收自己的写入。

Windows 可能在关闭剪贴板时合成文本格式，本机仅写 Unicode 的实测版本从 403 变为 406。只记录清空后、关闭前的版本会误禁用恢复。工作窗口接收 [WM_DESTROYCLIPBOARD](https://learn.microsoft.com/en-us/windows/win32/dataxchg/wm-destroyclipboard) 后立即作废恢复资格，再由工作线程释放快照。暂停不清除副本，外部复制、恢复成功和退出会清除。该流程不处理已粘贴到笔记中的内容，也不恢复私有令牌。

### 6.4 隐私与诊断

应用不采集遥测，不联网，不记录原文、公式、URL、令牌、任意私有格式名和带输入的异常堆栈。调试记录只含任务号、计数、分段耗时、错误码和必要的格式类别。手动兼容性测试仅记录已知标准或公开注册的格式名，未知格式记为类别。Windows 历史、云同步和第三方管理器独立运行，不能承诺系统外部不保留副本。不得移除来源隐私限制后重新发布。

### 6.5 设置、来源名单与登录启动

- 从托盘打开原生设置对话框。当前用户文件 `%LOCALAPPDATA%\TeXHop\settings.v1` 使用带版本和完整性检查的 UTF-8 文本，先写同目录临时文件再替换。首次运行手动，非法或残缺配置回到手动并提示检查，避免名单缺失后自动扩大范围。暂停、单次倒计时、备份及历史状态不写入文件。
- 全局智能、黑名单、白名单互斥，两份名单分别保存。按复制程序可执行文件名进行不区分大小写的完整匹配，每份最多 256 个名字。空白名单不自动放行任何来源。更换生效规则时取消旧任务并重建监听基线。进程名只用于偏好过滤，不能证明网站身份。
- 四个快捷键默认未注册，可逐项清除或应用推荐组合 `Ctrl+Alt+Shift` 加 M、R、P、A，依次为手动转换、恢复原始剪贴板、暂停或继续、切换自动模式。使用 [RegisterHotKey](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerhotkey) 和 `MOD_NOREPEAT`。注册新组合失败时撤销本次新增绑定，保留旧组合。保留 `Ctrl+C`、`Ctrl+X`、`Ctrl+V` 与 Word 的选择性粘贴快捷键。
- 登录启动独立于自动模式。用户主动启用时在当前用户的 Run 项登记带引号的本程序路径及 `--quiet`。移动目录后识别旧路径并允许修复。遇到不明启动命令不覆盖。静默重复启动直接退出。

<a id="build"></a>

## 7. 仓库布局与构建约定

下列目录随源码提供。自有代码许可待维护者确认，当前第三方授权声明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

```text
TeXHop/
├── DEVELOPMENT.md                  本文，开发决策与验收依据
├── ARCHITECTURE_REVIEW.md          选型依据、临时实验与原始反例
├── README.md                       面向用户的安装、操作、兼容性和隐私说明
├── VERIFICATION.md                 实测结果和待验收项
├── CHANGELOG.md                    版本记录
├── tools/                          图标生成与本地打包
├── THIRD_PARTY_NOTICES.md
├── CMakeLists.txt
├── CMakePresets.json
├── cmake/                          依赖版本、校验和、资源生成规则
├── src/
│   ├── app/                        入口、控制器、托盘、提示、设置、快捷键与工作线程
│   ├── core/                       策略、任务、转换接口、CF_HTML 编解码
│   ├── engine/                     QuickJS-NG 封装与脚本调用
│   └── win32/                      WIL、系统剪贴板和复制来源识别
├── scripts/
│   ├── convert.js                  无 DOM 的转换入口
│   ├── math-rules.js               扩展规则、表格保护和位置诊断
│   ├── rich-input.js               HTML 选区、样式、公式来源和完整性校验
│   └── office-math.js              多行对齐、矩阵及分段函数适配
├── resources/                       Win32 资源清单、图标、内嵌脚本
├── third_party/                     固定版本的上游代码、发行脚本与许可证
├── tests/
│   ├── fixtures/                    UTF-8 Markdown、Unicode 与配套 HTML 样例
│   ├── js/                          开发期脚本层测试
│   ├── unit/                        转换、编解码、伪剪贴板与状态机
│   └── integration/                 显式启用的 M1a 夹具写入与桌面测试
└── .github/workflows/               编译、测试和打包
```

### 7.1 工具链与依赖锁定

**主配置。** 使用 Git、CMake 4.5.1、Visual Studio 18 2026 生成器、[MSVC Build Tools 14.52](https://devblogs.microsoft.com/cppblog/msvc-build-tools-version-14-52-now-generally-available/) 与 Windows SDK。已验证的编译器为 `cl 19.52.37032`。用开发者终端或 `vswhere -prerelease -products *` 检查工具集。记录实际选中的版本，不能从普通 PowerShell 的 PATH 或 IDE 年份推断编译器版本。

| 评审时的 x64 构建实测 | 实际选项 | `_MSVC_LANG` | `__cpp_lib_expected` |
|---|---|---:|---:|
| CMake 4.5.1 设置 `CXX_STANDARD 23` | `/std:c++23` | 202302 | 202211 |
| CMake 4.4.0 设置 `CXX_STANDARD 23` | `/std:c++latest`，不接受 | 202400 | 202211 |
| CMake 4.4.0 仅为自有 C++ 目标显式指定模式 | `/std:c++23` | 202302 | 202211 |

[4.5.1 的映射](https://github.com/Kitware/CMake/blob/v4.5.1/Modules/Compiler/MSVC-CXX.cmake#L45-L53)在 `cl >= 19.52.37029` 时选择正式 C++23。`CXX_STANDARD_REQUIRED ON` [防止降级](https://cmake.org/cmake/help/latest/prop_tgt/CXX_STANDARD_REQUIRED.html)，不能阻止[旧映射](https://github.com/Kitware/CMake/blob/v4.4.0/Modules/Compiler/MSVC-CXX.cmake#L45-L49)使用草案模式。主配置对所有自有 C++ 目标设置 `CXX_STANDARD 23`、`CXX_STANDARD_REQUIRED ON`、`CXX_EXTENSIONS OFF`。如本机仍是 4.4.0，使用单独的兼容配置，只对 MSVC 的 C++ 编译单元显式传 `/std:c++23`，不要叠加会生成 `latest` 的标准设置。两种配置须通过同一检查，不维护旧语言标准的实现。

在自有 C++ 目标中编译以下检查。CI 同时核对实际编译日志，显式指定 `/utf-8`，对自有代码启用严格警告。评审时上游 C 代码出现 C4701、C4703 等警告，保留记录并复查，不要把自有代码的警告即错误选项强加给上游。

```cpp
#include <expected>
#include <version>
static_assert(_MSVC_LANG == 202302L);
static_assert(__cpp_lib_expected >= 202211L);
static_assert(std::expected<int, int>{41}.transform([](int n) {
    return n + 1;
}).value() == 42);
```

**依赖清单。** [本地依赖](third_party/README.md) 包括 QuickJS-NG v0.19.0、三份 UMD、parse5 与 entities 的离线包和 WIL 1.0.260126.7。配置时校验 [逐文件 SHA-256](cmake/dependencies.sha256)。升级时核对来源、传递许可、本地修改和随包声明。禁止跟踪浮动分支、引用临时绝对路径或在应用运行时下载。

以下 SHA-256 对应评审时的**具体文件**，不适用于重新打包的归档或整个 npm 包。入库前核实来源，自动生成的源码归档还需核对对应提交。

| 实验文件 | SHA-256 |
|---|---|
| [QuickJS-NG v0.19.0 源码 ZIP](https://codeload.github.com/quickjs-ng/quickjs/zip/refs/tags/v0.19.0) | `c7eebcc5f2e0280c228c4f57358e4d096b406baaf35fc083d466ed69f3c110e7` |
| `markdown-it@15.2.1/dist/browser/markdown-it.umd.min.js` | `159c396ab8f3058ee9b7a831c42e9baecf325af16c099de6a632c642ced1e77c` |
| `@mdit/plugin-tex@1.3.0/dist/cdn.umd.js` | `3392fff671bb05311b1742164108c1185d646dd5b9b693e994711a051db66a9c` |
| `katex@0.19.1/dist/katex.min.js` | `fa140498b8cfc8302cbe5e7cb1bdbc1f952bc38b3fa258ede09e73edbf9a74bc` |
| `parse5@8.0.0` + `entities@6.0.1` 的内嵌脚本，复现步骤见 [依赖说明](third_party/README.md) | `51e5b9b9b6a302cfdf148aaa265d9b57f12f317c3a10d49cf16c43e7e0aee7ce` |

随包保留 [QuickJS-NG](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/LICENSE)、[markdown-it](https://github.com/markdown-it/markdown-it/blob/15.2.1/LICENSE)、[数学插件](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/LICENSE)、[helper](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/helper/LICENSE)、[KaTeX](https://github.com/KaTeX/KaTeX/blob/v0.19.1/LICENSE)、[WIL](https://github.com/microsoft/wil/blob/master/LICENSE)、[parse5](third_party/notices/parse5.txt)、[entities](third_party/notices/entities.txt) 及其他打包依赖的声明。发布包包含 `THIRD_PARTY_NOTICES.md`，单文件程序也要提供查看入口。

### 7.2 构建与嵌入约束

1. 开启 C、C++ 和资源编译。引入子项目之前统一 [MSVC 运行库](https://cmake.org/cmake/help/latest/variable/CMAKE_MSVC_RUNTIME_LIBRARY.html)，Release 使用 `/MT`，Debug 使用 `/MTd`。用 `add_subdirectory(... EXCLUDE_FROM_ALL)` 引入 [QuickJS-NG](https://quickjs-ng.github.io/quickjs/building/)，设置 `BUILD_SHARED_LIBS=OFF`、`QJS_BUILD_LIBC=OFF`。只链接 `qjs`，保留上游 C11 设置，检查没有链接独立的 [`qjs-libc` 目标](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/CMakeLists.txt#L325-L369)或命令行工具。
2. 应用与测试共用一套资源生成规则。按 KaTeX、markdown-it、@mdit/plugin-tex、`math-rules.js`、`office-math.js`、`convert.js` 的顺序加载本地资源。富文本路径再加载 `parse5.min.js` 与 `rich-input.js`。用 `SizeofResource` 取得精确字节数 `n`，复制到 `std::string`，向 `JS_Eval` 传 `script.c_str(), script.size()`。必须满足 [`input[input_len] == '\0'`](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/quickjs.h#L1077-L1080)，不把终止符计入长度，不直接依赖 `RCDATA` 末尾字节。
3. **每个执行 QuickJS 的 EXE** 都显式设置 `/STACK:8388608`，包括 `texhop_tests`、`TeXHop` 和任何内嵌转换的交互测试程序。对可执行目标调用 `target_link_options(texhop_tests PRIVATE /STACK:8388608)` 等，不能只设置静态库。评审中只链接 `qjs` 时宿主仍预留 1 MiB，与[引擎默认限制](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/quickjs.h#L443-L445)相同。参照[上游设置](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/CMakeLists.txt#L167-L180)后实测栈预留 8 MiB，初始提交 4 KiB。[栈预留不等于实际提交](https://learn.microsoft.com/en-us/windows/win32/procthread/thread-stack-size)。
4. 在开发者终端用 `dumpbin /headers` 检查 PE 栈大小，`dumpbin /dependents` 检查外部 DLL。配合干净的离线 Windows 验证无需额外运行时安装。

**编译缓存。** 开启自动转换时工作线程用固定富文本样例预热，不读取剪贴板。未预热时由首笔有效请求从固定资源编译脚本，在同一线程的内存中保留只读字节码，绝不从文件或外部内容反序列化。每笔任务仍然新建上下文和运行时，结束时全部销毁。单个文档可复用已校验的相同公式结果，行内与独立分开，各最多 64 项，每次出现都重新计入数量和输出预算，文档结束即释放。

### 7.3 构建与测试命令

可使用第 0 节的预设，或在根目录用以下等价命令。若改用 Ninja，另设工具链与 `CMAKE_BUILD_TYPE`，不传 `-A x64`。

```powershell
cmake --version
cmake -S . -B out/build -G "Visual Studio 18 2026" -A x64 -DBUILD_TESTING=ON -DTEXHOP_ENABLE_INTERACTIVE_TESTS=OFF
cmake --build out/build --config Release --parallel --verbose
ctest --test-dir out/build -C Release --output-on-failure --no-tests=error
```

默认目标包括 `TeXHop`、`texhop_core`、`texhop_windows`、`texhop_tests` 和 `texhop_bench`。编译后可执行 `pwsh -File tools/Package.ps1` 在 `out/release` 生成 ZIP、单文件程序和 SHA-256。脚本不会上传制品。

`TEXHOP_ENABLE_INTERACTIVE_TESTS` 默认 `OFF`。单独构建辅助工具并仅检查固定夹具时运行以下命令。`--check` 只编码和回读内存字节。实际写入的 `--publish` 必须在隔离会话显式运行，详见 [验证说明](VERIFICATION.md)。

```powershell
cmake --preset interactive
cmake --build --preset interactive --parallel
.\out\interactive\Release\texhop_office_probe.exe --check
```

可另执行 `pwsh -NoProfile -File tests/integration/Test-WordRich.ps1`，默认仅在隐藏的 Word 实例中打开临时 HTML，要求 PowerShell 7.4 以上且无在用的 Word 实例。真实剪贴板参数、测试标记和范围见 [验证记录](VERIFICATION.md)。

<a id="tests"></a>

## 8. 测试与验收

### 8.1 基准样例

将下方围栏内的内容保存为 `tests/fixtures/electromagnetism.md`。复现实验使用 UTF-8 无 BOM、LF 换行、最后一行末尾无换行。另派生 CRLF、末尾换行、补充平面字符和空白变体，切勿规范化原文断言所用的副本。

```markdown
### 用磁偶极子近似验证安培力积分

圆形线圈的磁矩大小和圆心处的外磁场大小分别为
\[ m=I_1\pi R^2,\qquad B=\frac{\mu_0 I_2}{2\pi d} \]
先判断磁矩 \(\boldsymbol m\) 和外磁场 \(\boldsymbol B\) 的方向。

**安培力积分给出的精确解**
\[ F_y=\mu_0 I_1 I_2\left(\frac{d}{\sqrt{d^2-R^2}}-1\right) \]
当 \(d\gg R\) 时，保留展开式的首个非零项，得到
\[ \boxed{F_y\approx\frac{\mu_0 I_1 I_2 R^2}{2d^2}} \]
```

**结构与位置断言**

- M1 对展示结构做解析后断言。按顺序共 6 个 `math`，依次为独立、行内、行内、独立、行内、独立。首式的 `m` 和 `B` 在同一对定界符内。标题、强调、两处中文说明与公式的相对位置不变。
- 共 3 个 `mfrac`、1 个 `msqrt`、1 个 `menclose notation="box"`。第一处分母为 `2πd`。第二处分子为 `d`，分母是包含 `d²−R²` 的根式，括号内分式后的 `−1` 不能丢。方框内末式的分母为 `2d²`。检查 `μ`、`π`、上下标及两个粗斜体矢量。没有图片、重复视觉副本、TeX 注释或残留的公式源码。
- M1a 在目标应用检查原生编辑与原文回退。M2 对 CF_HTML 切片逐字节比较，对 `CF_UNICODETEXT` 解码后逐码元比较。M4 用发行构建在两款应用中重做编辑和保存重开。各层证据独立记录，升级依赖改变结构时重新核验 Office 效果。

### 8.2 回归清单

以下编号是验收约定。已有的评审实验不计为仓库测试通过。B 项检查构建产物与最小调用。T 项默认使用固定输入、伪时钟和伪剪贴板，涉及真实桌面的复验单列在 §8.3。

| 编号 | M0 验证内容 | 通过条件 |
|---|---|---|
| B01 | 干净目录配置和构建，检查编译日志、功能宏和 `expected::transform` | 自有目标正式 C++23、QuickJS C11，默认 CTest 能发现并执行测试 |
| B02 | 从没有尾部 NUL 的固定资源加载脚本，用参数往返 `磁场、μ、𝑩、🧲`、引号和反斜杠 | 资源按长度读入并补终止符，返回与输入逐字节一致，内容不能改变脚本 |
| B03 | 检查静态库与 EXE 运行库、链接目标、PE 栈和 DLL | Release 一致使用 `/MT`，仅链接需要的引擎库，运行 QuickJS 的程序栈预留 8 MiB，无额外 JS 运行时 |

**T01–T14 基本回归**

| 编号 | 输入或操作 | 必须观察到的结果 |
|---|---|---|
| T01 | §8.1 原样例及其 10 次重复 | 6 与 60 个数学节点，结构和顺序正确，统计不跨任务累加 |
| T02 | `电流 \(I_1\)，电阻 $R$。`，另起两行写 `\[a=b\]` 和 `$$c=d$$` | 行内和独立各两式。关闭单美元后仍有一个行内和两个独立式，再开启结果恢复 |
| T03 | 普通围栏、`math` 围栏、缩进代码、反引号内放公式，正文另放 `\(x\)` | 只转换正文。代码的源码、反斜杠和换行保留 |
| T04 | `价格 $10 和 $20，另有 \(x\) 和 $y$。`，再测 `US$30` 与 `\$` | 保留价格与字面美元，样例只转换两式 |
| T05 | 中文嵌套列表、简单表格与单元格内分式 | 层级、行列数、公式位置和末格文字均正确。竖线见 T15 |
| T06 | 正常式后跟未知命令，另测仅未知命令与超限宏 | 第一组转换一式并原位保留失败源码。仅失败时报告位置，超限时整段拒绝。下一请求正常 |
| T07 | 普通文字、文件、位图、RTF、只有现成公式的网页、专用数学或隐私格式 | 不清空。格式预检即可排除的内容不取正文，详见 T26。含已有和新增公式的组合见 T54 |
| T08 | 中英文、`μ`、`𝑩`、`🧲`、LF、CRLF、尾随空白 | 四个偏移按 UTF-8 字节准确切片，原始 Unicode 文本不丢换行或空白 |
| T09 | A 已读完且正在转换时复制 B | 提交前发现版本不同，丢弃 A，不能清空 B |
| T10 | 自写成功或标记失败后立即外部复制，另测多次变化在处理通知前发生 | 不回环，不无条件吞掉下一事件，按可观察到的当前版本判断 |
| T11 | 打开忙、分配或锁定失败、第二次 `SetClipboardData` 失败 | 有限重试，清空前未改变原文，清空后进入恢复分支，无重复释放 |
| T12 | Markdown 中的脚本标签、显式链接、远程图片、恶意 URL、超长输入 | 无脚本执行或网络请求。链接仅剩文字，图片替代文字安全转义，超限拒绝。富文本链接见 T66 |
| T13 | 多行 `aligned`、矩阵、分段函数、积分上下限、矢量箭头 | 断言数学结构，逐行和逐格检查见 T61–T65。另记真实 Office 编辑差异 |
| T14 | 单次模式就绪、超时、收到普通文本、暂停或退出时仍有任务 | 每次最多消费一次机会，失效任务不能开始提交，退出无监听、托盘或线程残留 |

**T15–T23 转换完整性**

T15 使用下面的原始表格。表格前放一式正确公式，专门检查部分成功。评审中默认解析得到了 `$` 和 `x` 两格，末格「结论」丢失。把第一格改为 `$\|x\|$` 又可能把范数变为绝对值，单看节点数量发现不了这类错误。

```markdown
测试 $y$

| 列1 | 列2 |
| --- | --- |
| $|x|$ | 结论 |
```

| 编号 | 输入或操作 | 必须观察到的结果 |
|---|---|---|
| T15 | 上例、上文的范数变体、额外多一列、含歧义竖线的条件概率，另测 `$\lvert x\rvert$` 和 `$\lVert x\rVert$` | 歧义或多余列整段报 `AmbiguousTable` 并定位行。后两例须保留两列、末格「结论」、正文 `y`，数学符号分别为 `∣x∣` 和 `∥x∥` |
| T16 | `正常 \(y\) 加未闭合 \(x`、正常式后未闭合的 `\[` 或 `$$`，再将坏式放入代码 | 明确未闭合时无成功片段，代码内不误报。转义前发现错误，探测不重复计数 |
| T17 | `前 \[a+b\] 后，另有 $y$`、`前 $$a+b$$ 后，另有 $y$`、`$$a$$ 后文`、两行相邻独立式 | 前两例各一独立一行内，第三例保住后文，末例仍为两式。段落不嵌套，顺序和换行命令正确 |
| T18 | `[\(a](url)\)` 与 `[\(a\)](url)` | 第一例禁止跨标签配对并拒绝整段。第二例保留一式，无链接与 URL |
| T19 | 空式、仅定义宏、同式定义后使用、相邻式或下一请求尝试使用该定义 | 空展示树拒绝，宏只在本式有效。相邻失败式保留源码，单独使用未定义宏不写回 |
| T20 | `\href`、`\includegraphics`、`\htmlClass`、`\(x%+y\)`，对照中文和合法红色公式 | 前三例即使有正确伴随式也拒绝整段。单独的第四例返回 `ParseFailed`。后两例通过 |
| T21 | 注入渲染器测试替身，返回重复根、缺命名空间、空展示树、错误占位、残留标记、非法属性或不完整分式 | 拒绝损坏输出。正常输出只去包装和注释，保留 `display`、字形与分母，正文无内部占位符 |
| T22 | 500 / 501 式，单式 30,000 / 30,001 个 UTF-8 字节，输入和输出各测恰好上限与多 1 字节，含多字节字符 | 在其他预算充足时恰好上限可过，越界报 `LimitExceeded`，无截断。可注入小预算逐项隔离 |
| T23 | 分别模拟超时、中断、堆或栈不足、主动取消，紧接着再转换基准样例 | 当次无片段，不输出异常原文，销毁运行时，新请求能完整生成 6 式 |

**T24–T31 竞态、隐私、恢复与来源兼容性**

伪剪贴板应能按步骤改变版本、控制延迟呈现、让第 N 次系统调用失败，并统计正文访问、清空、锁定、解锁、移交和释放次数。每例检查最终内容、任务状态和句柄归属。

| 编号 | 输入或操作 | 必须观察到的结果 |
|---|---|---|
| T24 | 点击转换 A 或单次模式已绑定 A，首次打开忙，重试前用户复制 B | `request_seq` 不匹配，未读 B 正文也未清空，不改绑 B |
| T25 | 打开时版本与请求相同，读取触发延迟呈现并更新版本，再分别模拟提交前不变与外部变化 | 以读完时保存的 `snapshot_seq` 复查，前者可提交，后者弃用。必要版本为 0 时不写 |
| T26 | 排除标志、两个独立的历史和同步标志取 0 / 1 / 缺失 / 损坏，混合未知私有格式 | 禁止或不明时正文读取与清空次数均为零。1 不覆盖另一项的 0，缺失不擅自补成 1 |
| T27 | 外部 CF_HTML 0.9 / 1.0、不同换行、`SourceURL`、无上下文、选区外公式、注释和代码、冲突偏移、溢出与截断 | 只认实际选区中的数学结构，坏包跳过，不记录地址。自编码往返之外必须有独立构造的字节夹具 |
| T28 | 同一任务分别在等待、读取中、转换中、提交复查前、清空后收到取消或退出 | 提交前即使结果迟到也不写回。进入提交后必须完成写入或恢复，禁止半途退出 |
| T29 | 首个或第二个必要格式失败，再让补写、原格式恢复、标记或关闭分别失败 | 覆盖 §6.3 五种最终状态。标记失败不破坏两种必要格式，恢复不全必须告警，关闭后零补写 |
| T30 | 模拟长时间延迟呈现与连续请求，M3 再用受控的延迟来源复验 | 托盘可响应暂停和退出，运行中与待处理各至多一个。迟到结果不发布，系统调用返回后安全退出 |
| T31 | [磁化强度三式](tests/fixtures/magnetization.md)与[配套 HTML](tests/fixtures/magnetization.html)、Chromium 元数据、CF_HTML 0.9 | 三式、分式与原文均保留。单次入口支持同一格式组合。未知格式和隐私限制仍在正文读取前拒绝。矛盾选区见 T46 |

**T32–T44 自动模式、恢复与用户配置**

| 编号 | 输入或操作 | 必须观察到的结果 |
|---|---|---|
| T32 | 以自动模式连续两次接收 T31 同一选区 | 每次都转换三式，保留 192 个 UTF-16 码元、分式及中文。自写不重转 |
| T33 | 受限、未知、来源不明、已有 MathML、代码、价格、转义、残缺公式及单独的 `$x$` | 禁读路径不读正文。无公式或非法输入不改写。单美元可独立触发 |
| T34 | 初始及恢复基线、重复通知、自写通知先于报告、序号回绕 | 仅新外部版本可派发，不能按数值大小推断版本先后 |
| T35 | 连续复制、取消、延迟呈现后复制普通内容 | 旧任务不能进入提交，保留最新内容 |
| T36 | 三种模式发布成功后暂停，模拟关闭时系统补充格式，再主动恢复 | 恢复原文和受支持的原格式，恢复后不重转。下一次复制使备份失效 |
| T37 | 恢复期间占用、资源不足、所有者不符、格式写入失败和关闭失败 | 清空前失败可保持原样。恢复不全与无法确认可区分，失败不越过版本边界 |
| T38 | 无公式、199 和 200 毫秒、过期通知及取消 | 确认公式以后才可触发慢速提示，旧进度不干扰新任务 |
| T39 | 预热及连续五次六式 | 不额外读取正文，次数和原文准确。真实耗时另测 |
| T40 | 临时用户配置文件往返、截断、非法名字、重复项及超限 | 模式、名单和键位可还原。损坏或保存失败不会放宽已有自动范围 |
| T41 | 三种范围与来源组合 | 自动和单次在名单外零正文读取。手动可主动补转，仍遵守隐私标志 |
| T42 | 默认键位、推荐组合、重复、冲突、交换、清除 | 默认零注册，冲突保留原键位，无遗留注册 |
| T43 | 用户登录启动命令、迁移、超长路径与陌生启动项 | 正确引用路径，迁移可修复，不覆盖无法识别的启动命令 |
| T44 | 多轮自动、暂停、恢复、名单拒绝和手动补转 | 全流程状态、计数与恢复结果一致。另做实际系统、设置与 Office 验证 |

**T45–T68 富文本与复杂公式**

用例见 [rich.cpp](tests/unit/rich.cpp)、[automatic.cpp](tests/unit/automatic.cpp) 和 [脚本测试](tests/js/convert.test.cjs)。讲义为按实际问题整理的 [HTML](tests/fixtures/lecture.html) 与 [Unicode](tests/fixtures/lecture.txt) 配对样例。多行对齐等使用[复杂公式样例](tests/fixtures/complex.md)。

| 编号 | 输入或操作 | 必须观察到的结果 |
|---|---|---|
| T45 | 磁化电流讲义 | 保留两层标题和三个列表项。「因此，」脱离列表，结论跨行内 L 加粗。两行内、一独立，无网页主题 |
| T46 | 一式 HTML 配三式原文，另测次序交换、漏式、重复式或额外正文 | 不写回，不能按纯文本兜底掩盖冲突 |
| T47 | 原始 Markdown、普通加粗网页和脚本内的伪公式 | 前者正常转换六式，后两者不生成片段 |
| T48 | 中文、表情、实体、加粗祖先、切断实体或公式、代码内选区 | 仅保留选中正文，继承强调，拒绝不完整结构和误识别 |
| T49 | 字重继承与取消、下标、局部字号、字色与高亮 | 保留局部差异，去掉页面底色和全局字体 |
| T50 | 数字开头的小标题、从 2 开始的有序列表、列表后普通段落、引用 | 标题和列表不混淆，编号、引用与段落边界正确 |
| T51 | HTML 表格中的条件概率、合并单元格与代码 | 保留竖线与单元格位置，代码不转，坏跨度拒绝 |
| T52 | 纯文本只有视觉字符，HTML 提供明确源码 | 仅在可核对的明确来源下转换。隐藏、重复属性或裸视觉字符不转 |
| T53 | 两处相同 KaTeX 双重展示和另一处新公式 | 每处只保留一个现有公式，另一式新转。不能只截取视觉副本 |
| T54 | 已有 MathML 与新 LaTeX 混排，另测纯已有或坏数学树 | 混排各计一式，纯已有跳过，危险属性、残缺分式拒绝 |
| T55 | 属性、注释、正文、行内或独立模式冲突 | 不猜测优先级，拒绝矛盾输入 |
| T56 | 代码、事件属性、SVG、脚本 | 只转有效正文，去掉事件，拒绝无法保留的活动内容 |
| T57 | 多种定界符、HTML 属性及 20 式中的一处普通错误 | 失败源码原位保留，其他式正常转换，计数独立 |
| T58 | 全部失败、未闭合、禁用命令、递归宏与带 HTML 的错误源码 | 严重错误不写。可局部保留的源码必须转义 |
| T59 | 无法保留的外层结构，分别配完整原文、冲突内容、已有公式、仅 HTML 有源码、代码 | 仅首例可按纯文本重排 |
| T60 | 手动、单次和自动分别转换并恢复同一讲义 | 输出 HTML 字节相同，Unicode 不变，原 HTML 可恢复 |
| T61 | 三行单锚点 aligned、align 和 align* | 三行、三个对齐点，分式和等号完整，无冗余列 |
| T62 | 三种 3×3 矩阵，首、中、末列有空格 | 九个位置逐格匹配，保留空位和伸展括号 |
| T63 | 三行分段函数及中文条件 | 左括号、条件顺序和每行对齐点正确，无额外右括号 |
| T64 | gathered、根式套分式、定积分与矢量 | 上下限、根号、分数、箭头和粗斜体均保留 |
| T65 | 对齐环境套矩阵及多个对齐点 | 保持原行列与嵌套层级，不合并成单对齐点 |
| T66 | 在校验层注入非法样式、属性、容器、计数及链接 | 拒绝损坏输出，富文本仅保留允许的 HTTPS 链接，其他链接转为文字 |
| T67 | HTML 公式字节、总式数、输出预算及禁用命令 | 受既有预算约束，保留已有公式也计数，不能经富文本绕开限制 |
| T68 | 工作线程处理混排、自写、内容冲突、隐私与旧备份 | 数量正确，无循环，冲突不清空，三入口保护路径零正文读取，旧备份失效 |

默认测试使用伪剪贴板和临时目录。交互构建中的 `texhop_settings_test --hidden` 仅测试自己的离屏窗口，在当前目录写出三个页面截图。`--bindings` 使用新建的临时注册表分支，短暂注册测试热键并清理。`texhop_live_test --qa-marker` 仅在用户主动准备一次性纯文本标记后执行，详见 [验证记录](VERIFICATION.md)。默认测试和 CI 均不运行这些交互命令。

<a id="office"></a>

### 8.3 Windows 与 Office 手动验收

**M1a 先验证粘贴格式。** 在 M1 之后、正式托盘开发之前，用独立且默认关闭的临时写入程序，把 M1 生成的已校验片段按 §6.2 编成 CF_HTML，与同一份夹具的 Unicode 原文一次写入。只接受固定测试夹具，不读取用户内容、不监听、不模拟粘贴。先检查偏移与字节切片，再在专用 Windows 会话、可覆盖的测试剪贴板、临时 Word 文档和可丢弃的 OneNote 测试页中运行。正式通用编解码、竞态和恢复仍由 M2 交付。

1. 先粘贴未经转换的混合文本作对照。再把同一对格式分别粘到 Word 和 OneNote 的普通正文，使用默认 `Ctrl+V`。失败时另测「保留源格式」。记录应用、构建号、更新渠道、粘贴选项和两种格式的组合。
2. 逐式确认 6 个公式都能进入编辑状态。把第一处分母的 `d` 改成 `2d`，撤销，保存并重开后再次编辑。Word 可辅助检查 `Document.OMaths.Count`。分别记录可编辑数量和样式偏差，检查首式间距、高括号、负号、矢量、方框、正文顺序及有无图片和重复源码。
3. 在记事本粘贴相同结果，核对原文。加测单式、相邻独立式、表格内公式和 T13，区分对齐占位与矩阵刻意留下的空格，确认行列没有移位。
4. 如果出现稳定失败，先排除版本、粘贴偏好、偏移和命名空间问题。保留脱敏最小输入，再依次对照原始 MathML、只修正一处的 MathML、Office 条件注释中的 OMML 和直接嵌入的 OMML。每次只改一个变量。没有实证前不改默认路径。
5. v0.3.0 对照讲义原 HTML、纯文本重排和富文本转换。检查第三个列表项后「因此，」恢复为普通段落，后半句跨 L 加粗，下一节仍为小标题。修改线元并撤销，再保存重开。复杂六式检查三行等号、空格位置、分段括号与中文条件。修改左端长度后再次核对对齐，向一个空格输入数字再撤销。分别记录实际粘贴与打开 HTML 文件的结果。

**M3 验证应用交互，M4 重做完整验收。** M3 在隔离会话用托盘手动和单次模式跑通复制、跳过、取消及退出，复验 T14、T30。M4 用发行构建重复以上步骤，再分别测试 ChatGPT 网页、Codex 桌面端和 Qwen 网页的「复制回答」与「选中后复制」，补测列表、表格、嵌套分式和中英文混排。记录允许公开的格式类别、来源、复制方式、目标版本、可编辑数与失败原因。

兼容性按组合标为通过、有条件通过、失败或未测试。依赖特定粘贴选项才能成功的只记有条件通过。没有环境的项目保留未测试，不能用临时程序的结果替代发行构建。若一款应用未通过核心编辑测试，只能对已通过的组合声明支持。

**可选的独立对照。** 已安装 [Pandoc 3.11](https://pandoc.org/MANUAL.html#math-rendering-in-html) 时，可在工程根目录分别生成 HTML 与 DOCX。输出不作为粘贴验收证据。

```powershell
New-Item -ItemType Directory -Force -Path out | Out-Null
pandoc "tests/fixtures/electromagnetism.md" -f markdown+tex_math_single_backslash+tex_math_dollars -t html5 --math-method=mathml --wrap=none -o "out/pandoc-reference.html"
pandoc "tests/fixtures/electromagnetism.md" -f markdown+tex_math_single_backslash+tex_math_dollars -o "out/pandoc-reference.docx"
```

<a id="performance"></a>

### 8.4 发行构建性能目标

下表为 Release x64 目标。§2.5 只测临时转换路径。记录 CPU、Windows 构建号、编译器、依赖版本、次数、中位数和 P95，分开测 EXE 启动、剪贴板等待与读取、引擎初始化、渲染、校验、编码与提交。

| 指标 | 初始目标 | 口径 |
|---|---:|---|
| 便携 EXE | < 5 MiB | 含脚本和资源，不计 PDB、压缩包和文档 |
| 待机占用 | < 10 MiB | 启动空闲和完成转换后各等待 60 秒，分别记录私有工作集及 Private Bytes |
| 空闲 CPU | 接近 0% | 观察 60 秒，无内容轮询和持续忙等 |
| 普通样例端到端耗时 | < 50 ms | 6 式从收到请求到完成剪贴板写回。分别报告启动后首次与同进程重复请求，目标以重复请求 P95 判定，包含每次按需创建引擎的成本 |
| 大样例稳定性 | 无崩溃、无持续增长 | 60 式和 500 式分别重复 100 次，核对输出、峰值、私有内存与句柄趋势。另测接近输入上限的中文段落 |
| 外部依赖 | 无额外运行时安装、无应用网络请求 | 在干净的离线 Windows 环境启动、转换、退出 |

不要为了满足包体或延迟目标而放弃原文保护、超限处理或数学结构正确性。性能未达标时公布实测值与瓶颈，避免把目标写成宣传数据。

<a id="plan"></a>

## 9. 开发计划与发布条件

### 9.1 v0.1.0 分阶段交付

| 里程碑 | 开发任务 | 完成条件 |
|---|---|---|
| M0　建立工程 | CMake 4.5.1、正式 C++23、C11、固定 QuickJS-NG、资源加载、默认非交互测试与 Windows CI | 干净目录通过 B01–B03。能证明真实语言模式、参数往返、栈预留和链接依赖 |
| M1　离线转换 | 固定三份脚本和声明，完成公式边界、表格保护、渲染、结构校验、诊断与预算 | §8.1 及 T01–T06、T12、T15–T23 通过，记录 T13 的离线结果。无需 Office 或真实剪贴板 |
| M1a　最小 Office 验证 | 固定 WIL，建立默认关闭的固定夹具写入程序。先验证 §8.3 的两种格式，再投入正式桌面开发 | 记录 Word、OneNote 和记事本结果、偏差与最小反例。缺少环境时标未测试，可继续独立的 M2 工作，保留待验项 |
| M2　协议与并发 | 完成 CF_HTML 读写、策略、伪剪贴板、双时点版本检查、取消、备份与恢复 | 默认测试通过 T07–T11、T14、T24–T30 的非交互部分。能重现延迟返回、错误连续发生和部分恢复 |
| M3　Windows 集成 | 用 WIL 接入正式适配层，完成双线程、托盘、单实例、两种模式及退出清理 | 隔离环境跑通真实复制与粘贴，复验 T14、T30。托盘保持响应，退出无残留 |
| M4　兼容与发布准备 | 用发行构建完成 §8.3、§8.4，核对干净离线运行、兼容性、许可、README、CI 与打包 | 全部默认测试通过。对外支持的组合通过核心编辑性验证，公开已知差异和未测项 |

**v0.1 状态。** M0、M1、M2 已完成默认自动验收。M1a 的夹具工具和 M3 的托盘程序已实现，M4 已完成本地构建、性能抽测、打包和部分兼容验证。v0.1.1 补充 T31 与真实选区验证。真实交互、干净离线系统及远程 CI 结果独立记录，当前按预览版交付。

### 9.2 v0.2.0 自动转换与设置

v0.2.0 按 P0、P1 顺序实施。优先复用 v0.1.1 处理 Codex 选区的已验证路径，在接入连续监听前补齐来源筛选和隐私检查。

| 阶段 | 实施范围 | 验收 |
|---|---|---|
| P0 · M5 | 自动模式、来源识别、连续监听、去重与最新任务调度 | T32–T35 |
| P0 · M6 | 最近一次恢复、200 ms 自适应提示、固定脚本预热 | T36–T39，实测三式与六式 |
| P1 · M7 | 原生设置窗口、配置持久化、来源名单 | T40–T41，设置页操作 |
| P1 · M8 | 四项全局热键和当前用户登录启动 | T42–T43，注册冲突与路径修复 |
| M9 | 跨模式回归、Office 兼容、性能、文档、便携包 | T44 和 §8.3、§8.4，已测与未测分开记录 |

P0、P1 功能已落地。本地预览版的验收结果与性能边界见 [VERIFICATION.md](VERIFICATION.md)。无间隔高频测试仍有剪贴板争用，不能承诺快速粘贴必定赶上转换。后续优化应同时记录普通间隔与无间隔压力结果。

### 9.3 v0.3.0 富文本保真与复杂公式

| 阶段 | 交付物 | 回归 |
|---|---|---|
| M10 | 讲义双格式夹具、矛盾选区、无公式和旧版重排对照 | T45–T47 |
| M11 | parse5 实测、选区裁剪、结构和局部样式保留 | T48–T51 |
| M12 | 多种公式来源、双重展示去重、已有公式与新式混排 | T52–T56 |
| M13 | 逐式容错与计数、回退和提示、三种入口统一及恢复 | T57–T60 |
| M14 | 对齐、矩阵空位、分段函数、复杂表达式与 Word 对照 | T61–T65 |
| M15 | 校验、限额、隐私回归、性能、文档、许可与便携发布包 | T66–T68 和 §8.3、§8.4 |

以上功能已实现并完成本地打包。Windows 真实剪贴板与 Word 结果见 [验证记录](VERIFICATION.md)。保留 OneNote 实际粘贴、编辑、撤销与重开为手动验收项。无间隔连续写入仍可能超过 50 ms。

### 9.4 后续版本

| 版本 | 重点 | 进入条件 |
|---|---|---|
| 后续预览版 | 扩充真实来源兼容矩阵，核对 OneNote、优化高频剪贴板争用和复杂排版 | 按来源、复制方式与目标构建保留脱敏最小反例和对照结果，不记录私有格式名或正文 |
| v1.0.0 | 稳定剪贴板协议和兼容性矩阵，完善文档、国际化、可复现构建。按反馈推进反向复制为 LaTeX 和 DOCX 导出 | 主流程稳定，新增能力有独立测试。反向转换明确说明不能保证还原原作者宏和排版 |

当前快捷键通过 [RegisterHotKey](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerhotkey) 注册并允许修改。讨论中曾举例的 `Ctrl+Alt+V` 与 [Word 的选择性粘贴](https://support.microsoft.com/zh-cn/word/keyboard-shortcuts-for-use-with-shapes-wordart-and-text-boxes-for-word)冲突，不作为固定默认值。应用级过滤只能可靠使用可取得的进程信息，不能把 Edge 进程名等同于某个网页域名。

### 9.5 每个版本的交付清单

- [ ] 从干净目录重建，检查实际 C++23、C11、CRT、栈预留、DLL、脚本哈希、传递许可和第三方修改记录。
- [ ] 默认自动测试全部通过。新增修复附最小化输入和回归用例。真实桌面验收单独记录，不把未执行的检查计为通过。
- [ ] 对照默认转换和拒绝路径，检查敏感格式零正文读取、版本失效、取消、恢复告警、无联网、无内容日志、无管理员权限要求。
- [ ] 更新支持的来源、复制方式、Office 构建、可编辑数、已知限制和实测性能。核对离线目标机和单文件许可入口。
- [ ] 输出 Release x64 便携程序、SHA-256、变更记录、使用说明、依赖版本与第三方许可。首次发布前确认 MIT 许可及版权署名。
- [ ] 正式发布前复查隐私说明、实测性能和回退策略。只有维护者明确决定发布时才上传二进制或创建公开 Release。

## 10. 需要保留的设计决策

| 决策 | 理由 | 何时重新评估 |
|---|---|---|
| 先做 Windows 独立工具 | 同时覆盖网页和桌面来源，避免维护两套 Office 插件 | 某一来源缺失结构，且只能从网页 DOM 找回时评估浏览器扩展 |
| 混排采用 HTML + Presentation MathML，另附 Unicode 原文 | Word 原型与本版 HTML 导入测试支持此路线，保留正文位置与可编辑性 | M1a 或 M4 出现可复现的导入缺陷时，先做单变量对照 |
| 自动模式主动开启，界面和剪贴板操作分线程 | 尽量不接触无关内容，避免来源延迟使托盘失去响应 | 扩大自动适用范围前复验来源、竞态、隐私和恢复 |
| 优先保留富文本，普通单式解析失败保留源码，无法证明完整性时不提交 | 同时保留原意、局部排版及可继续编辑的公式，避免丢失负号、列或整式 | 只有正文与公式可完整对照时才允许重排。新增例外须附逐式和目标应用的对照证据 |
| 保留无 UI 的转换核心，每个请求独立引擎 | CI 能脱离 Office 测试，降低跨任务状态残留 | §8.4 证明初始化是实际瓶颈后再评估常驻。若以后需要硬超时或第三方脚本，再评估子进程隔离 |

后续改变选型或行为时，同步更新接口、对应的回归用例、里程碑和本文件。发布前最终检查第 8 节的中文笔记能否在声明支持的每款应用中完整编辑。
