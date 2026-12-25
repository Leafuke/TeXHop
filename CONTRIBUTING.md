# 参与随式贴开发 · Contributing

欢迎使用中文或英文提交问题及改动。开始前请查看[使用指南](docs/user/README.md)、[架构设计](docs/ARCHITECTURE.md)和[兼容性矩阵](docs/COMPATIBILITY.md)。

1. 从 main 创建分支。按[开发指南](docs/DEVELOPMENT.md)构建，按[测试指南](docs/TESTING.md)验证。
2. 一次聚焦一个问题。转换缺陷请补充最小脱敏用例和相邻反例，保留原文恢复、版本检查和离线处理约束。
3. 默认使用模拟剪贴板。真实剪贴板仅在授权且输入可替换时测试。遇到新复制立即停止。请勿上传原始对话、个人笔记、密钥或本地路径。
4. 修改可见行为时同步两种语言的界面及指南。提交使用 Conventional Commits，例如 `fix(clipboard): 避免覆盖新复制`。PR 中列出实际验证及未验证项。

自有内容采用 [Apache-2.0](LICENSE)。引入依赖前请核对[来源、许可及离线构建要求](docs/DEPENDENCIES.md)。安全问题请按[安全政策](SECURITY.md)私下报告。

## English

Branch from main. Use Visual Studio 2026 with MSVC 14.52, Windows SDK and CMake 4.5.1. Build dependencies are included. Run these commands from the repository root.

```powershell
cmake --preset windows
cmake --build --preset release --parallel
ctest --preset release
node --test tests/js/convert.test.cjs
```

Keep each change focused. Include sanitized regression cases, test results and any gaps. Update both languages for user-visible changes.

Use simulated clipboard tests by default. Only use a real clipboard with permission and disposable input. Stop on any new external copy. Keep private content out of issues and pull requests. Preserve offline processing and safe restoration. Check licenses before adding dependencies.
