<p align="center">
  <a href="https://github.com/Inginnng/EditHere/stargazers"><img src="https://img.shields.io/github/stars/Inginnng/EditHere?style=flat&amp;label=Stars&amp;labelColor=253553&amp;color=eca641&amp;logo=github&amp;logoColor=white" alt="GitHub Stars"></a>
  <a href="https://github.com/Inginnng/EditHere/releases"><img src="https://img.shields.io/github/downloads/Inginnng/EditHere/total?label=Downloads&amp;labelColor=253553&amp;color=3674ed" alt="累计下载量"></a>
  <a href="https://github.com/Inginnng/EditHere/releases/latest"><img src="https://img.shields.io/github/v/release/Inginnng/EditHere?label=Release&amp;labelColor=253553&amp;color=3674ed" alt="最新版本"></a>
  <a href="#下载与安装"><img src="https://img.shields.io/badge/Windows%20%C2%B7%20macOS%20%C2%B7%20Linux%20%C2%B7%20Web-253553" alt="Windows · macOS · Linux · Web"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/PolyForm%20Noncommercial%201.0.0-253553" alt="PolyForm Noncommercial 1.0.0"></a>
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="https://abroad.hellogithub.com/v1/widgets/recommend.svg?rid=92e309a8378848d5823f34e72c86a498&amp;claim_uid=PpE4IYUeqyvVRBC" width="100" alt="HelloGitHub 推荐"></a>
</p>

<p align="center">
  <a href="#快速上手"><b>快速上手</b></a> ·
  <a href="#核心功能">演示</a> ·
  <a href="#下载与安装">下载</a> ·
  <a href="#接入-ai">接入 AI</a> ·
  <a href="#支持与致谢">支持</a> ·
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
  圈选按钮、拖动卡片、标记视频帧。每条意见都带着对应的坐标或时间戳。
</p>

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe"><b>Windows</b></a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg">macOS</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage">Linux</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip">离线 Web</a>
</p>

<p align="center"><sub>
  <a href="CHANGELOG.md">更新日志</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</sub></p>

## 快速上手

<a id="自己打开画面批注"></a>

### 在浏览器里做一次批注

1. **打开程序**　[下载离线 Web 版](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip)，解压后双击 `EditHere.html`。点 **「打开示例画布」**，就能看到一张仪表盘。无需安装或配置模型。
2. **框住按钮**　按 <kbd>R</kbd> 或点底部的「框」，圈住仪表盘右上角的 **Export**，输入「把 Export 改成『导出报表』」，点 **「保存批注」**。右侧会出现第 1 条意见。
3. **导出反馈**　点右上角 **「导出反馈」**，保持「原图嵌入 JSON」未勾选，再点 **「复制 JSON 与图片」**。浏览器会下载 `示例仪表盘-feedback.zip`，内含原图 PNG 和记录位置、文字的 JSON。

