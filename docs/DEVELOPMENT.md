# 开发指南

在 Windows x64 上使用 PowerShell，从仓库根目录执行下列命令。修改前先找到对应的代码和测试，涉及数据完整性时参阅[架构设计](ARCHITECTURE.md)。

## 从现象定位代码

| 现象或任务 | 先看哪里 | 回归入口 |
|---|---|---|
| 已复制却没有触发、暂停后重复处理 | [托盘监听](../src/app/tray.cpp)、[任务调度](../src/core/scheduler.cpp)、[来源和格式预检](../src/core/clipboard.cpp) | [调度](../tests/unit/scheduler.cpp)、[自动模式](../tests/unit/automatic.cpp) |
| 读写失败、覆盖了新复制、无法恢复 | [工作线程](../src/app/worker.cpp)、[剪贴板协议](../src/core/clipboard.cpp)、[Win32 适配](../src/win32/clipboard.cpp) | [剪贴板](../tests/unit/clipboard.cpp)、[工作线程](../tests/unit/worker.cpp) |
| 中文选区错位、加粗丢失、重复公式 | [CF_HTML 解码](../src/core/cf_html.cpp)、[选区重建](../src/core/rich/selection.cpp)、[样式与边界](../src/core/rich/walk.cpp) | [富文本](../tests/unit/rich.cpp) |
| 定界符误判、表格丢列、公式渲染失败 | [数学边界](../src/core/markdown/syntax.cpp)、[表格](../src/core/markdown/blocks.cpp)、[渲染](../src/core/math/render.cpp)、[输出校验](../src/core/validate.cpp) | [转换契约](../tests/js/convert.test.cjs)、[原生转换](../tests/unit/converter.cpp) |
| WPS 公式、编号或表格导入不正确 | [公式映射](../src/core/omml/equation.cpp)、[正文与 DOCX](../src/core/omml/document.cpp)、[技术选型](MATH-CONVERSION.md) | [原生结构与来源](../tests/unit/wps.cpp)、[WPS 实测和复验](WPS.md) |
| Word 中对齐、括号或矩阵位置不对 | [Office 适配](../src/core/math/office.cpp)、[复杂公式样例](../tests/fixtures/complex.md) | [富文本](../tests/unit/rich.cpp)、[Office 验证](TESTING.md) |
| 脚本加载失败、超时或资源不足 | [转换入口](../src/core/converter.cpp)、[QuickJS 宿主](../src/engine/js_host.cpp)、[嵌入资源](../resources/scripts.rc.in) | [转换及限额](../tests/unit/converter.cpp) |
| 单次原件及离线重放 | [授权和生命周期](../src/app/capture.cpp)、[协议与故障定位](DIAGNOSTICS.md) | [读取边界](../tests/unit/reader.cpp)、[重放工具](../tests/integration/replay.cpp) |
| 诊断中心、摘要和导出 | [记录](../src/app/diagnostics.cpp)、[诊断中心](../src/app/center.cpp)、[预览](../src/app/export_dialog.cpp)、[报告生成](../src/app/report_package.cpp) | [隐私及保存](../tests/unit/diagnostics.cpp)、[重放](../tests/unit/inspection.cpp)、[原件验收](../tests/integration/Test-DiagnosticReplay.ps1) |
| 提示、设置、快捷键和登录启动 | [反馈](../src/app/feedback.cpp)、[详情](../src/app/details.cpp)、[设置窗口](../src/app/settings.cpp)、[偏好读写](../src/app/preferences.cpp)、[窗口资源](../resources/app.rc.in) | [偏好及快捷键](../tests/unit/preferences.cpp) |

## v0.12.0 的界面入口

