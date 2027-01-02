# 随式贴官网维护指南

官网源码在 [site/](../site/)，使用 Astro 构建静态页面，Starlight 负责文档导航，Pagefind 负责搜索。桌面应用的 CMake 构建和发行包不依赖网站。站点部署路径为 `/TeXHop/`，中文为默认语言，英文路径为 `/TeXHop/en/`。

## 本地预览

使用 Node.js 24、npm 和 Git。在仓库根目录执行以下命令。首次安装依赖、获取发行信息需要联网。本地仓库应包含正式版标签和对应的 Git 对象。

```powershell
Set-Location site
npm ci
npm test
npm run build
npm run check
npm run preview -- --host 127.0.0.1 --port 4321
```

打开[本地首页](http://127.0.0.1:4321/TeXHop/)。如果端口已占用，按终端提示切换端口，保留 `/TeXHop/` 前缀。用 Ctrl+C 停止当前预览进程。

日常编辑可用 `npm run dev`。它先同步正式版资料，再启动开发服务器。验证搜索时请使用 `npm run build` 和 `npm run preview`，搜索索引在生产构建时生成。已有成功的本地同步记录且暂时无法联网时，可运行 `npm run build:cached` 重建同一版本。此模式不查询新版本，CI 禁用。

## 正式版与站点内容

- [同步脚本](../site/scripts/sync-release.mjs)查询 GitHub Latest 正式版，核对本地标签所指提交和远端一致。缺少标签时，先在根目录运行 `git fetch origin --tags`。若同名标签对应不同提交，先核实差异。
- [内容映射](../site/scripts/content.mjs)只读取指定提交的双语指南、更新日志、隐私声明、根 README 兼容性表以及站点所需截图。文档标题按主题配对。例如英文的故障排查与隐私合为一章，而中文分两章。改动章节名称时同步调整映射，保持既有网址稳定。
- 下载中心和更新日志展示软件版本号。首页和教程正文省略版本标签，隐私页链接到相应版本的声明原文。下载链接仍固定到同一正式版的 EXE、ZIP 和 `SHA256SUMS.txt`。首页、独立教程与示例可以随网站代码更新，发布时应核对文案、截图及签名状态。
- `site/src/content/docs/`、`site/public/screens/`、`site/src/generated/`、`site/.release/`、`site/.astro/` 与 `site/dist/` 为本地生成内容。修改文档原稿时保留桌面应用使用的原文件名和链接。请勿直接编辑生成物。
- 新增界面文案时同时维护中英文。入口见 [Header](../site/src/components/Header.astro) 和 [lib.ts](../site/src/lib.ts)。两个语言版本应使用相同的主题路径，确保切换语言时仍能看到对应内容。
- [公式示例库](../site/src/components/Examples.astro)使用内置示例在构建时生成 KaTeX 预览。复制按钮只在点击时写入所示原文。首页的 Ctrl+C、Ctrl+V 键帽只播放演示。

## 检查与验收

`npm test` 检查发行附件、草稿和预发布版筛选、章节映射和遗漏章节。测试使用 `v0.11.0` 作为固定的双语回归样例。`npm run build` 生成站点并执行以下检查。

1. 核对站内资源、文档链接和锚点，确认语言对应、规范网址、站点地图和双语索引覆盖率。下载链接必须属于同一正式版。
2. 从构建后的中英文示例页提取每个复制按钮的 `data-source`。检查原文、锚点、顺序和预览中的行内、独立公式数量。v0.13.0 之前的标签继续在 Node 中执行对应提交的原脚本。新版本由标签中 `TEXHOP_EXAMPLE_SCHEMA` 声明能力，缺失或不支持时中止。Linux 生成 `.release/examples-v1.txt`，随后在 Windows 检出相同的正式提交，核对 HEAD、标签和文件头，再用 [原生示例检查器](../tests/integration/examples.cpp) 逐条转换。此工具只链接核心库，不启动托盘或读取剪贴板。新版本仅完成站点构建时，日志会明确提示尚待原生检查。

在含有新标签的独立源码副本中逐一复核。将生成的示例清单放入该副本的 `out/site-inputs/`，以下命令中的 HEAD 须为该正式标签对应的提交。

```powershell
cmake --preset windows -DBUILD_TESTING=OFF -DTEXHOP_BUILD_EXAMPLE_CHECK=ON
cmake --build --preset release --target texhop_examples --parallel
./out/build/Release/texhop_examples.exe out/site-inputs/examples-v1.txt (git rev-parse HEAD)
```

[候选文档检查](../.github/workflows/candidate-docs.yml)独立读取当前工作树的双语 README、隐私说明、更新日志和截图，用完整历史复核 v0.11.0 的旧版映射。只修改这些资料不会扩大 Pages 的部署触发范围。

手动检查生产预览中的手机菜单、桌面导航、主题记忆和搜索。建议搜索“WPS 演示”和“WPS Presentation”，并确认从示例跳到另一种语言仍能定位相同公式。

浏览器自动验收用模拟剪贴板，核对换行和定界符。真实剪贴板及 Office、WPS 客户端验收遵循[测试指南](TESTING.md)。把本地截图和验收记录放在 `out/verify/` 下。

## 经确认后上线

首次本地验收通过并获准上线后，在仓库 Settings → Pages 中选 GitHub Actions 作为发布源。将网站相关改动合入 `main`，必要时从 Actions 手动运行 [TeXHop website](../.github/workflows/pages.yml)。确认 `github-pages` 环境允许预定的分支和正式发行标签部署。预期网址为 [TeXHop 项目站](https://leafuke.github.io/TeXHop/)。

- 网站相关的 PR 只执行检查。网站源码或网站工作流进入 `main` 后重建。正式版公开后重新查询 Latest，使用 `main` 的网站模板和正式标签的内容构建。桌面端的草稿工作流保持独立。
- 网络异常、必要附件缺失、双语章节不能映射、版本不一致或任一必要检查失败时，部署任务不会执行。检查日志后修正问题，再从 `main` 手动运行。更改 Latest 指向后也可手动运行，重建页面与搜索索引。回退到缺少必要章节的旧版时，先使网站适配对应版本。
- 发布后检查首页、英文深层链接、404 页、主题、搜索及三个下载入口。实际下载与校验按[发行指南](RELEASING.md)执行。
- 正式版发布前后可能从同一提交部署两次。核对中英文首页和下载页中 `releases/download/vX.Y.Z/` 的实际版本，再对照更新日志日期。如果线上仍是旧版，先检查 `npm run sync` 输出的标签和提交，再核对 `github-pages` 产物里的 `download/index.html` 和 `en/download/index.html`。缓存更新后仍有差异时，核对 Pages 部署记录，从新的 `main` 提交重新运行网站工作流，保留正式标签和发行附件。