关闭导出窗口，点「打开」选回刚下载的 ZIP。若提示替换素材，确认已下载后再继续，就能重新看到这条批注。想让 AI 修改项目，请把原图和 JSON 一起交给能编辑源码的 AI，或[直接让 AI 发起评审](#在自己的项目里试用)。

### 编辑首图里的三条批注

[**下载耳机商品页示例**](https://github.com/Inginnng/EditHere/raw/refs/heads/codex/native/assets/readme/quickstart-zh.zip)　这个 ZIP **不用解压**。在 Web 版点「打开」，选中 `quickstart-zh.zip`。点第 2 条意见旁的铅笔，把「橙色」改成「蓝色」，保存后再导出一次。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-zh-dark.webp">
    <img src="assets/readme/result-zh-light.webp" width="1280" alt="示例页面修改后，标题换成了「听见每个细节」，购买按钮变成橙色，右下角的颜色选项已移除。">
  </picture>
  <br><sub>这里展示原始三条批注的预期效果。EditHere 记录要求，AI 在项目里改代码。</sub>
</p>

<a id="让-ai-发起一轮修改"></a>

### 在自己的项目里试用

在 Windows 或 macOS 上，用 Codex 或 Claude Code 打开项目，把下面整段发给它。AI 需要能运行项目、截图和修改源码。Linux 用户可以参考 [AppImage 与 CLI 用法](docs/LINUX.md)。

```text
按 https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.md
配置 EditHere 和当前工具的 edithere skill，优先复用已有程序，验证 CLI 和技能。
运行当前项目，把首页的真实截图交给 EditHere，让我标注。
等我提交后，按批注修改代码并验证，再把更新后的截图交给我复审。
```

画面打开后，圈出想改的地方，写下意见，点 **「完成并返回 AI」**。只想自己截图时，用桌面版的 <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd>，macOS 将 Alt 换成 Option。[更多接入方式](#接入-ai)

<details>
<summary><b>看演示 · 从 AI 打开截图到按批注修改</b></summary>

![AI 打开画面，用户圈出问题并写下批注，AI 读取提交的反馈](assets/readme/hero-zh.gif)

</details>

## 核心功能

![大爆炸把组件向左移 48 像素、组图按页批注、视频在第 3.20 秒标记画面](assets/readme/features.svg)

| 想改哪里 | 在 EditHere 里怎么做 |
| --- | --- |
| 按钮的文字或颜色 | **点一下或画个框**，写下新文案或颜色。智能选块时，滚动鼠标切换选区大小。 |
| 卡片的位置和尺寸 | 开启 **大爆炸**，拖动卡片或拉动边缘。即使不写文字，AI 也能看到移动前后的坐标。 |
| 商品配图 | **拖入新图**，选择嵌入，调整位置、大小和角度。每张贴图都有独立编号。 |
| 多个页面的同一处细节 | 把最多 64 页放入[项目组图](docs/PROJECT-REVIEW.md)，逐页批注或写一条 **整组意见**，更新截图后原地复审。 |
| 第 3 秒挡住人物的字幕 | **暂停后框住字幕**。反馈保留这一帧和时间戳，点击时间轴标记就能回看。 |
| 只接收文字的 AI | 用桌面版的 [AI 解析](docs/AI-INSTRUCTIONS.md)把图文意见整理成 **可编辑的文字清单**。需自行配置模型。 |

### 操作演示

<sub>点击展开动图。部分录屏来自早期版本，按钮位置可能与当前界面略有不同。</sub>

<details>
<summary><b>圈选与拖动</b>　点选、框选、移动和缩放</summary>

![智能选块、点批注、框批注及全局意见](assets/readme/annotate-zh.gif)

![开启大爆炸，拖动按钮并缩放卡片](assets/readme/explode-zh.gif)

**只想移动按钮的一部分？** 开启「大爆炸」，按 `R`，在蓝框内也能画出新的矩形切片。松手后即可移动或缩放。选中切片按 `Delete` 可取消选框并复位，文字批注保留。移动的是截图中的像素区域，实际页面布局由 AI 在项目里修改。

</details>

<a id="组图演示"></a>

<details>
<summary><b>项目组图</b>　逐页批注、整组意见与复审</summary>

![在三个页面之间切换，逐页批注并添加整组意见，更新页面后复审](assets/readme/image-set-zh.gif)

组图反馈保留完整的页面索引，只附上有批注或布局调整的页面。整组意见单独保存，例如「所有购买按钮统一用橙色」。AI 可以按页面 ID 替换改动过的截图，保留其他页面和顺序。

</details>

<details>
<summary><b>视频批注</b>　暂停、标记与回看</summary>

![在视频的不同时间点添加批注，点击时间轴标记回看](assets/readme/video-zh.gif)

只有添加了批注或布局变化的帧才会进入反馈。视频格式支持取决于系统或浏览器的解码能力。

</details>

<a id="ai-解析演示"></a>

<details>
<summary><b>AI 解析</b>　把图文批注整理成文字</summary>

![桌面版 AI 解析窗口中核对、编辑并复制修改清单](assets/readme/ai-interpretation-zh.gif)

演示中的模型回复为本地示例回放。实际使用时，在「设置 → 实验室」配置服务，点击「开始解析」才会发送本次图文并消耗 API 额度。

</details>

<details>
<summary><b>桌面工具</b>　截图、置顶贴图、取色、长截图与 OCR</summary>

**截图与置顶贴图**　截取选区后，可直接批注或把截图置顶作为参考。按 `C` 进入取色模式。

![截图时悬停选块，调整截图样式并置顶](assets/readme/capture-zh.gif)

**滚动长截图**　框住需要滚动的区域，边滚动边拼接，完成后可裁剪或继续批注。

![滚动时连续拼接截图并预览](assets/readme/scrolling-zh.gif)

**本地文字识别**　点击识别结果定位原文，按行或整段复制。

![文字识别后逐行定位原图中的文字](assets/readme/ocr-zh.gif)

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

如果已按[快速上手](#在自己的项目里试用)配置好桌面版，之后在项目对话里直接说就可以了。

> 用 EditHere 打开首页和购物袋，让我一起标注。等我提交后，按批注修改代码，再把改过的页面截给我看。

[桌面配置指南](docs/AI-SETUP.md)适用于 Windows 和 macOS。Linux 预览版请参考 [AppImage 与 CLI 用法](docs/LINUX.md)。普通网页聊天可以直接粘贴批注图。**批注、导出和交给现有 AI 都无需在 EditHere 里配置模型密钥。**

<details>
<summary><b>免安装版、Web Agent、MCP 和 DeepSeek Harness</b></summary>

- **Windows 免安装版**可以沿用[快速上手中的提示词](#在自己的项目里试用)，补充「使用完整解压的 ZIP，通过绝对路径调用 `edithere-cli.exe`，不运行安装器，不改 PATH 或开机启动」。
- **桌面 MCP** 可通过[桌面连接器](connector/README.md)调用已安装的 EditHere。远程项目可参考 [VS Code Remote SSH](docs/AGENT-CLI.md#vs-code-remote-ssh远程项目与本地-windows-标注)。
- **Web Agent** [下载 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web-agent.zip)，按 [Web 安装指南](web/AI-SETUP.md)配置。MCP Apps 可在支持的客户端中内嵌工作台，需要 Node.js 20+。浏览器兼容模式支持 Node.js 18+，提交后通常需回到原对话说「继续」。
- **DeepSeek Harness** [下载 DSH 包](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-dsh.zip)，按 [DSH 说明](dsh/README.md)配置本机组图服务、CLI 和技能。

</details>

<details>
<summary><b>开发者如何通过命令行取得反馈？</b></summary>

已将 `edithere-cli` 加入 PATH 时，可以用上面的耳机示例试跑。**这次先解压示例包**，在含有 `sono-zh-feedback.png` 的目录里打开终端。

**Windows · PowerShell**

```powershell
$inputImage = (Resolve-Path ./sono-zh-feedback.png).Path
$outputFile = Join-Path $PWD ("review-" + [guid]::NewGuid() + ".json")
edithere-cli annotate $inputImage --output $outputFile
```

**macOS · Linux**

```sh
edithere-cli annotate "$PWD/sono-zh-feedback.png" --output "$(mktemp -d)/review.json"
```

`annotate` 会等待用户提交，`open` 仅打开素材。读取反馈时请保留配套原图。位置和尺寸以图像像素为单位，映射到页面时要考虑缩放比例。

[AI 与命令行](docs/AGENT-CLI.md) · [配套技能](skills/edithere/SKILL.md) · [反馈字段](docs/FEEDBACK.md) · [图片](schema/feedback-minimal-v4.schema.json) / [组图](schema/image-set-feedback-v1.schema.json) / [视频](schema/video-feedback-v1.schema.json) Schema

</details>

## 常见问题

<details>
<summary><b>图片会上传吗？「AI 解析」有什么用？</b></summary>

截图、选块、OCR 和批注都在本机完成。把反馈交给外部 AI 后，数据由该工具处理。桌面版会联网检查更新，可在设置中关闭启动检查。

如果对方只接收文字，可在桌面版「设置 → 实验室」开启 [AI 解析](docs/AI-INSTRUCTIONS.md)。它默认关闭，点击「开始解析」后才会把本次图文发给你配置的模型服务，使用你的 API 额度。生成的修改清单可以编辑、复制或保存。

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

## 支持与致谢

<a id="作者的话"></a>

我是印迹，学生个人开发者。

Vibe Coding 时 AI 像一台许愿机，一句话就能变出能跑的界面。可一旦要改细节，想法很清楚，表达起来却很困难。于是我想，能不能把需求直接标在图上——哪一块、多大、往哪挪，让想法先被看见，再被实现。EditHere 就是这个想法的产物。

如果 EditHere 帮到了你，欢迎在 [GitHub](https://github.com/Inginnng/EditHere) 点一颗 Star，或[告诉我哪里还不好用](https://github.com/Inginnng/EditHere/issues)。想赞助项目开发，可以[邮件联系我](mailto:inginnng@163.com?subject=EditHere%20Sponsorship)。

<p align="center">
  <a href="https://linux.do/"><img src="assets/readme/thanks/linux-do.png" width="72" alt="LINUX DO"></a>
  &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="assets/readme/thanks/hellogithub.png" width="72" alt="HelloGitHub"></a>
</p>

感谢 [LINUX DO](https://linux.do/) 社区的试用与建议，感谢 [HelloGitHub](https://hellogithub.com/repository/Inginnng/EditHere) 将 EditHere 收录进[第 127 期月刊](https://hellogithub.com/periodical/volume/127)。也谢谢每一位提交反馈、贡献代码和分享项目的朋友。

## 许可与商业合作

EditHere 采用 [PolyForm Noncommercial 1.0.0](LICENSE) 源码可用许可。非商业使用、修改和分发须遵守[许可条款](LICENSING.md)并保留相应声明。**商业用途需另行取得作者书面授权**，详见[商业授权与合作](COMMERCIAL-LICENSE.md)，联系 <inginnng@163.com>。

[商标与品牌政策](TRADEMARK-POLICY.md) · [第三方声明](packaging/THIRD-PARTY-NOTICES.md)

## Star History

<p align="center">
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date&amp;theme=dark">
      <img src="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date" width="820" alt="EditHere · GitHub Star History">
    </picture>
  </a>
</p>
