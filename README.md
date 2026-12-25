# TeXHop 随式贴

**把 AI 回答里的 LaTeX 公式和正文一起粘贴到 Word 或 OneNote。** 公式可以直接编辑，标题、加粗和列表也会尽量保留。

**[下载 TeXHop.exe](https://github.com/Leafuke/TeXHop/releases/latest/download/TeXHop.exe)** · Windows x64 · [English](README.en.md)

![Word 中的可编辑公式示例，正文里有电流 I，下方是磁场公式](docs/images/word.png)

- **复制即转换**　开启自动转换后，照常按 `Ctrl+C`、`Ctrl+V`，不用逐个插入公式。
- **毫秒级转换**　本机实测，预热后转换一段含 6 个常用公式的富文本约需 25 毫秒。
- **轻量常驻**　单个文件不到 3 MB，免安装，空闲时几乎不占用 CPU。
- **离线处理**　无需联网，不上传剪贴板内容。粘贴到记事本仍能看到原文。

## 试一试

1. 运行 `TeXHop.exe`，在任务栏通知区域打开 **π → 快速上手 → 试用一次**。
2. 在 30 秒内点击下方代码块右上角的**复制按钮**。
3. 转换完成后，在 Word 正文按 `Ctrl+V`，试着把分母里的 `d` 改成 `r`。

```text
电流为 \(I\)，距导线 d 处的磁场为
\[ B=\frac{\mu_0 I}{2\pi d} \]
```

[使用指南](docs/user/README.md) · [兼容性](docs/COMPATIBILITY.md) · [隐私声明](PRIVACY.md) · [反馈问题](https://github.com/Leafuke/TeXHop/issues/new/choose) · [Apache-2.0](LICENSE)
