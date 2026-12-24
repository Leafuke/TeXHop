# TeXHop v0.1 技术选型与架构评审

2026-12-24　｜　评审对象为 [DEVELOPMENT.md](DEVELOPMENT.md) 的 Windows x64 便携版方案。根目录在评审前只有设计文档。下文区分既有原型、这次在临时目录运行的实验和待验证的设计建议。

**建议把自有代码升到正式 C++23，保留 Win32、QuickJS-NG、markdown-it、KaTeX 和 HTML + MathML 路线。** 富文本用 `HTML Format` 携带正文和公式，`CF_UNICODETEXT` 保存原始 Markdown。首版要优先防止两类误操作。一是提示转换成功，实际却漏掉公式或正文。二是用户点击转换 A 后又复制了 B，工具误把 B 当成此次任务。

| 关注点 | 对应原文 | 建议调整 | 验收证据 |
|---|---|---|---|
| 开工前 | §3、§4.3、§7 | 固定 C++23 模式与 QuickJS-NG 原生版本，补齐脚本结尾和栈约束 | 构建记录给出实际编译选项、功能宏和 EXE 栈大小 |
| 影响正确性 | §5、T05、T06、T12 | 在 Markdown 转义、表格拆列前发现歧义，显式拒绝 KaTeX 降级输出 | 一式正确、另一式损坏时，整次不写回。校验表格最后一格和数学符号 |
| 影响原文与响应 | §1.2、§4、§6 | 托盘线程只调度。取快照前和提交前各核对一次版本 | 模拟来源延迟返回、首次打开前换内容、清空后写入失败 |
| 影响产品方向 | §2、§8.3、§9 | 把 OneNote 和 Word 最小粘贴试验提前到 M1 后，M4 仍做正式回归 | 普通正文粘贴后能改分母、撤销、保存并重开，记事本原文完整 |

## 1. C++23 值得用，但要验证编译器收到的选项

