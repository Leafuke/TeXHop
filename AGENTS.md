# 随式贴 · 仓库协作指南

本文件适用于整个 TeXHop 仓库。面向用户的说明和项目文档使用简体中文，代码标识符沿用英文。先用 `git status --short --branch` 确认工作区，保留与任务无关的本地改动。

## 从任务找到入口

[README.md](README.md) 说明当前用法，[DEVELOPMENT.md](DEVELOPMENT.md) 记录设计、约束和测试编号，[VERIFICATION.md](VERIFICATION.md) 区分实测结果与待验项。[ARCHITECTURE_REVIEW.md](ARCHITECTURE_REVIEW.md) 是早期评审，排查旧反例时参考。

| 任务 | 优先检查 | 对应测试 |
|---|---|---|
| 公式漏转、富文本丢失、重复显示 | `scripts/math-rules.js`、`rich-input.js`、`convert.js`、`office-math.js`，以及 `src/core/validate.cpp` | `tests/js/convert.test.cjs`、`tests/unit/converter.cpp`、`tests/unit/rich.cpp` |
| 脚本加载、超时、内存上限 | `src/core/converter.cpp`、`src/engine/quickjs_engine.cpp`、`resources/scripts.rc.in` | B01–B03、T22–T23、T67 |
| 剪贴板格式、来源过滤、竞态、恢复 | `src/core/` 下的 `cf_html`、`clipboard`、`scheduler`，`src/win32/clipboard.cpp`、`src/app/worker.cpp` | `tests/fake_port.hpp` 和单元测试中的 clipboard、scheduler、worker、automatic |
| 托盘、提示、设置、快捷键 | `src/app/`、`resources/app.rc`、`resources/ids.h` | T38、T40–T44 和按需运行的设置窗口测试 |

## 修改时守住的行为

- 手动、单次、自动共用转换管线。来源名单只限制单次和自动，隐私检查覆盖所有入口。单次在 30 秒内消费第一次观察到的外部变化。暂停不丢失仍有效的恢复副本。
- UI 线程负责调度与反馈。工作线程按版本读取有界快照，关闭剪贴板后再转换，提交前复查版本和任务。进入清空阶段后完成写入或恢复。不得用延迟补写覆盖新复制的内容。
- 优先重建 HTML 实际选区，核对正文和公式顺序。已有 MathML、成功转换、保留源码分开计数。只有可定位的普通单式解析错误可以原位留源码。纯文本重排须证明内容完整并提示格式损失。
- CF_HTML 偏移按 UTF-8 字节计算，脚本位置按 UTF-16 码元计算。保持原始 `CF_UNICODETEXT`。排查选区问题时同时构造同源 HTML、Unicode 和错配反例，包含中文或非 BMP 字符。
- 应用离线处理。QuickJS 只执行内嵌脚本，外部内容通过参数传入。保留资源预算、取消检查、输出白名单和 XmlLite 复核。日志和测试记录不包含用户正文、公式、URL 或令牌。

## 构建与回归

在仓库根目录用 PowerShell 运行。目标为 Windows x64、VS 2026、MSVC 14.52 和 Windows SDK。推荐 CMake 4.5.1，项目也为 4.4 提供了兼容配置。自有代码使用正式 C++23，QuickJS-NG 使用 C11。保持 `/std:c++23`，避免漂移到 `/std:c++latest`。

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
node --test tests/js/convert.test.cjs
```

- 修复缺陷时先用最小脱敏样例复现。开发中可用 `ctest --preset release -R '^(T45|T60)$'` 选跑。新增编号时同步检查 `CMakeLists.txt` 的测试源和 CTest 注册、`tests/fixtures.rc` 的资源以及开发文档的回归清单。
- 变更嵌入脚本后重建原生目标，确认新资源在 QuickJS 中通过。Node 只用于脚本测试。涉及性能时可运行 `.\out\build\Release\texhop_bench.exe --rich`，这组数据仅覆盖内存剪贴板。
- 默认测试及 CI 使用固定样例、伪剪贴板和临时配置。只改文档或仓库规则时，按影响范围检查链接、差异与检出结果。

## 真实桌面与交付

- 交互工具单独用 `cmake --preset interactive` 和 `cmake --build --preset interactive --parallel` 构建。先用 `.\out\interactive\Release\texhop_office_probe.exe --check` 检查内存中的格式。
- 使用真实剪贴板前确认本次任务的授权和可替换输入，依照 [验证记录](VERIFICATION.md) 核对当前测试标记。遇到新的外部复制立即停止。保留正在运行的实例、用户设置和已有笔记，除非任务明确涉及这些操作。Word 文件导入、实际粘贴和 OneNote 编辑分别记录，未测项明确列出。
- 依赖及许可随源码保存。按 [third_party/README.md](third_party/README.md) 核对来源和原始字节，升级时同步 `cmake/dependencies.sha256` 与 `THIRD_PARTY_NOTICES.md`。保留第三方文件及测试夹具的原始换行。
- 行为变化同步使用说明和回归用例。发版时检查 `CMakeLists.txt`、`resources/app.rc`、`resources/app.manifest`、`tools/Package.ps1` 和文档版本，保留 Leafuke 版权。可用 `pwsh -NoProfile -File tools/Package.ps1 -Output out/package-check` 验包，避免覆盖正在运行的发行目录。
- 默认分支是 `main`。提交前核对 `git diff --cached --stat` 与 `git diff --cached --check`，仅暂存与任务有关的文件。构建、截图、压测记录和本地包放在 `out/`，个人排除项写入 `.git/info/exclude`。本地提交、创建标签和对外发布分别按任务范围执行。
