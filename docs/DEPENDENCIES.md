# TeXHop 离线依赖

[third_party/](../third_party/) 存放构建所需的上游文件。下表的路径均相对于该目录。配置时 [CMake](../cmake/Dependencies.cmake) 离线核对[逐文件 SHA-256](../cmake/dependencies.sha256)，原始换行也参与校验。校验失败时先检查检出方式和上游文件来源。

| 文件 | 来源 | 使用范围 |
|---|---|---|
| quickjs-ng-0.19.0.zip | [QuickJS-NG v0.19.0 源码](https://codeload.github.com/quickjs-ng/quickjs/zip/refs/tags/v0.19.0) | 构建时用同一份源码生成 qjsc 和 C11 的 qjs 核心。应用只链接 qjs，不分发 qjsc，不启用 libc 或外部模块加载 |
| js/markdown-it.umd.min.js | [markdown-it 15.2.1](https://registry.npmjs.org/markdown-it/-/markdown-it-15.2.1.tgz) 的 dist/browser | 保持 UMD 原样 |
| js/cdn.umd.js | [@mdit/plugin-tex 1.3.0](https://registry.npmjs.org/@mdit/plugin-tex/-/plugin-tex-1.3.0.tgz) 的 dist | 上游提交 9f02fe8110ff5ea45f89e24605f9abfba59aefeb。项目扩展在 scripts 中 |
| js/katex.min.js | [KaTeX 0.19.1](https://registry.npmjs.org/katex/-/katex-0.19.1.tgz) 的 dist | 只嵌入脚本，不附字体或 CSS |
| js/parse5.min.js | [parse5 8.0.0](https://registry.npmjs.org/parse5/-/parse5-8.0.0.tgz) 与 [entities 6.0.1](https://registry.npmjs.org/entities/-/entities-6.0.1.tgz) | 通过 esbuild 0.25.12 打包的无外部模块 IIFE。仅富文本转换加载，运行环境不依赖 Node.js |
| wil | [Microsoft.Windows.ImplementationLibrary 1.0.260126.7](https://api.nuget.org/v3-flatcontainer/microsoft.windows.implementationlibrary/1.0.260126.7/microsoft.windows.implementationlibrary.1.0.260126.7.nupkg) | 保留 include、LICENSE、ThirdPartyNotices.txt。原始包 SHA-256 为 7d67bc71dd0edc342db44ea0334ac9b6a1776514f81694b0b5b3c7ac9d608e42 |

## 升级依赖

字节码与 QuickJS 版本和构建配置绑定。用本次构建的 `qjsc` 将固定脚本编译为经典脚本字节码，去掉源码和调试信息。各配置的中间文件保存在各自构建目录的 `scripts/<配置>/` 下。不要从发布包、其他版本或外部缓存导入字节码。

只有构建工具 `qjsc` 需要 `qjs-libc`。0.19.0 的这两个目标有三处已复核的 MSVC 告警。两处 C4702 是 `abort` 和 `exit` 后的返回语句。C4701 位于 `js_evalScript`，只有非函数分支使用字符串长度，该分支已由 `JS_ToCStringLen` 写入长度。升级时按新源码复核[告警基线](../tools/analysis-baseline.json)。

1. 核对上游发行包、传递依赖和再分发许可。将本地适配放在 [scripts/](../scripts/) 或 [src/](../src/)，便于与原版对照。
2. 先核对新旧文件差异，再更新哈希清单、上表和[随包声明](user/THIRD_PARTY_NOTICES.md)。新增脚本还需检查[资源清单](../resources/scripts.rc.in)、[构建依赖](../CMakeLists.txt)及[加载顺序](../src/engine/js_host.cpp)。
3. 在干净的构建目录跑[回归测试](TESTING.md)。变更渲染或解析时，对照同一份输入的公式位置、数学树和 Office 导入效果。

## 复核 HTML 解析器

在临时空目录中按下列命令重建，使用 LF、UTF-8 无 BOM 的入口。esbuild 只用于重建第三方资源。普通 CMake 构建使用已校验的成品。比对 `cmake/dependencies.sha256` 中的哈希，勿直接覆盖源码目录。

```powershell
npm install --ignore-scripts --no-fund --no-audit --save-exact parse5@8.0.0 entities@6.0.1 esbuild@0.25.12
[IO.File]::WriteAllText((Join-Path (Get-Location) 'entry.mjs'), 'export { parse, parseFragment } from "parse5"; export { decodeHTML } from "entities";' + [char]10)
node node_modules/esbuild/bin/esbuild entry.mjs --bundle --platform=neutral --target=es2022 --minify --format=iife --global-name=TeXHopHTML --outfile=parse5.min.js
Get-FileHash -Algorithm SHA256 parse5.min.js
```

parse5 的[许可文件](../third_party/notices/parse5.txt)随源码保存。entities 6.0.1 与已收录的 8.1.0 许可文字相同，两者共用[一份声明](../third_party/notices/entities.txt)。

notices 收录对应许可、Unicode 表声明及浏览器包相关的传递依赖声明。npm 的命令行参数处理器、Pandoc、Temml 及其他对照项目不随应用交付。

## 发行时的许可核对

项目自有代码、脚本和文档采用 [Apache License 2.0](../LICENSE)，保留各自的版权声明。上游文件沿用原有许可。发行包保留完整的第三方声明，包括 QuickJS 的 Unicode 数据、浏览器脚本的传递依赖及 WIL 附加声明。当前分发清单没有额外的 Apache NOTICE 归属文件。更换依赖时重新核对上游要求，尤其是修改过的文件和归属声明。