Windows 是唯一目标平台，当前文档未要求支持更旧的编译器，也没有现存代码需要迁移。微软已将正式 `/std:c++23` 纳入 [MSVC Build Tools 14.52](https://devblogs.microsoft.com/cppblog/msvc-build-tools-version-14-52-now-generally-available/)。本机通过 `vswhere -prerelease -products *` 找到 VS 2026 Community 18.13，其中有 14.44 与 14.52 两套工具。以下实测使用 `cl 19.52.37032`、SDK 10.0.26100.0、Visual Studio 18 2026 生成器、x64 Release。

| 最小工程实测 | MSBuild 实际选项 | `_MSVC_LANG` | `std::expected` 及 `transform` |
|---|---|---:|---|
| CMake 4.4.0，`CXX_STANDARD 20` | `/std:c++20` | 202002 | 未定义 `__cpp_lib_expected` |
| CMake 4.4.0，`CXX_STANDARD 23`，要求标准、关闭扩展 | `/std:c++latest` | 202400 | 通过，宏值 202211 |
| CMake 4.4.0，仅对 C++ 显式选定模式 | `/std:c++23` | 202302 | 通过，宏值 202211 |
| CMake 4.5.1，`CXX_STANDARD 23`，要求标准、关闭扩展 | `/std:c++23` | 202302 | 通过，宏值 202211 |

[4.4.0 的映射](https://github.com/Kitware/CMake/blob/v4.4.0/Modules/Compiler/MSVC-CXX.cmake#L45-L49)解释了这个差异。[4.5.1 的映射](https://github.com/Kitware/CMake/blob/v4.5.1/Modules/Compiler/MSVC-CXX.cmake#L45-L53)对 `cl >= 19.52.37029` 选择正式 23，较旧编译器仍可能选 `latest`。`CXX_STANDARD_REQUIRED ON` [防止降级](https://cmake.org/cmake/help/latest/prop_tgt/CXX_STANDARD_REQUIRED.html)，无法约束所有编译器只使用这一版语言。

本机另用临时安装的 CMake 4.5.1 重建了下节的原生测试程序。编译记录确认宿主用 `/std:c++23`、QuickJS 用 C11，基准 HTML 和 31 个边界输入的结果与 4.4.0 显式指定 C++23 时完全一致。

**推荐配置**　开发机和 CI 固定已验证的 CMake 4.5.1 与 MSVC 14.52 组合，给自有 C++ 目标设置 `CXX_STANDARD 23`、`CXX_STANDARD_REQUIRED ON`、`CXX_EXTENSIONS OFF`。若沿用本机 4.4.0，在这套 MSVC 上仅对 C++ 目标显式传 `/std:c++23`，避免再叠加会生成 `latest` 的标准选项。CI 输出编译命令并验证 `_MSVC_LANG == 202302L` 及 `__cpp_lib_expected >= 202211L`。给 QuickJS 保留上游 C11 设置。目前没有必须依赖 C++26 的需求。

**实际收益在接口。** §4.3 用文字规定了成功条件，但草案中的 `ConvertResult` 类型仍能构造出 `Converted` 搭配空片段或非零错误数的值。`Outcome` 也混入了剪贴板才会遇到的 `Busy`、`Stale`。建议把转换结果与错误分开，只有校验通过后才构造 `RenderedFragment`。

```cpp
using Conversion = std::expected<RenderedFragment, ConvertReason>;
using EncodedHtml = std::expected<CfHtmlBytes, CodecError>;

Conversion Converter::convert(std::string_view markdown,
                              const Limits& limits,
                              std::stop_token stop);
```

- `ConvertReason` 区分无公式、语法错误、禁止命令、超限和取消。无公式在 UI 显示为跳过。错误只带位置、公式序号和稳定原因码。引擎异常在边界转换，避免原文进入诊断。
- 输入策略负责 `AlreadyStructured` 和敏感格式，剪贴板层负责忙、过期和实际写入状态。单个 `WriteFailed` 无法说明清空后还剩下哪些格式，提交另设结果类型，见第 4 节。
- 若项目确实要支持团队现有的旧 MSVC，保留 C++20 也能完成全部功能，标准库已有 `jthread`、`stop_token` 和 `span`，用 `variant` 表示互斥结果即可。现阶段无需为两套标准维护两种公共接口。用户机器的部署约束主要由运行库、系统 API 及实际导入的 DLL 决定。

## 2. 原生验证与引擎选择

### 2.1 用同一份电磁学输入比较

本次把 [§8.1](DEVELOPMENT.md#tests) 的代码块提取为 UTF-8，在临时 CMake 工程中静态链接 QuickJS-NG。用 `RCDATA` 内嵌 UMD 脚本，单个 `std::jthread` 内创建运行时，通过 `JS_NewStringLen` 和 `JS_Call` 传递内容。解析器为 [markdown-it 15.2.1](https://github.com/markdown-it/markdown-it/tree/15.2.1) 和 [@mdit/plugin-tex 1.3.0](https://registry.npmjs.org/@mdit/plugin-tex/1.3.0)。本机另用 [Pandoc 3.11](https://pandoc.org/MANUAL.html#math-rendering-in-html) 直接生成 HTML 对照。以 XML 解析器检查该样例的节点、命名空间和展示子树。

| 路线 | `math` 行内 / 独立 | 分式 / 根式 / `menclose box` | 对 v0.1 的意义 |
|---|---:|---:|---|
| QuickJS-NG 0.19.0 + KaTeX 0.19.1 | 3 / 3 | 3 / 1 / 1 | 两个矢量均有 `mathvariant="bold-italic"`，符合当前结构断言 |
| 同一宿主和定界符插件 + Temml 0.14.1 | 3 / 3 | 3 / 1 / 0 | 粗斜体用 Unicode 数学字母。方框靠 CSS 边框，清理样式后可能丢失 |
| Pandoc 3.11 → HTML5 + MathML | 3 / 3 | 3 / 1 / 1 | 适合作为独立核对。标签组织与字符表示有差异，比较语义和结构即可 |

[Temml](https://temml.org/docs/en/administration)（[MIT](https://github.com/ronkok/Temml/blob/abf3a71247c3b7a7469f533da7025c5dfa6b7056/LICENSE)）可用 `xml: true, annotate: false, wrap: "none"` 直接输出有命名空间的 MathML。实测脚本 169,123 字节，KaTeX 为 273,081 字节，相差约 102 KiB。它的 [`\boxed` 实现](https://github.com/ronkok/Temml/blob/abf3a71247c3b7a7469f533da7025c5dfa6b7056/src/functions/enclose.js#L72-L75) 与本次观察一致。现有体积预算足够，应保留 KaTeX。这里未判定 Office 必然丢失 CSS 方框。

### 2.2 性能基线与局限

处理器 Intel Core Ultra 5 338H，Windows 11 构建 26300.10251。下表为 CMake 4.4.0 显式 C++23、`/MT`、QuickJS-NG 0.19.0、KaTeX 的单轮测量。计时包含 UTF-8 传入、解析、渲染、结果复制回原生字符串。运行时内存限制 32 MiB，JS 栈限制 1 MiB。复用前已运行边界样例。P95 按排序后第 `ceil(0.95 × n)` 个值取样。

| 测试场景 | 次数 | 中位数 | P95 |
|---|---:|---:|---:|
| 6 式，每次重建、加载脚本、转换并销毁引擎 | 31 | 26.30 ms | 28.85 ms |
| 6 式，复用引擎 | 101 | 1.65 ms | 2.07 ms |
| 60 式，原样例重复 10 次 | 31 | 16.53 ms | 19.47 ms |
| 500 式，原样例重复 83 次另加两式，独立压力轮次并逐次比对结果 | 100 | 211.00 ms | 224.90 ms |

- 500 式连续 100 次与首次输出逐字节一致，压力测试开始和结束时分别强制 GC，两次 `memory_used_size` 均为 2,103,705 字节。500 式再加中文短段落到 1,048,247 字节，3 次中位数 455 ms。样例的复杂度有限，尚未测进程峰值、句柄趋势和最坏情况。
- 这份临时 EXE 为 1,794,048 字节。`dumpbin /dependents` 只列出 `KERNEL32.dll` 和 `api-ms-win-core-synch-l1-2-0.dll`。未含完整的清理校验、托盘、剪贴板、图标和许可资源。没有测 EXE 冷启动、空闲 60 秒或真实点击到写回。不能据此宣布 §8.4 达标。
- **首版按需创建，一次请求内复用，完成后先释放。** 6 式重建也有机会满足延迟目标，还能减少任务间状态残留。若真实重复操作的 P95 超标且瓶颈在加载脚本，再引入空闲回收计时器。分别记录等待剪贴板、读取、初始化、渲染、校验和提交的时间。

### 2.3 原生集成中的两项必要修正

优先锁定 [QuickJS-NG v0.19.0](https://github.com/quickjs-ng/quickjs/releases/tag/v0.19.0)（[MIT](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/LICENSE)）。这版含安全修复和中断后的对象管理修复。本次还编译了 v0.18.0，6 式 HTML 及 31 个边界输入汇总的 JSON 与 0.19.0 对应文件逐字节相同。这只能说明这组样例一致。原文中 Python 绑定的版本不用于锁定 C 库。

1. **嵌入脚本要补一个 NUL。** §7.1 按 `SizeofResource` 读长度是对的，但 [`JS_Eval` 明确要求 `input[input_len] == '\0'`](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/quickjs.h#L1077-L1080)。复制资源的恰好 `n` 字节到 `std::string`，传 `c_str(), size()`，长度不含终止符。只评估受控资源。剪贴板内容始终作参数。
2. **宿主和测试 EXE 都要核对栈预留。** [上游构建](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/CMakeLists.txt#L167-L180) 给自己的 Windows 可执行文件预留 8 MiB，[默认 JS 栈限制](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/quickjs.h#L443-L445) 却已达 1 MiB。本机父工程只链接 `qjs` 时，PE 栈预留仍是 1 MiB。显式加 `target_link_options(... PRIVATE /STACK:8388608)` 后预留 8 MiB，初始提交 4 KiB。[预留和实际提交的区别](https://learn.microsoft.com/en-us/windows/win32/procthread/thread-stack-size)对解读待机指标很重要。

构建时在引入第三方目标前统一 [MSVC 运行库](https://cmake.org/cmake/help/latest/variable/CMAKE_MSVC_RUNTIME_LIBRARY.html)。用 `add_subdirectory(... EXCLUDE_FROM_ALL)` 引入源码，只链接 `qjs`，设 `BUILD_SHARED_LIBS=OFF`、`QJS_BUILD_LIBC=OFF`，不注册文件、系统或模块加载接口。[上游仍定义独立的 `qjs-libc` 目标](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/CMakeLists.txt#L325-L369)，应检查最终链接内容。此次构建成功，第三方 C 源码出现 C4701/C4703 等警告，临时目录触发 MSB8029。建议只对自有目标启用“警告视为错误”，第三方警告留档复查。

## 3. 转换器应如何判断成功

§4.3 的“有公式、片段非空、没有解析失败”还不够。**如果某一式从未被识别，KaTeX 根本没有机会报错。** 应在 Markdown 解析阶段记录已识别的公式与明确但未闭合的定界符，再逐个核对渲染结果、所在段落或单元格和公式结构。计数由最终通过验证的节点汇总。

### 3.1 在信息丢失之前处理歧义

下面的最小输入可直接加入 T05。表格前单独放一个能成功转换的公式，使测试能够发现“部分成功”。

```markdown
测试 $y$

| 列1 | 列2 |
| --- | --- |
| $|x|$ | 结论 |
```

本次实测所得两格是 `$` 和 `x`，末尾“结论”消失，文档仍有一式成功。[GFM 表格规范](https://github.github.com/gfm/#tables-extension-)允许忽略多余单元格。markdown-it 15.2.1 在 [`escapedSplit`](https://github.com/markdown-it/markdown-it/blob/15.2.1/src/rules_block/table.ts#L13-L43) 后[按表头列数生成单元格](https://github.com/markdown-it/markdown-it/blob/15.2.1/src/rules_block/table.ts#L180-L209)，此时行内数学规则还未运行。

再将第一格依次改为 `$\|x\|$` 和 `$\lVert x\rVert$`。前者中的反斜杠被表格规则消耗，输出单竖线 `∣x∣`，后者输出双竖线 `∥x∥`。两个结果的公式数和列数都相同。数学笔记不能接受这种静默变化。

**首版建议**　在表格规则切分原始行之前，检查表头与数据行的数学边界。仅对确认属于公式的范围保护内部竖线并保留原始反斜杠。遇到无法区分的管道符或多余列，整次跳过并报告表格行号。可先实现“歧义即拒绝”，保留普通表格与无歧义的 `\lvert`、`\lVert` 写法。不要在生成 HTML 后尝试恢复单元格。测试同时断言列数、最后一格、公式位置和单/双竖线。

### 3.2 有条件复用数学插件

[`@mdit/plugin-tex 1.3.0` 的 UMD 文件](https://cdn.jsdelivr.net/npm/@mdit/plugin-tex@1.3.0/dist/cdn.umd.js) 为 4,630 字节，已在无 DOM 的原生 QuickJS 里跑通。它的 [peerDependencies](https://registry.npmjs.org/@mdit/plugin-tex/1.3.0) 覆盖 markdown-it 15.2.1。优先复用[美元边界、反斜杠奇偶、链接标签末尾限制和多行结束位置缓存](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/src/plugin.ts)。固定本地脚本时核对 [插件](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/LICENSE) 与 [helper](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/helper/LICENSE) 的 MIT 声明。

```js
md.use(globalThis.mdItPluginTex.tex, {
  delimiters: "all",
  allowInlineWithSpace: false,
  mathFence: false,
  render: renderFormula
})
```

用该配置，T02 得到行内和独立各两式，T04 保住两个价格并转换两式，含反引号和 `math` 围栏的样例只转换正文。关闭单美元时，单独禁用 `math_inline_dollar` 能保留 `$$`，建议缓存两套只读配置，避免模式串到下一次任务。[规则注册位置](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/src/plugin.ts#L483-L540)

| 需要补的用例 | 原生实验或上游证据 | TeXHop 的处理 |
|---|---|---|
| `正常 \(y\) 加未闭合 \(x` | 实测返回 1 式，末尾变为 `(x`。[上游也允许未闭合块退回正文](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/__tests__/unclosed-block.spec.ts#L85-L103) | 在通用转义消耗反斜杠前记录错误，排除代码和已转义文字。规则的 `silent` 探测阶段不写诊断 |
| `前 \[a+b\] 后，另有 $y$`、`前 $$a+b$$ 后，另有 $y$` | 两例均只得到 `y`。[上游的尾随正文测试](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/__tests__/tex.spec.ts#L368-L385) | 在单美元和通用转义前识别段中独立式，再按段落拆分，保留前后文字。无法安全拆开强调、链接或列表时拒绝 |
| `[\(a](url)\)` 和 `[\(a\)](url)` | [上游链接范围测试](https://github.com/mdit-plugins/mdit-plugins/blob/9f02fe8110ff5ea45f89e24605f9abfba59aefeb/packages/plugin-tex/__tests__/posmax.spec.ts) | 前者拒绝跨界配对，后者留公式去链接 |
| `\[\]`、仅含 `\gdef` 的公式 | 实测空块 `\[\]` 与仅定义宏都可得到空 `mrow` | 空展示树不计成功。首版明确宏仅限单式，跨式共享另立需求 |

可以参考 KaTeX 的 [`findEndOfMath`](https://github.com/KaTeX/KaTeX/blob/v0.19.1/contrib/auto-render/splitAtDelimiters.ts#L16-L42) 跟踪花括号深度与转义，扫描范围限定在当前 Markdown 节点。若外层补丁已需重复扫描大多数输入，就把小范围定界符代码连同许可和测试引入项目，统一实现诊断。避免用两套扫描器分别猜测是否有公式。另一候选 [markdown-it-texmath 1.0.0](https://github.com/goessner/markdown-it-texmath/blob/1513a2041af4ce5e48a7e5a086e77ec536da9f79/texmath.js#L128-L139)（[MIT](https://github.com/goessner/markdown-it-texmath/blob/1513a2041af4ce5e48a7e5a086e77ec536da9f79/license.txt)）会捕获渲染异常并输出带错误消息的 HTML，与整段失败策略冲突。

### 3.3 KaTeX 返回字符串也可能表示降级

§5.3 的 `trust: false`、`throwOnError: true` 应保留其安全意图。实测未知命令 `\nonsense` 抛出 `ParseError`，而 `\href`、`\includegraphics`、`\htmlClass` 都能返回合法的 `math` 根及带命令名的红色 `mtext`。[KaTeX 参数文档](https://katex.org/docs/options.html)和 [`href` 处理器](https://github.com/KaTeX/KaTeX/blob/v0.19.1/src/functions/href.ts#L21-L26)说明了原因。另一个例子是 `\(x%+y\)`，默认输出只剩 `x`。

以下是实测有效的**局部防护**。每式新建标志，`trust` 对每次授权请求都返回 `false`。严格模式回调可记录分类，避免保存原始错误文字。

```js
let blocked = false
let commentAtEnd = false
const raw = katex.renderToString(tex, {
  output: "mathml", displayMode, throwOnError: true,
  maxExpand: 800, maxSize: 100,
  trust() { blocked = true; return false },
  strict(code) {
    if (code === "commentAtEnd") commentAtEnd = true
    return "ignore"
  }
})
if (blocked || commentAtEnd) throw new Error("RejectedFormula")
```

在原生 0.19.0 对照程序中，相同的回调策略使这四例都进入失败分支，基准 6 式的 HTML 与原先逐字节相同。该配置仅用来定位这四种情形。生产版需对 [`strict` 的其他分类](https://github.com/KaTeX/KaTeX/blob/v0.19.1/src/strict.ts#L21-L75)逐项制定策略，保留 `\text{中文}` 测试。不要通过匹配颜色判断出错，正常公式可以主动用红色。[KaTeX 异常可能携带输入](https://katex.org/docs/security.html)。

**再做两层输出约束。**

- `html: false, linkify: false` 仍会为显式 Markdown 链接和图片生成 `a href` 与 `img src`。实测覆盖 `link_open`、`link_close` 为空串并把 `image` 改为转义替代文字，才消除了测试中的外链。检查[默认渲染器](https://github.com/markdown-it/markdown-it/blob/15.2.1/src/renderer.ts#L94-L126)及表格样式、围栏语言属性等所有出口。整段输出按允许的标签和属性生成。
- [KaTeX 的 MathML 模式](https://github.com/KaTeX/KaTeX/blob/v0.19.1/src/buildMathML.ts#L278-L333)仍有 `span`、`semantics` 和 TeX 注释。只解包受控版本的输出，要求每式一个带命名空间的 `math`，保留 `display`、首个展示子树及数学属性。本次在测试端提取展示子树后，去掉了 6 条注释，仍保留 3 个分式、1 个根式、1 个方框和两个粗斜体变量。可试 `xhtmlOut: true` 配合 [Windows XmlLite](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ms752816%28v%3Dvs.85%29) 校验自生成片段，禁 DTD、限制深度、拒绝未知结构。原始网页是任意 HTML，不能把同一 XML 校验器当浏览器解析器。

`maxSize` 限制排版尺寸，`maxExpand` 限制宏展开。还需分别限制输入、单式、总式数、输出 UTF-8 字节、栈和运行时内存。JS 字符串长度不能充当 UTF-8 字节数。在渲染前、各式之间、复制结果前分别检查预算。[QuickJS 的中断机制](https://github.com/quickjs-ng/quickjs/blob/v0.19.0/quickjs.c#L9083-L9104)依靠执行期间的检查点，2 秒属于合作式取消目标。中断或内存不足后销毁整个运行时，下个任务重建。固定脚本不得暴露系统能力。若日后开放第三方脚本或要求硬超时，再评估让同一 EXE 以子进程方式隔离转换。

## 4. 剪贴板与任务调度

### 4.1 把延迟读取移出托盘线程

§4.4 把格式筛查、快照和提交交给主线程。`OpenClipboard` 忙时用定时器重试是合理的，但已经打开后，`GetClipboardData` 仍可能触发来源程序的延迟呈现。微软说明 [等待 `WM_RENDERFORMAT` 最长可达约 30 秒](https://devblogs.microsoft.com/oldnewthing/20220608-00/?p=106727)。脚本的超时回调对此无能为力。

v0.1 仍可只用两个线程。UI 接收托盘和监听通知，维护模式、任务代号和取消状态。工作线程串行执行读取、转换、准备与提交，拥有用于打开剪贴板的有效窗口并处理其消息。每次打开、锁定、复制、解锁和关闭都在同一线程完成。UI 不等待同步返回，关闭时先使旧任务失效，等待正在进行的系统调用自然返回再清理，不强杀持有资源的线程。

```text
UI        捕获请求版本和任务号 ──────────────────────────────── 接收状态
工作线程  打开并核对 → 筛格式 → 复制 → 记录读取后版本 → 关闭
          在自有内存中转换、校验并预分配所有写入及恢复数据
          重新打开 → 核对任务号和读取后版本 → 提交或恢复 → 关闭
```

**要保护两个不同的时间窗口。**

1. **点击到首次读取。** 用户点转换 A，剪贴板忙，等重试时已变成 B。原 §6.3 的提交前复查只能证明读到的 B 后来没再变化，可能错误转换 B。手动点击或单次模式首次观察到外部变化时立即绑定 `request_seq`。首次打开成功且尚未读取正文时检查，一旦不符就丢弃这次请求。
2. **读完到提交。** 读取可能触发延迟呈现，[序列号可能到这时才更新](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getclipboardsequencenumber)。在仍持有剪贴板时保存 `snapshot_seq`，关闭后转换。最终持有剪贴板时复查 `snapshot_seq`、任务代号和取消状态，无法确认就不清空。明确提交开始的边界，进入清空和写入阶段后必须完成提交或恢复，不能在两个格式间响应取消。

**单次模式只能承诺处理观察到的变化。** [`WM_CLIPBOARDUPDATE`](https://learn.microsoft.com/en-us/windows/win32/dataxchg/wm-clipboardupdate) 不携带历史内容和对应序列号。如果 A、B 都发生在处理第一条通知之前，程序只能观察到当前状态。建议说明为“尝试处理下一次观察到的外部剪贴板变化”。注册监听并建立基线后才显示就绪。首次观察到不同的外部版本即消耗机会，忙、超时或版本再次变化都不追到下一份内容。序列号只比较相等性，不用加一推断复制次数。手动模式仍为默认。

### 4.2 把隐私判断放在正文读取之前

§5.1、§6.1 已有正确原则，但 §4.1 的流程图先取原文，§4.3 的 `Snapshot` 也装不下恢复所需的信息。建议按以下顺序处理。

| 分步 | 允许访问的数据 | 退出条件 |
|---|---|---|
| 格式预检 | 格式 ID、类型和必要的隐私标志 | `ExcludeClipboardContentFromMonitorProcessing` 存在即停止。历史或同步限制为 0、无法解码、未知私有类型、图片、文件、RTF、Office 对象或专用 MathML 格式均不取正文 |
| 有界读取 | 通过筛查后才复制 UTF-16 原文及必要的 CF_HTML，分别限定原始字节数和合计预算 | 无法备份、非法编码、截断、无可靠版本或超限则跳过。没有公式候选时尽早退出 |
| 关闭后分析 | 只分析自有副本，先按 CF_HTML 偏移取选中片段 | 已含结构化数学则保持原样。无法判定时跳过。同时带 HTML 时，手动重排限定在允许清单中，单次模式只接受已验证的组合 |
| 交给转换器 | UTF-8 输入、限制与取消信号 | 原文、格式备份、来源元数据和 Win32 句柄均不进入脚本环境 |

[Windows 的历史与同步标志](https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats)相互独立。对于两个 `Can…` 格式，0 表示禁止，1 表示明确请求，缺失与 1 的含义也有差别。只记录原因类别和必要计数，不记录 URL、任意私有格式名或 KaTeX 错误堆栈。T07 应断言敏感样例读取正文的次数为零。

保留 §6.2 的 CF_HTML 写法，按 UTF-8 字节回填偏移。**输入解码与自有编码分开定义。** [微软规范](https://learn.microsoft.com/en-us/windows/win32/dataxchg/html-clipboard-format)允许 0.9/1.0、不同换行、可选选择区间及无上下文时 `StartHTML=EndHTML=-1`。支持的变体做溢出和边界检查，不支持的直接跳过。T08 除自编码往返，还需外部样本中的 `SourceURL`、选区外有公式、注释或代码里出现 `&lt;math&gt;`、冲突偏移及截断。不要把片段以外的公式当成本次选择。

[`CF_UNICODETEXT` 规范](https://learn.microsoft.com/en-us/windows/win32/dataxchg/standard-clipboard-formats)约定 CRLF 与终止 NUL。对已读到的原文，建议继续优先逐码元保真，针对实际来源中的 LF 单独记录兼容性。区分“TeXHop 发布的原文格式”和“某款编辑器粘贴后是否规范化换行”。只对解析副本归一化。

### 4.3 恢复能力要体现在数据模型中

保留先 HTML、再原文、最后可选自写标记的顺序，符合 [Windows 建议的格式优先次序](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-enumclipboardformats)。把当前 `Snapshot` 拆成三个生存期不同的对象。

- `Request` 持有任务代号、模式、请求时版本和截止时间。`Snapshot` 持有读取后版本、原始 UTF-16、允许恢复的原始格式及其有界字节副本。自动合成的格式不直接视作独立备份。
- `PreparedWrite` 持有已填充的可移动内存及彼此独立的恢复句柄。读取时只借用系统句柄，[关闭后禁止继续使用](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getclipboarddata)。写入时仅在 [`SetClipboardData` 成功](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setclipboarddata)后放弃该句柄的所有权。写回必须用[有效 HWND](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-openclipboard)。
- `CommitResult` 同时表达失败原因和最后状态，至少区分未修改、双格式完成、受支持原格式已恢复、只确认文字可用、无法确认恢复。标记失败不能触发再次清空。若 HTML 已提交而文字失败，优先在同一次打开中用独立备份补原文，记录剩余格式。无法完全恢复时向用户说清楚，关闭后不做延迟补写。

可直接采用 [Microsoft WIL](https://github.com/microsoft/wil/blob/master/LICENSE) 的 [`open_clipboard`、`unique_hglobal`](https://github.com/microsoft/wil/blob/master/include/wil/resource.h#L5156-L5205) 和 [`unique_hglobal_locked`](https://github.com/microsoft/wil/blob/master/include/wil/resource.h#L6496-L6526)。[Windows Terminal 的 `_copyToClipboard`](https://github.com/microsoft/terminal/blob/main/src/interactivity/win32/Clipboard.cpp#L197-L231)展示成功后 `release()` 的时机。两项目均为 MIT（[Terminal 许可](https://github.com/microsoft/terminal/blob/main/LICENSE)）。TeXHop 仍需检查锁定失败，保留自己的有界重试、版本验证与多格式恢复逻辑。另可参考 Chromium 的 [`HtmlToCFHtml` 与 `CFHtmlExtractMetadata`](https://chromium.googlesource.com/chromium/src/+/main/ui/base/clipboard/clipboard_util_win.cc)构造跨实现夹具，避免引入 Chromium 依赖。

## 5. Office 路线与同类项目

[微软的 MathML 导入说明](https://learn.microsoft.com/en-us/office/math/mathml)支持从 HTML 取出 Presentation MathML，识别命名空间、`display="block"`、`bold-italic` 和 `menclose notation="box"`。数学专用格式 `MathML` / `MathML Presentation` 在其数学格式检查中优先。**混排正文只发 HTML 和原文，避免额外放一个只含公式的数学格式。** 在测试中分别核验单式、混排与默认粘贴，目标应用有权选择格式。

[OneNote 公告](https://techcommunity.microsoft.com/blog/microsoft365insiderblog/make-math-inclusive-for-everyone-with-microsoft-365/4489147)把 Windows 网页 MathML 粘贴列为 2601（19628.20000）起提供，且存在分批推出。[完整 MathML 说明的通用基线](https://learn.microsoft.com/en-us/office/math/mathml#requirements)为 Windows Microsoft 365 2606（20131.20000），部分能力更晚。两者描述的范围不同。原 §2.2 的 6/6 是已有 Word 原型证据，本轮没有访问剪贴板、打开 Word 或操作 OneNote。不能从版本号推导双端已通过。

### 5.1 哪些项目适合借鉴

| 项目与证据 | 具体借鉴 | 采用边界 |
|---|---|---|
| [TeXShift 的 `ConvertFences` 与 `Space`](https://github.com/Victor-Quqi/TeXShift/blob/94929afb9e1402ddbdae3264cb0fea5f03409b0a/src/TeXShift.Core/Math/OneNoteNativeMathRenderer.cs#L92-L128) | 作者在 OneNote 插件路径中处理 [高括号](https://github.com/Victor-Quqi/TeXShift/blob/94929afb9e1402ddbdae3264cb0fea5f03409b0a/docs/design/bracket-stretching.md) 与 [数学间距](https://github.com/Victor-Quqi/TeXShift/blob/94929afb9e1402ddbdae3264cb0fea5f03409b0a/docs/design/mspace-unicode.md)。现有基准首式恰有 `\qquad`，中间一式有包住分式的 `\left...\right` | [GPLv3](https://github.com/Victor-Quqi/TeXShift/blob/94929afb9e1402ddbdae3264cb0fea5f03409b0a/LICENSE)。只取验证思路。先试原样导入，出现缺陷再分别对照 `mfenced` 与 Unicode 空格，避免全局改写 |
| [MDpaste 的集成测试](https://github.com/yesooner/MDpaste/blob/e468454076643b6d382b1a42db2955f105ea01c8/tests/test_math_conversion_integration.py#L164-L248) | 借鉴表格中条件概率竖线、换行后紧接反斜杠命令、相邻独立式、正文残留占位符的断言 | [AGPLv3](https://github.com/yesooner/MDpaste/blob/e468454076643b6d382b1a42db2955f105ea01c8/LICENSE)。自行编写夹具，不套用猜测受损分式的修复规则 |
| [Md2Any 的 `_mathml_to_omml` 与 `_replace_mathml_with_omml`](https://github.com/EthanWangHaven/Md2Any/blob/ff768579939b6404967bf4f21d5878452b50adfd/md2any.py#L1056-L1103) | 经 Pandoc 生成 MathML，再将 OMML 放入 Office 条件注释。转换时删除空 `mtd`，值得拿“对齐占位”和“矩阵刻意留空”做对照 | [该提交的根目录](https://github.com/EthanWangHaven/Md2Any/tree/ff768579939b6404967bf4f21d5878452b50adfd)未见明确再分发许可。只参考设计，不复制代码，避免无条件删除空列或用压平文本替代公式 |
| [MD4C 的数学扩展](https://github.com/mity/md4c/blob/master/src/md4c.h#L390-L400) | 原生 C 解析器提供数学跨度回调，适合日后测量纯原生路线 | [MIT](https://github.com/mity/md4c/blob/master/LICENSE.md)。内置开关覆盖 `$` 与 `$$`。仍需处理反斜杠定界符、数学渲染及本项目的全部歧义。当前支付迁移成本的理由不足 |

随包依赖应把固定版本、源码来源、哈希和传递许可同时登记，含 [markdown-it](https://github.com/markdown-it/markdown-it/blob/15.2.1/LICENSE)、[KaTeX](https://github.com/KaTeX/KaTeX/blob/v0.19.1/LICENSE) 及浏览器脚本实际打包的依赖。项目拟用 MIT，本次未把上述依赖加入项目或再分发。[GitHub 对无许可证仓库的说明](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/customizing-your-repository/licensing-a-repository)可供核对。

### 5.2 最小 Office 验证宜提前

M1 之后、托盘开发之前，做一个**独立且默认关闭**的临时写入测试，仅在隔离的 Windows 会话里使用已知夹具。此时要验证的是跨应用的数据格式。M2/M3 再完成监听、去重、恢复和正式写入，M4 用发行构建重跑。

1. 固定相同的 CF_HTML 和原文，先在 Word、OneNote 普通正文分别默认粘贴。记录应用、构建号、更新渠道与粘贴选项。若失败，再测“保留源格式”，将结果列为有条件通过。
2. 除检查六式均可编辑、保存重开和原文可取，还要检查首式的间距、第二个大分式外的括号、负号、两个矢量和最后的方框。第一处分母将 `d` 改为 `2d` 并撤销。编辑性与样式偏差分别记录。
3. 单独测带空单元格的矩阵、相邻两式、表格里的一式。先排除 CF_HTML 区间、命名空间、粘贴偏好和版本差异。若最小失败能稳定复现，再比较定点修正 MathML、Office 条件注释中的 OMML、直接嵌入 OMML，每次只改一个变量。未验证的应用继续标为未测试。

## 6. 建议的执行顺序

| 阶段 | 应该能证明什么 |
|---|---|
| M0 | 从干净目录构建 C11 + C++23。中英文及补充平面字符通过参数往返。验证实际标准、资源结尾、运行库、栈预留，默认测试无系统副作用 |
| M1 | 跑通 §8.1、T01–T06、T12。补入本报告第 3 节的混合成败样例。检查分子分母、负号、位置和非公式正文，单独覆盖 500/501 式、单式 UTF-8 边界、超时后下次转换 |
| M1 后独立验证 | 用上节的小实验决定是否继续以同一份 HTML 支持两个目标。任何一个目标未通过都不能标为正式支持 |
| M2 | 新增五组伪剪贴板测试，覆盖首次打开前 A 换 B、读取中触发延迟呈现、取消后迟到、敏感格式零正文读取、必要格式与恢复连续失败。每组断言最终内容和句柄归属 |
| M3–M4 | 记录来源与复制方式的格式组合，按实测调整允许列表。复测两端编辑、性能和干净离线环境。常驻引擎、自动模式和第二条转换路线都由具体失败或测量结果驱动 |

<details>
<summary>复核实验输入、脚本和独立对照</summary>

临时实验只使用文档公开样例和合成输入。下列文件名与 SHA-256 对应本次取得的字节，供重现时查错。发布依赖需重新核实来源并固定不可变提交，尤其是自动生成的归档。

| 实验文件 | SHA-256 |
|---|---|
| [QuickJS-NG v0.19.0 源码 ZIP](https://codeload.github.com/quickjs-ng/quickjs/zip/refs/tags/v0.19.0) | `c7eebcc5f2e0280c228c4f57358e4d096b406baaf35fc083d466ed69f3c110e7` |
| `markdown-it@15.2.1/dist/browser/markdown-it.umd.min.js` | `159c396ab8f3058ee9b7a831c42e9baecf325af16c099de6a632c642ced1e77c` |
| `@mdit/plugin-tex@1.3.0/dist/cdn.umd.js` | `3392fff671bb05311b1742164108c1185d646dd5b9b693e994711a051db66a9c` |
| `katex@0.19.1/dist/katex.min.js` | `fa140498b8cfc8302cbe5e7cb1bdbc1f952bc38b3fa258ede09e73edbf9a74bc` |

以下命令在临时目录运行。`base.md` 取自原文 §8.1，去掉围栏，LF 换行且末尾无换行。Pandoc 3.11 可直接输出 MathML，便于在没有 Office 的机器上核对结构。

```powershell
npm install --ignore-scripts --no-fund --no-audit --no-save --no-package-lock katex@0.19.1 markdown-it@15.2.1 '@mdit/plugin-tex@1.3.0' temml@0.14.1
pandoc base.md -f markdown+tex_math_single_backslash+tex_math_dollars -t html5 --math-method=mathml --wrap=none -o pandoc.html
```

以下最小脚本可以复现第 3 节的四个反例。将它保存为临时目录的 `review.cjs`，执行 `node review.cjs`。它只读取固定依赖与测试样例，不解释输入中的脚本。实验使用 Node 24.22.3，生成的 `baseline.html` 和原生程序的 6 式原始结果逐字节相同。此脚本故意保留未加防护的行为，仅用于测试。

```js
const fs = require("node:fs")
const vm = require("node:vm")
const ctx = vm.createContext({})
for (const path of [
  "katex/dist/katex.min.js",
  "markdown-it/dist/browser/markdown-it.umd.min.js",
  "@mdit/plugin-tex/dist/cdn.umd.js"
]) {
  vm.runInContext(fs.readFileSync("node_modules/" + path, "utf8"), ctx)
}
const md = ctx.markdownit({
  html: false, linkify: false, typographer: false, breaks: true
}).use(ctx.mdItPluginTex.tex, {
  delimiters: "all", allowInlineWithSpace: false, mathFence: false,
  render: (tex, displayMode) => ctx.katex.renderToString(tex, {
    output: "mathml", displayMode, trust: false, throwOnError: true,
    maxExpand: 800, maxSize: 100
  })
})
fs.writeFileSync("baseline.html", md.render(fs.readFileSync("base.md", "utf8")))
for (const sample of [
  "正常 \\(y\\) 加未闭合 \\(x",
  "前 \\[a+b\\] 后，另有 $y$",
  "测试 $y$\n\n| 列1 | 列2 |\n| --- | --- |\n| $|x|$ | 结论 |",
  "\\(\\href{https://example.invalid}{X}\\)"
]) console.log(md.render(sample))
```

原生实验按 KaTeX、markdown-it、数学插件、入口脚本的顺序加载。入口沿用原文 §5.3 的设置并加上本报告 §3.2 的插件配置，每次创建独立的渲染环境。基础计时保留原始包装和注释，校验在计时外进行。Temml 作为独立对照替换第一个脚本和渲染入口。临时程序没有纳入项目，以上数据也不替代后续正式 CTest 或 Office 验收。

</details>
