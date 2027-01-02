# Windows x64 发行指南

项目地址为 [Leafuke/TeXHop](https://github.com/Leafuke/TeXHop)。维护者发布正式版后会触发 WinGet 验收。配置提交令牌后，验收通过会自动向社区仓库发起公开 PR。

## A · 准备并审阅本地版本

1. 在独立检出中检查 `git status --short --branch`、`git remote -v`、`git log --format="%h %an %ae %cn %ce %s"`。首次公开前核对历史作者及提交者邮箱、公开文件和截图。只使用脱敏仓库。原始备份、私有映射和本地验收材料均不公开。
2. 更新 CMake 版本、双语更新记录、隐私说明、下载地址及[双语发行说明](releases/v0.13.0.md)。检查[依赖](DEPENDENCIES.md)、[兼容性](COMPATIBILITY.md)和[验收范围](TESTING.md)。正式发布时，在双语更新记录中写入实际发布日期，并移除发行说明中的待发布标记。版本号与对应文档需要同步，不能从只有代码改动的中间提交创建标签。在干净的输出目录运行下列检查，每一步都应返回 0。

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
./out/build/Release/texhop_tests.exe
node --test tests/js/convert.test.cjs
node tests/integration/test-examples.cjs out/build/Release/texhop_examples.exe
cmake --install out/build --config Release --prefix out/install-check
pwsh -NoProfile -File tools/Package.ps1 -Tag v0.13.0
pwsh -NoProfile -File tools/Test-Package.ps1 -Install out/install-check
pwsh -NoProfile -File tools/New-WinGetManifest.ps1
```

3. 只交付 out/release 下的 TeXHop.exe、TeXHop-v0.13.0-windows-x64.zip 和 SHA256SUMS.txt。ZIP 内是同一份 EXE 和八份文档。核对未签名说明、离线许可、第一次试用、移动路径及卸载提示。WinGet 本地校验只检查清单，不能证明可下载或已上架。
4. 保留本地回退点。构建时间和路径可能使重新构建的 EXE 以及重新压缩的 ZIP 哈希发生变化。每次都核对同一批文件，不能混用不同运行生成的哈希。
5. 执行[离屏窗口和诊断验证](TESTING.md#v0120-原生窗口)，单独核对快捷键冲突恢复及等待超时。真实剪贴板测试按[授权和桌面约束](TESTING.md#再验证真实粘贴)进行。未通过隔离窗口站检查时，不要使用交互桌面的剪贴板替代。
6. 在 `site/` 中执行 `npm test`。网站构建使用已发布标签中的指南、隐私声明和截图。已有本地缓存时，可用 `npm run build:cached` 和 `npm run check` 验证现行正式版。发布后检查中英文首页、跳过操作说明、截图和下载链接是否对应同一版本。

### 双语发行说明格式

每版在 `docs/releases/vX.Y.Z.md` 维护一份中英双语说明。参照 [v0.12.1 的排版](releases/v0.12.1.md)，核对两种语言的变更项、顺序、适用范围和链接。

1. 全文只用一个一级标题 `# TeXHop 随式贴 X.Y.Z`。草稿在标题下单列 `> 待发布 · Draft`，正式发布时移除该行。
2. 中文在前，英文在后，中间用一条 `---` 分隔。两段都从面向用户的简短摘要开始。中文按主题用二级标题，英文用三级标题，不再另起版本标题。
3. 每条变更用行内代码标明类别。常用对应为 `新增` / `New`、`改进` / `Improved`、`修复` / `Fixed`、`设置` / `Settings`、`隐私` / `Privacy`。说明用户能观察到的变化和操作限制，示例使用脱敏内容。区分已实测与仍需复验的客户端。
4. 两段末尾依次放加粗的升级提示、恢复与隐私提醒、下载小节和指南、隐私声明、问题反馈链接。下载列出 Windows x64 的 EXE、便携 ZIP 和 `SHA256SUMS.txt`，说明签名状态。附件及仓库文件链接固定到本次 `vX.Y.Z` 标签，核对 ZIP 文件名和两种语言的文档路径。

## B · GitHub 正式发行

1. 按批准范围建立或核实目标仓库，确认所有者、可见性、默认分支 main 和远端历史。若远端已有提交，先检查差异，不强制推送。仅推送审核后的 main 和明确选定的版本标签，不推送备份或私有引用。
2. 启用 Issues 和私密安全报告，检查模板、首页及源码链接。等待 Windows x64 工作流通过，核对 runner、MSVC 和 CMake 版本。确认发布版本和保护规则后，在通过的提交上创建带说明的 v0.13.0 标签并推送该标签。
3. 在 GitHub Actions 手动选择该标签运行 **Prepare a draft release**。也可用 `gh workflow run release.yml --ref v0.13.0`。工作流用只读权限重新构建一次，检查安装目录和附件，再将三份文件传给有发行权限的草稿任务。普通推送和 PR 不创建发行版。若已有同名草稿，请先人工核对，勿覆盖。
4. 从草稿下载这三份资产到空目录，运行 `./tools/Test-Package.ps1 -Output out/download-check`，重新核对文件与试用结果。若采用已复核的本地版本进行手工发行，则把该批三份文件一起附到草稿，跳过工作流生成草稿的步骤。不要混合两次构建。
5. 核对[说明](releases/v0.13.0.md)，保持 Pre-release 未选中，确认 Latest 后再发布。用未登录浏览器试下载 `releases/latest/download/TeXHop.exe` 和本版固定链接，核对哈希、项目与反馈入口。若出现问题，先在发行页警示用户，回退 Latest 到上一个可用版本（如有），另发修复版本，不替换既有资产。

## C · WinGet 社区源

### 首次配置

保留 [Leafuke/winget-pkgs](https://github.com/Leafuke/winget-pkgs) Fork。由已签署社区 CLA 的 Leafuke 在 [Actions secrets](https://github.com/Leafuke/TeXHop/settings/secrets/actions) 保存专用的 `WINGET_TOKEN`。使用有期限、仅勾选 `public_repo` 的 classic PAT，按期轮换。该权限可写账号有权访问的公开仓库，请勿复用日常登录令牌。默认的 `GITHUB_TOKEN` 无法跨仓库写入。没有专用令牌时仍执行验收并保留清单，跳过提交。

### 发布、重试与检查

[Publish to WinGet](../.github/workflows/winget.yml) 只自动处理正式版的 `release.published`，不处理草稿和预发布。手动补跑时在 main 选择 `vX.Y.Z`，默认只验证，勾选 `submit` 才提交。

```powershell
gh workflow run winget.yml --ref main -f tag=v0.13.0
gh workflow run winget.yml --ref main -f tag=v0.13.0 -f submit=true
```

1. 下载公开发行的三个附件，核对 GitHub 摘要、SHA256SUMS、EXE 版本和 ZIP 内容。使用该标签的[模板](../packaging/winget/)生成四份 YAML，固定 ZIP 地址及其哈希。若社区仓库已有相同或更高版本则跳过。
2. [Windows 验收](../tools/Test-WinGet.ps1)在一次性托管机器上验证清单、全新安装、命令别名、启动、退出、重启及卸载。另从社区源安装旧版，记录 EXE 哈希后卸载。WinGet 按来源区分便携包，因此原位升级测试使用同一来源的两套本地清单。先用微软仓库中的旧版清单安装，核对与社区源的 EXE 哈希相同，再执行 `winget upgrade --manifest`，复核路径、版本、文件哈希、语言偏好及卸载。若旧版尚未同步到源，待同步后重跑。通过后上传 `WinGet-vX.Y.Z`，保留 14 天。
3. [提交脚本](../tools/Submit-WinGet.ps1)在另一台机器上复查发行附件和上游状态，在 Fork 新建分支 `texhop-X.Y.Z`。通常从微软最新 master 建分支。若上游的工作流文件有变化，先确认 Fork 的 master 是上游的祖先，再从 Fork 的 master 建分支。这样无需授予令牌修改工作流的权限。提交前对照微软 master，核对差异只有四份验收过的 YAML。已有 PR 时不重复提交。发现其他待审版本或分支内容不同会停止，请先核查，勿强制推送。
4. 查看[社区提交规范](https://github.com/microsoft/winget-pkgs/blob/master/doc/Policies.md)及审核反馈。合并后用 `winget show --id Leafuke.TeXHop --exact --source winget --versions` 检查同步。在干净环境用 `winget install --id Leafuke.TeXHop --exact --source winget` 验证全新安装，再用社区源旧版验证 `winget upgrade --id Leafuke.TeXHop --exact --source winget`。

### 本地复核与补充测试

在版本标签对应的源码中，将公开发行的三份下载件放入 out/download-check，执行 `./tools/New-WinGetManifest.ps1 -Assets out/download-check`。输出在 `out/winget/manifests/l/Leafuke/TeXHop/0.13.0/`。若使用已通过验收的 Actions 产物，下载到空目录后可用本机已登录的 GitHub CLI 预览，核对无误后去掉 `-WhatIf` 提交。旧版本号取自该次验收日志。

```powershell
$run = Read-Host '通过验收的 Actions run ID'
$dir = "out/verify/winget-$run"
gh run download $run --name WinGet-v0.13.0 --dir $dir
./tools/Submit-WinGet.ps1 -Tag v0.13.0 -Previous 0.12.1 -RunId $run -Manifest $dir -WhatIf
```

另用隔离的 Windows 标准用户验证登录启动、路径移动与修复、常驻旧版升级及退出后重试。卸载前取消登录启动并退出，检查命令别名、安装文件及当前用户 Run 项，另验忘记关闭登录启动的残留情况。应用偏好与手动保存的报告由用户决定是否删除。

## Microsoft Store 未签名包

在单独的构建目录执行，与便携版分开。确保 `packaging/msix/` 的应用清单和中英文资源、[Store 实现](../src/app/store.cpp)、[启动请求](../src/app/startup.hpp)、[图标脚本](../tools/New-Icons.ps1)、[打包脚本](../tools/Package-Msix.ps1)和[校验脚本](../tools/Test-Msix.ps1)都进入同一提交。使用同时提供 MakePRI 和 MakeAppx 的 Windows SDK。

```powershell
cmake --preset store
cmake --build --preset store --parallel
pwsh -NoProfile -File tools/Package-Msix.ps1
```

预设只编译启用 `TEXHOP_STORE` 的 Release 主程序。项目版本 `M.m.p` 映射到 `(M+1).m.p.0`，如 0.13.0 对应 1.13.0.0。此映射保证首段非零并为 Store 保留末段。发布前核对新版本号高于先前提交的同架构包，详见 [Microsoft 包版本规则](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/app-package-requirements)。

[Windows 工作流](../.github/workflows/windows.yml)中的 Store 作业从干净检出构建，检查身份、体系结构、能力、登录任务、`--quiet`、默认关闭、双语描述、PNG 尺寸及完整文件清单。打包脚本用 [MakePRI](https://learn.microsoft.com/en-us/windows/uwp/app-resources/makepri-exe-command-options) 回读资源索引，以 [MakeAppx](https://learn.microsoft.com/en-us/windows/msix/package/create-app-package-with-makeappx-tool) 校验未签名包，另核对每个载荷文件的 SHA-256。产物保留在该作业本地，便携版发布工件不含 MSIX。安装、实际登录启动、签名、商店认证和提交需另行验收。