- [设置](../src/app/settings.cpp)使用 `SysTabControl32`。四个 `DS_CONTROL` 子对话框按资源编号排列，在首次访问时创建。通过对应页面的句柄查找控件，跨页操作不能假定所有控件已经存在。只在展开进程下拉框时枚举运行程序。
- [诊断中心](../src/app/center.cpp)使用 `LVS_OWNERDATA`，在 `LVN_GETDISPINFO` 中提供单元格文本。只在导出时复制选中的事件。修改后验证插入、淘汰、选中、切换语言和关闭重开。不要为列表增加第二个轮询定时器。
- [主题](../src/app/theme.cpp)优先使用 Windows 标准控件。深色模式只补绘系统无法正确显示的文字、分组和选项卡。改变资源布局时同步检查深色、系统高对比度回退和双语文字宽度。
- [手动确认](../src/app/confirmation.hpp)只在创建时复制任务号、来源核对结论和格式风险枚举。用 `texhop_settings_test.exe --hidden` 核对真实控件，用 `--ui-bench` 比较初始化和刷新耗时。均无需启动托盘实例。

## v0.11.0 的 WPS 入口

文字和演示开关从设置进入 `Request::wps`、`Request::wpp`，工作线程分别传给对应的 `Limits` 字段。读取子进程仅需两者的逻辑或以预检已有 MathML。先用 `texhop_office_probe --wps laplace` 导出独立文档，再用 `--packet complex-rich` 核对三个格式及标记的实际字节。使用 `--default-packet`、`--wpp-packet`、`--both-packet` 对比默认、仅演示、两项全开。命令只处理内置样例，操作见[测试指南](TESTING.md)。用户偏好 `wps.v1`、`wpp.v1` 与旧版主设置分开读写。

## v0.10.0 的调试入口

- 窗口激活和托盘回调见 [window_manager.hpp](../src/app/window_manager.hpp)，设置草稿同步见 [settings.cpp](../src/app/settings.cpp)。
- 先检查 [format_policy.cpp](../src/core/format_policy.cpp) 的格式分类，再检查 [clipboard.cpp](../src/core/clipboard.cpp) 的授权、版本和写入条件。增加来源时使用脱敏格式组合和特殊对象反例。
- [读取协议](../src/core/reader_protocol.hpp)由主程序与同一个 EXE 的子进程共用。主进程负责作业对象、取消、超时和最终写回。新增使用工作线程的测试 EXE 时，必须明确分派内部读取入口。默认单元测试和基准的读取入口只注入伪输入。
- 诊断代码新增等待确认、过期确认、读取超时、读取进程异常及退避、任务被替代等原因。普通导出仍只接受去除来源和正文的事件。含原件的导出需要单独授权、逐项选择和确认。

## 编译和测试

