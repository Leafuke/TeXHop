# Windows x64 发行指南

项目地址为 [Leafuke/TeXHop](https://github.com/Leafuke/TeXHop)。本指南区分离线审阅、GitHub 发布和 WinGet 提交。后两个阶段涉及对外公开，由维护者在批准后执行。

## A · 准备并审阅本地版本

1. 在独立检出中检查 `git status --short --branch`、`git remote -v`、`git log --format="%h %an %ae %cn %ce %s"`。首次公开前核对历史作者及提交者邮箱、公开文件和截图。只使用脱敏仓库。原始备份、私有映射和本地验收材料均不公开。
2. 更新 CMake 版本、双语更新记录、隐私说明、下载地址及[双语发行说明](releases/v0.12.1.md)。检查[依赖](DEPENDENCIES.md)、[兼容性](COMPATIBILITY.md)和[验收范围](TESTING.md)。正式发布时，将双语更新记录里的「未发布」换成实际发布日期，并移除发行说明中的预告字样。版本号与对应文档需要同步，不能从只有代码改动的中间提交创建标签。在干净的输出目录运行下列检查，每一步都应返回 0。

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
./out/build/Release/texhop_tests.exe
node --test tests/js/convert.test.cjs
cmake --install out/build --config Release --prefix out/install-check
pwsh -NoProfile -File tools/Package.ps1 -Tag v0.12.1
pwsh -NoProfile -File tools/Test-Package.ps1 -Install out/install-check
pwsh -NoProfile -File tools/New-WinGetManifest.ps1
```

3. 只交付 out/release 下的 TeXHop.exe、TeXHop-v0.12.1-windows-x64.zip 和 SHA256SUMS.txt。ZIP 内是同一份 EXE 和八份文档。核对未签名说明、离线许可、第一次试用、移动路径及卸载提示。WinGet 本地校验只检查清单，不能证明可下载或已上架。
4. 保留本地回退点。构建时间和路径可能使重新构建的 EXE 以及重新压缩的 ZIP 哈希发生变化。每次都核对同一批文件，不能混用不同运行生成的哈希。
5. 执行[离屏窗口和诊断验证](TESTING.md#v0120-原生窗口)，单独核对快捷键冲突恢复及等待超时。真实剪贴板测试按[授权和桌面约束](TESTING.md#再验证真实粘贴)进行。未通过隔离窗口站检查时，不要使用交互桌面的剪贴板替代。
6. 在 `site/` 中执行 `npm test`。网站构建使用已发布标签中的指南、隐私声明和截图。已有本地缓存时，可用 `npm run build:cached` 和 `npm run check` 验证现行正式版。发布后检查中英文首页、跳过操作说明、截图和下载链接是否对应同一版本。

## B · GitHub 正式发行

1. 按批准范围建立或核实目标仓库，确认所有者、可见性、默认分支 main 和远端历史。若远端已有提交，先检查差异，不强制推送。仅推送审核后的 main 和明确选定的版本标签，不推送备份或私有引用。
2. 启用 Issues 和私密安全报告，检查模板、首页及源码链接。等待 Windows x64 工作流通过，核对 runner、MSVC 和 CMake 版本。确认发布版本和保护规则后，在通过的提交上创建带说明的 v0.12.1 标签并推送该标签。
3. 在 GitHub Actions 手动选择该标签运行 **Prepare a draft release**。也可用 `gh workflow run release.yml --ref v0.12.1`。工作流用只读权限重新构建一次，检查安装目录和附件，再将三份文件传给有发行权限的草稿任务。普通推送和 PR 不创建发行版。若已有同名草稿，请先人工核对，勿覆盖。
4. 从草稿下载这三份资产到空目录，运行 `./tools/Test-Package.ps1 -Output out/download-check`，重新核对文件与试用结果。若采用已复核的本地版本进行手工发行，则把该批三份文件一起附到草稿，跳过工作流生成草稿的步骤。不要混合两次构建。
5. 核对[说明](releases/v0.12.1.md)，保持 Pre-release 未选中，确认 Latest 后再发布。用未登录浏览器试下载 `releases/latest/download/TeXHop.exe` 和本版固定链接，核对哈希、项目与反馈入口。若出现问题，先在发行页警示用户，回退 Latest 到上一个可用版本（如有），另发修复版本，不替换既有资产。

## C · WinGet 社区源

1. 在当前版本标签对应的源码中，将公开发行的三份下载件放入 out/download-check。运行 `./tools/New-WinGetManifest.ps1 -Assets out/download-check`。输出在 `out/winget/manifests/l/Leafuke/TeXHop/0.12.1/`。源模板保存在 [packaging/winget](../packaging/winget/)。使用版本固定的 ZIP 下载地址及其哈希，不能使用 latest。核对[社区提交规范](https://github.com/microsoft/winget-pkgs/blob/master/doc/Policies.md)及包名占用情况。
2. 在允许安装本地清单的临时 Windows 用户或虚拟机验证 `winget install --manifest <清单目录>`、texhop 命令、首次运行、退出与再次启动。测试标准用户，记录系统及 WinGet 版本。首次上架若无可升级版本，先用隔离的本地旧版或留待下一版复验。
3. 开启登录启动后验证路径移动与修复，观察常驻旧版时的升级结果，再退出后升级，检查设置继承。卸载前先取消登录启动并退出，运行 `winget uninstall --id Leafuke.TeXHop --exact`。检查命令别名、安装文件及当前用户 Run 项，另验忘记关闭登录启动的残留情况。应用偏好与手动保存的报告由用户决定是否删除。
4. 只向 [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs) 提交该版本四份 YAML。通过社区审核后在干净环境用 `winget install --id Leafuke.TeXHop --exact --source winget` 验证，再把命令加入双语首页。跟踪下载、扫描、安装及审核反馈。
