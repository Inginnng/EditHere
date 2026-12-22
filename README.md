<p align="center">
  <a href="#下载与安装"><b>下载</b></a> ·
  <a href="#快速上手">快速上手</a> ·
  <a href="#核心功能">功能</a> ·
  <a href="#接入-ai">接入 AI</a> ·
  <a href="README.en.md">English</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/cover-zh-dark.webp">
    <img src="assets/readme/cover-zh-light.webp" width="1280" alt="EditHere · 你在图上标，AI 照着改。在工作台里框选标题和购买按钮，点选颜色选项，右侧列出三条对应的修改意见。">
  </picture>
</p>

<p align="center">
  <b>EditHere 把画面和批注一起交给 AI。</b><br>
  在截图里圈选按钮、拖动卡片，或标记视频帧。AI 可以对照原图、坐标和时间戳修改项目。
</p>

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe"><b>Windows</b></a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg">macOS</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage">Linux</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip">离线 Web</a>
</p>

## 快速上手

<a id="自己打开画面批注"></a>

1. **打开画面**　拖入图片。桌面版也可以按 `Alt+Shift+2` 截图。macOS 用 `Option+Shift+2`。
2. **写下意见**　框住「立即购买」，写下「按钮改成耳机同款橙色」。画面和右侧批注栏的编号一一对应。
3. **交给 AI**　复制批注图，或发送 JSON 和原图。在 [AI 发起的会话](#接入-ai)中，点 **「完成并返回 AI」**。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-zh-dark.webp">
    <img src="assets/readme/result-zh-light.webp" width="1280" alt="示例页面修改后，标题换成了「听见每个细节」，购买按钮变成橙色，右下角的颜色选项已移除。">
  </picture>
  <br><sub>效果示例 · EditHere 记录要求，AI 修改代码。</sub>
</p>

## 核心功能

![大爆炸把组件向左移 48 像素、组图按页批注、视频在第 3.20 秒标记画面](assets/readme/features.svg)

**圈选批注**　[点一下或画个框](assets/readme/annotate-zh.gif)，写下新文案或颜色。智能选块时，用滚轮切换选区大小。

**拖动布局**　开启[大爆炸](assets/readme/explode-zh.gif)，把组件拖到目标位置，拉动边缘调整大小。即使不写字，AI 也能看到移动前后的坐标。

**替换配图**　把新图拖进画布，选择嵌入，再调整位置、大小和角度。每张贴图都有独立的批注编号。

**多页评审**　把首页、详情页和弹窗放进[项目组图](docs/PROJECT-REVIEW.md)，逐页批注或写一条「整组意见」。最多 64 页，改完可在原组图复审。

**视频批注**　字幕挡住了人物？[暂停后圈出字幕](assets/readme/video-zh.gif)，反馈会保留时间戳和这一帧。点击时间轴标记就能回看。

**桌面工具**　[截图与置顶贴图](assets/readme/capture-zh.gif) · [滚动长截图](assets/readme/scrolling-zh.gif) · [本地文字识别](assets/readme/ocr-zh.gif) · 取色

<sub>动图演示操作方法，部分界面来自早期版本。</sub>

<details>
<summary><b>多页评审时，AI 会收到所有截图吗？</b></summary>

组图反馈保留完整的页面索引，只附上有批注或布局调整的页面。整组意见单独保存，例如「所有购买按钮统一用橙色」。AI 可以按页面 ID 替换改动过的截图，保留其他页面和顺序。[查看组图演示](assets/readme/image-set-zh.gif)

</details>

<details>
<summary><b>选块不准时，怎么只移动按钮的一部分？</b></summary>

开启「大爆炸」，按 `R` 切到框批注，在原来的蓝框里也能画出新的矩形切片。松手后即可移动或缩放。选中切片按 `Delete` 可取消选框并复位，文字批注保留。操作对象是截图中的像素区域，实际页面的布局和背景仍由 AI 在项目里修改。

</details>

## 下载与安装

<a id="选择使用方式"></a>

| 平台 | 下载最新正式版 |
| --- | --- |
| **Windows x64** | [安装器](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe) · [免安装 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64.zip) 需完整解压后运行 `EditHere.exe` |
| **macOS 14+** | [通用 DMG](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg) · 预览版，支持 Apple Silicon 和 Intel |
| **Linux x86_64** | [AppImage](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage) · 预览版，赋予执行权限后运行 |
| **离线 Web** | [网页 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip)，解压后双击 `EditHere.html`，无需安装 |

[全部发行版](https://github.com/Inginnng/EditHere/releases) · [SHA-256 校验和](https://github.com/Inginnng/EditHere/releases/latest/download/SHA256SUMS.txt) · [网页版说明](web/README.md) · [平台与分发目录](docs/DISTRIBUTION.md)

<details>
<summary><b>平台权限、升级和系统提示</b></summary>

- **Windows** 最低构建目标为 Windows 10 1809。安装器默认安装到当前用户目录，可选择加入 PATH，修改后需重开终端和 AI 工具。应用内更新会验证项目签名和 SHA-256，首次运行仍可能出现系统提示。0.12.7 及更早版本需[手动升级一次](docs/SECURITY.md)。
- **macOS** 预览版尚未公证。将应用拖入「应用程序」文件夹。首次截图需要屏幕录制权限，读取系统控件边界需要辅助功能权限。导入已有图片无需这两项权限。
- **Linux** 预览版面向 Ubuntu 24.04。截图和自动滚动能力因 X11 与 Wayland 而异。本地 OCR 需安装 Tesseract，详见 [Linux 说明](docs/LINUX.md)。

</details>

## 接入 AI

<a id="让-ai-发起一轮修改"></a>

把下面这段话发给能操作本机终端和文件的 AI 工具，如 Codex 或 Claude Code。只需[配置一次](docs/AI-SETUP.md)。

```text
请按 https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.md
为当前工具配置 EditHere 和 edithere skill。先复用本机已有程序，
需要安装时再下载适合本机的官方版本。完成后验证 CLI 和技能都能使用。
```

配置好后，就可以在项目里这样发起评审。

> 用 EditHere 打开首页和购物袋，让我一起标注。等我提交后，按批注修改代码，再把改过的页面截给我看。

这需要 AI 能运行项目、截图和修改源码。用普通网页聊天时，也可以手动发送批注图。**这两种用法都无需给 EditHere 配置模型密钥。**

<details>
<summary><b>免安装版、Web Agent、MCP 和 DeepSeek Harness</b></summary>

- **Windows 免安装版**可以沿用上面的提示词，补充「使用完整解压的 ZIP，通过绝对路径调用 `edithere-cli.exe`，不运行安装器，不改 PATH 或开机启动」。
- **桌面 MCP** 可通过[桌面连接器](connector/README.md)调用已安装的 EditHere。远程项目可参考 [VS Code Remote SSH](docs/AGENT-CLI.md#vs-code-remote-ssh远程项目与本地-windows-标注)。
- **Web Agent** [下载 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web-agent.zip)，按 [Web 安装指南](web/AI-SETUP.md)配置。MCP Apps 可在支持的客户端中内嵌工作台，需要 Node.js 20+。浏览器兼容模式支持 Node.js 18+，提交后通常需回到原对话说「继续」。
- **DeepSeek Harness** [下载 DSH 包](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-dsh.zip)，按 [DSH 说明](dsh/README.md)配置本机组图服务、CLI 和技能。

</details>

<details>
<summary><b>开发者如何通过命令行取得反馈？</b></summary>

```sh
edithere-cli annotate "/path/to/home.png" --output "/path/to/review-01.json"
```

用真实的绝对路径替换示例，每轮指定新的输出文件。`annotate` 会等待用户提交，`open` 仅打开素材。读取反馈时请保留配套原图。位置和尺寸以图像像素为单位，映射到页面时要考虑缩放比例。

[AI 与命令行](docs/AGENT-CLI.md) · [配套技能](skills/edithere/SKILL.md) · [反馈字段](docs/FEEDBACK.md) · [图片](schema/feedback-minimal-v4.schema.json) / [组图](schema/image-set-feedback-v1.schema.json) / [视频](schema/video-feedback-v1.schema.json) Schema

</details>

## 常见问题

<details>
<summary><b>图片会上传吗？「AI 解析」有什么用？</b></summary>

截图、选块、OCR 和批注都在本机完成。把反馈交给外部 AI 后，数据由该工具处理。桌面版会联网检查更新，可在设置中关闭启动检查。

如果对方只接收文字，可在桌面版「设置 → 实验室」开启 [AI 解析](docs/AI-INSTRUCTIONS.md)。它默认关闭，点击「开始解析」后才会把本次图文发给你配置的模型服务，使用你的 API 额度。生成的修改清单可以编辑、复制或保存。[查看演示（模型回复为示例回放）](assets/readme/ai-interpretation-zh.gif)

</details>

<details>
<summary><b>为什么「完成并返回 AI」是灰色的？</b></summary>

只有正在等待你提交的 AI 会话才会启用它。自行打开图片，或原会话已结束时，可以在导出菜单选择「复制带批注图片」或「复制 JSON 与原图」。离线 Web 版对应的选项叫「复制 JSON 与图片」。

</details>

<details>
<summary><b>可以保存项目，下次接着改吗？</b></summary>

可以。桌面版保存为 `.edithere`，Web 版保存为 `.edithere-web.json`，两种项目格式独立。组图会保留所有页面。视频项目只保存有批注或布局调整的帧，继续播放需要源视频，文件移走后可以重新关联。

</details>

## 交流与贡献

[反馈问题或建议](https://github.com/Inginnng/EditHere/issues) · [构建与开发](docs/DEVELOPMENT.md) · [贡献指南](CONTRIBUTING.md) · [贡献者许可协议](CLA.md) · [更新日志](CHANGELOG.md)

反馈 QQ 群 **1018416966**，加群请注明来自 GitHub。提交问题时请附系统版本、EditHere 版本、复现步骤和可以公开的示例。

<details>
<summary><b>作者的话</b></summary>

我是印迹，学生个人开发者。

做它的原因很直接：Vibe Coding 时 AI 像一台许愿机，一句话就能变出能跑的界面；可一旦要改细节，想法很清楚，但要表达就很困难。于是我想，能不能把需求直接标在图上——哪一块、多大、往哪挪，让想法先被看见，再被实现。EditHere 就是这个想法的产物。

如果你觉得它有用，欢迎在 GitHub 点一个 Star，或把遇到的问题提给我。感谢使用它的你。

</details>

感谢 [LINUX DO](https://linux.do/)、[HelloGitHub](https://hellogithub.com/repository/Inginnng/EditHere) 社区和所有贡献者的建议与反馈。

<p align="center">
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="https://abroad.hellogithub.com/v1/widgets/recommend.svg?rid=92e309a8378848d5823f34e72c86a498&amp;claim_uid=PpE4IYUeqyvVRBC" width="200" alt="HelloGitHub 推荐"></a>
</p>

## 许可与商业合作

EditHere 采用 [PolyForm Noncommercial 1.0.0](LICENSE) 源码可用许可。非商业使用、修改和分发须遵守[许可条款](LICENSING.md)并保留相应声明。**商业用途需另行取得作者书面授权**，详见[商业授权与合作](COMMERCIAL-LICENSE.md)，联系 <inginnng@163.com>。

[商标与品牌政策](TRADEMARK-POLICY.md) · [第三方声明](packaging/THIRD-PARTY-NOTICES.md)

---

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/releases/latest"><img src="https://img.shields.io/github/v/release/Inginnng/EditHere?label=Release&amp;labelColor=303b54&amp;color=3674ed" alt="最新发行版"></a>
  <a href="https://github.com/Inginnng/EditHere/releases"><img src="https://img.shields.io/github/downloads/Inginnng/EditHere/total?label=Downloads&amp;labelColor=303b54&amp;color=3674ed" alt="下载量"></a>
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date"><img src="https://img.shields.io/github/stars/Inginnng/EditHere?label=Stars&amp;labelColor=303b54&amp;color=3674ed" alt="Star 历史"></a>
</p>
<p align="center">
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</p>