使用 Visual Studio 2026 的 C++ 桌面工具、MSVC 14.52（`cl` 至少 19.52.37029）和 Windows SDK。项目已包含[离线依赖](DEPENDENCIES.md)。应用运行时无需 Node.js。下列离线检查使用 Node.js 驱动测试构建，网站及第三方脚本重建也使用 Node.js。

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
node --test tests/js/convert.test.cjs
```

[预设](../CMakePresets.json)将默认构建放在 `out/build/`，主程序为 `Release/TeXHop.exe`。修改源码或嵌入资源后，先重建原生目标。Node 用内置 KaTeX 构造夹具，再调用同一构建的 [texhop_contract](../tests/integration/contract.cpp)。若使用其他构建目录，将环境变量 `TEXHOP_CONTRACT` 设为对应 EXE 的完整路径。

- 自有代码使用正式 C++23。推荐 CMake 4.5.1。4.4 会把标准映射到预览模式，[构建配置](../CMakeLists.txt)为它显式传入 `/std:c++23`。更换工具链后检查编译参数及转换入口的静态断言。
- Windows 预设的 Release 构建使用 `/MT`，自有 C++ 使用 `/O1` 控制体积。静态链接的 QuickJS-NG 使用 C11，保留 C 编译器的 `/O2` 优化。执行脚本的每个 EXE 都要预留 8 MiB 原生栈，脚本栈另有独立上限。
- 默认构建不启动托盘或访问真实剪贴板。定向测试、性能测量和桌面工具见[测试指南](TESTING.md)。

## 告警与静态分析

自有目标保留 `/W4 /WX`。[分析脚本](../tools/Test-CodeAnalysis.ps1)使用当前构建的 Visual Studio 实例，按普通版或 Store 宏分析 `src` 下的 C++ 单元。首次从干净目录构建时保留编译日志，以便单独检查 QuickJS。已有增量构建可能没有重编第三方文件，不能据空日志认定告警已清零。

```powershell
cmake --preset windows
cmake --build --preset release --parallel 2>&1 | Tee-Object -FilePath out/build/compile.log
pwsh -NoProfile -File tools/Test-CodeAnalysis.ps1 -BuildLog out/build/compile.log
node tests/integration/test-examples.cjs out/build/Release/texhop_examples.exe
```

[告警基线](../tools/analysis-baseline.json)按依赖版本、相对文件、行号和编号去重，原生分析与第三方编译分列。新增位置会令作业失败。升级依赖或编译器时，先核对 `out/verify/analysis/analyze.log`、`warnings.json` 和编译原始日志，再逐项决定是否修复或更新基线。脚本不改源码和编译器告警级别。

## 界面语言

[双语文案表](../resources/messages.inc)中的每个 ID 对应一组中英文完整文案，动态值使用编号占位符。通过 [language.hpp](../src/app/language.hpp) 读取界面线程当前语言，转换器不依赖界面语言。错误和计数留到显示时再翻译。控件使用[资源模板](../resources/app.rc.in)，加入新设置项时检查[页面分组](../src/app/settings.cpp)、助记键和两种语言的文字宽度。

语言存放在应用设置同目录的 `language.v1`。缺失或损坏时按系统显示语言选择中文或英文。旧版会对 `settings.v1` 重新编码并进行完整比较，修改这份文件的格式前必须考虑向前和向后兼容性。

## 打包和版本更新

在 Release 构建完成后，先输出到独立目录，避免覆盖用户正在运行的便携版。

```powershell
pwsh -NoProfile -File tools/Package.ps1 -Output out/package-check
```

[打包脚本](../tools/Package.ps1)检查版本、x64、栈、导入 DLL、体积及 ZIP 内容，输出便携目录、ZIP 和 SHA-256。省略 `-Output` 时写入 `out/release/`。打包不会自动发布。

版本取自 CMake 的 project，生成 app.rc 和 app.manifest。修改资源请编辑 .in 模板。更新版本时同步中英文更新记录、首页、隐私说明和发行说明。生成的资源与嵌入文档一起构建。打包时传入 -Tag vX.Y.Z 可额外校验标签。

用 `cmake --install out/build --config Release --prefix out/install-check` 对照 ZIP。安装目录和完整包应包含同一程序、双语指南、双语更新记录、双语隐私声明、LICENSE 和第三方声明，共九项。公开附件及复核步骤见[发行指南](RELEASING.md)。

## 外观与快捷键

快捷键数组前四项固定对应手动、恢复、暂停、切换自动，按原格式写入 `settings.v1`。第五项「跳过下一次复制」独立存入 `skip-key.v1`，共六字节，依次为 ASCII `THK1`、虚拟键和修饰键标志，后两字节全零表示未绑定。主设置通过校验后再合并第五项，缺失、非法或与前四项重复时只清空第五项。五项共用录入保护、冲突检查和注册回滚。一次性等待状态不落盘。

新偏好文件 appearance.v1 固定为 TH1 和三位 ASCII 数字。依次为系统、浅色、深色（0–2），智能、逐次、仅异常（0–2），以及是否显示过引导（0–1）。旧版无需解析它。只在偏好文件均不存在且为普通启动时尝试引导。窗口资源使用分组控件，新增页面同步检查导航编号、焦点遍历和双语可用宽度。实际写回及自动提示由托盘控制，快捷键录入和导出的子窗口使用独立作用域。
