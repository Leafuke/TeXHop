# TeXHop 离线依赖

本目录是可直接构建的固定输入。CMake 读取 [逐文件 SHA-256](../cmake/dependencies.sha256) 校验，不联网。保留以下来源的原始文件，版本随源码分发。修改或升级时须重新核对许可、更新清单与 [随包声明](../THIRD_PARTY_NOTICES.md)，重复结构和 Office 验收。

| 文件 | 来源 | 使用范围 |
|---|---|---|
| quickjs-ng-0.19.0.zip | [QuickJS-NG v0.19.0 源码](https://codeload.github.com/quickjs-ng/quickjs/zip/refs/tags/v0.19.0) | 构建目录解压，静态链接 C11 的 qjs 核心。未启用 libc、CLI 和外部模块加载 |
| js/markdown-it.umd.min.js | [markdown-it 15.2.1](https://registry.npmjs.org/markdown-it/-/markdown-it-15.2.1.tgz) 的 dist/browser | 保持 UMD 原样 |
| js/cdn.umd.js | [@mdit/plugin-tex 1.3.0](https://registry.npmjs.org/@mdit/plugin-tex/-/plugin-tex-1.3.0.tgz) 的 dist | 上游提交 9f02fe8110ff5ea45f89e24605f9abfba59aefeb。项目扩展在 scripts 中 |
| js/katex.min.js | [KaTeX 0.19.1](https://registry.npmjs.org/katex/-/katex-0.19.1.tgz) 的 dist | 只嵌入脚本，不附字体或 CSS |
| js/parse5.min.js | [parse5 8.0.0](https://registry.npmjs.org/parse5/-/parse5-8.0.0.tgz) 与 [entities 6.0.1](https://registry.npmjs.org/entities/-/entities-6.0.1.tgz) | 通过 esbuild 0.25.12 打包的无外部模块 IIFE。仅富文本转换加载，运行环境不依赖 Node.js |
| wil | [Microsoft.Windows.ImplementationLibrary 1.0.260126.7](https://api.nuget.org/v3-flatcontainer/microsoft.windows.implementationlibrary/1.0.260126.7/microsoft.windows.implementationlibrary.1.0.260126.7.nupkg) | 保留 include、LICENSE、ThirdPartyNotices.txt。原始包 SHA-256 为 7d67bc71dd0edc342db44ea0334ac9b6a1776514f81694b0b5b3c7ac9d608e42 |

### 复核 HTML 解析器

在临时空目录中按下列命令重建，使用 LF、UTF-8 无 BOM 的入口。esbuild 只用于重建第三方资源。普通 CMake 构建使用已校验的成品。比对 `cmake/dependencies.sha256` 中的哈希，勿直接覆盖源码目录。

```powershell
npm install --ignore-scripts --no-fund --no-audit --save-exact parse5@8.0.0 entities@6.0.1 esbuild@0.25.12
[IO.File]::WriteAllText((Join-Path (Get-Location) 'entry.mjs'), 'export { parse, parseFragment } from "parse5"; export { decodeHTML } from "entities";' + [char]10)
node node_modules/esbuild/bin/esbuild entry.mjs --bundle --platform=neutral --target=es2022 --minify --format=iife --global-name=TeXHopHTML --outfile=parse5.min.js
Get-FileHash -Algorithm SHA256 parse5.min.js
```

parse5 的许可文件保存在 `notices/parse5.txt`。entities 6.0.1 与已收录的 8.1.0 许可文字相同，两者共用 `notices/entities.txt`。

notices 收录对应许可、Unicode 表声明及浏览器包相关的传递依赖声明。npm 的命令行参数处理器、Pandoc、Temml 及其他对照项目不随应用交付。
