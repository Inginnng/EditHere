<p align="center">
  <img src="assets/icons/edithere-256.png" width="132" alt="EditHere app icon"><br>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/edithere-wordmark-light.svg">
    <img src="assets/brand/edithere-wordmark.svg" width="268" alt="EditHere">
  </picture>
</p>

<p align="center">
  <b>Stop writing paragraphs to fix UI with AI — show it directly.</b><br>
  Mark up screenshots and video frames locally in native C++. Box a button, drag a card into place, or pin a frame.<br>
  Claude Code, Codex, Cursor, and other MCP agents apply your visual diffs to code and return a fresh screenshot for review.
</p>

<p align="center">
  <a href="#awards"><img src="assets/readme/awards/honor-intel-en.svg" width="326" alt="HONOR × Intel AI Innovation Challenge · First Place, R&amp;D Track"></a>
  <a href="#awards"><img src="assets/readme/awards/openatom-en.svg" width="326" alt="4th OpenAtom Competition · Software Innovation Award"></a>
</p>

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/stargazers"><img src="https://img.shields.io/github/stars/Inginnng/EditHere?style=flat&amp;label=Stars&amp;labelColor=253553&amp;color=eca641&amp;logo=github&amp;logoColor=white" alt="GitHub Stars"></a>
  <a href="https://github.com/Inginnng/EditHere/releases"><img src="https://img.shields.io/github/downloads/Inginnng/EditHere/total?label=Downloads&amp;labelColor=253553&amp;color=3674ed" alt="Total downloads"></a>
  <a href="https://github.com/Inginnng/EditHere/releases/latest"><img src="https://img.shields.io/github/v/release/Inginnng/EditHere?label=Release&amp;labelColor=253553&amp;color=3674ed" alt="Latest release"></a>
  <a href="#download-and-install"><img src="https://img.shields.io/badge/Windows%20%C2%B7%20macOS%20%C2%B7%20Linux%20%C2%B7%20Web-253553" alt="Windows · macOS · Linux · Web"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/PolyForm%20Noncommercial%201.0.0-253553" alt="PolyForm Noncommercial 1.0.0"></a>
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="https://abroad.hellogithub.com/v1/widgets/recommend.svg?rid=92e309a8378848d5823f34e72c86a498&amp;claim_uid=PpE4IYUeqyvVRBC" width="100" alt="Featured on HelloGitHub"></a>
</p>

<p align="center">
  <a href="https://inginnng.github.io/EditHere/en/"><b>Try it online</b></a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="#features">Demos</a> ·
  <a href="#download-and-install">Download</a> ·
  <a href="#set-up-with-ai">AI &amp; MCP</a> ·
  <a href="#support-and-credits">Support</a> ·
  <a href="README.zh-CN.md">简体中文</a>
</p>

<details id="platform-notes">
  <summary align="center"><sub>
    <b>Platform notes</b> &nbsp;·&nbsp;
    <a href="CHANGELOG.md">Changelog</a> &nbsp;·&nbsp;
    <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
    <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
    <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
  </sub></summary>

**Permissions, upgrades and system warnings**

- **Windows** targets Windows 10 version 1809 or later. The installer runs per user. If you add EditHere to PATH, restart your terminal and AI tool. In-app updates verify a project signature and SHA-256. Windows may still show an unknown publisher warning. Versions 0.12.7 and earlier need [one manual upgrade](docs/SECURITY.md).
- **macOS** preview builds have not been notarized. Drag the app to Applications. Screen capture requires Screen Recording permission. Reading system control bounds requires Accessibility. You can import existing images without either permission.
- The **Linux** preview targets Ubuntu 24.04. Capture and automatic scrolling depend on X11 or Wayland. Local OCR uses Tesseract. See the [Linux guide](docs/LINUX.en.md).

</details>

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/walkthrough-en-still.webp">
    <img src="assets/readme/walkthrough-en.webp" width="1200" alt="Draw a box around Shop now, ask for the orange of the headphones, submit the note and review the orange button on the updated page.">
  </picture>
  <br><sub>Web Agent · Select → Annotate → Submit → Review<br>
  The web demos show English translations of the editor’s Chinese controls.</sub>
</p>

| Explaining UI edits in text | Showing AI with EditHere |
| --- | --- |
| *"Move Export next to Overview, enlarge the hero photo ~30%, and fix the title timing around 1.6s."* | **Box, drag, or pin a video frame.** Drag UI elements directly in **Explode** mode instead of describing coordinates in words. |
| AI guesses which element you meant and breaks surrounding layout. | AI gets your **annotated image + structured JSON** (element bounds, pixel deltas, resize ratios, and exact timestamps). |
| Six back-and-forth prompt rounds to tweak spacing across screens. | Review **up to 64 pages** in one pass; AI replaces only changed screenshots so you can re-verify in place. |

## <img src="assets/readme/marks/start.svg" width="37" align="absmiddle" alt="">Quick start

<a id="try-it-in-your-project"></a>

### Start a review with your coding agent

On Windows or macOS, open your project in **Claude Code**, **Codex**, or **Cursor** and paste this single prompt. The agent needs permission to run the project, take screenshots and edit source files. On Linux, see the [AppImage and CLI guide](docs/LINUX.en.md).

```text
Follow https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.en.md
to set up EditHere and the edithere skill. Reuse any existing installation.
Verify the CLI and skill, run this project and take a screenshot of its home page.
Open the screenshot in EditHere and wait for me to submit my notes.
Apply the changes, test them and show me a fresh screenshot for review.
```

Mark what you want changed and click **Finish and return to AI** on desktop. In Web Agent, click **Submit feedback** (反馈), then return to the chat and say “Continue.”

<details>
<summary><b>Watch a desktop review</b></summary>

<sub>This demo uses the desktop workspace with a simulated agent session and a prepared revision.</sub>

<img src="assets/readme/hero-en.webp" width="1200" alt="Box the button in the desktop workspace, submit the note to the agent and review the orange button.">

</details>

### Capture or import your own material

1. Drop an image or video into the [web editor](https://inginnng.github.io/EditHere/editor/). Files stay on your device. The editor controls are in Chinese. You can also take a screenshot in the [desktop app](https://github.com/Inginnng/EditHere/releases/latest) or extract the [offline web app](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip) and open `EditHere.html` in your browser.
2. Press <kbd>R</kbd> to draw a box, type a note and save it. To show a layout change, enable **Explode** and drag the component.
3. On desktop, copy the annotated image into a chat. In the offline editor, click **导出反馈** (Export feedback), leave **原图嵌入 JSON** (Embed image) unchecked, then click **复制 JSON 与图片** (Copy JSON and image). Extract the downloaded ZIP and send both the original image and the JSON to your agent.

**Capture, annotation and export run 100% locally without a model API key or account.** You choose who receives the exported files.

## <img src="assets/readme/marks/features.svg" width="37" align="absmiddle" alt="">Features

### <img src="assets/readme/marks/01.svg" width="43" align="absmiddle" alt="">Annotate an image

Replace the headline, match the button to the orange headphones and remove the color picker. **Each number on the image matches a note** in the panel on the right.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (prefers-color-scheme: dark)" srcset="assets/readme/cover-en-dark.webp">
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/cover-en-light.webp">
    <img src="assets/readme/annotate-en.webp" width="1200" alt="Draw boxes around the headline and button, then place a pin on the color picker. The three notes appear in the sidebar.">
  </picture>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-en-dark.webp">
    <img src="assets/readme/result-en-light.webp" width="1200" alt="The marked original and the revised product page. The headline now reads Hear every detail, the button is orange and the color picker is gone.">
  </picture>
</p>

Use a **point** for an icon or a word and a **box** for a larger area. With **Smart Select**, hover to preview a region and scroll to switch from a button to the card around it.

Leave a **global note** for a request like “Give the whole page more breathing room.” To replace a photo, drop in the new image, then position, resize or rotate it.

### <img src="assets/readme/marks/02.svg" width="43" align="absmiddle" alt="">Rearrange with Explode

Want **Export** next to **Overview**? Turn on **Explode** (大爆炸), choose **Cut** (框组件), draw a box around the button and drag it beside the heading.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/layout-en-still.webp">
    <img src="assets/readme/layout-en.webp" width="1200" alt="Move Export next to Overview. An arrow connects its old and new positions.">
  </picture>
</p>

No typing was needed. EditHere recorded the original bounds and a move of **513 pixels to the left**. Your agent can use both to update the code. The gap at the original position appears only in the screenshot preview.

<details>
<summary><b>Move, resize and refine a selection</b></summary>

Drag an edge to resize. Hold <kbd>Ctrl</kbd> / <kbd>⌘</kbd> and click to move multiple items together. Press <kbd>R</kbd> to draw a smaller box inside a selection. Press <kbd>Delete</kbd> to clear the selection and restore its position while keeping your notes.

<img src="assets/readme/explode-en.webp" width="1200" alt="Move Export, enlarge it by dragging a handle, then check the position and size in the layout panel.">

</details>

### <img src="assets/readme/marks/03.svg" width="43" align="absmiddle" alt="">Review a set of pages

Put the homepage, product details and shopping bag in one image set. On the product page, turn on **Explode** and use **Cut** to select the photo. Hold <kbd>Shift</kbd> and drag a corner outward to scale it to **133%** while keeping its proportions.

The resize applies only to the product page. To make the purchase buttons orange on all three pages, add one **group note**.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/image-set-en-still.webp">
    <img src="assets/readme/image-set-en.webp" width="1200" alt="Use Explode to select the headphone photo and Shift-drag opposite corners to enlarge it. Add a group note from the shopping bag, then submit and review the larger photo and orange buttons.">
  </picture>
</p>

An [image set](docs/PROJECT-REVIEW.en.md) holds **up to 64 pages**. Feedback lists every page and includes screenshots only for those with notes or layout changes. Your agent can replace just the screens it changed and keep the original order.

### <img src="assets/readme/marks/04.svg" width="43" align="absmiddle" alt="">Mark a video frame

Pause at **1.6 seconds**, box the title and ask for a half-second delay. At **4.4 seconds**, turn on **Explode**, select the caption with **Cut** and drag it **90 pixels up**.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/video-en-still.webp">
    <img src="assets/readme/video-en.webp" width="1200" alt="Annotate the title at 1.6 seconds, use Explode to drag the caption up 90 pixels at 4.4 seconds, then click the first marker to return to the title.">
  </picture>
</p>

Click either marker below the timeline to return to that frame. EditHere includes only frames with notes or layout changes, along with **timestamps, screenshots and coordinates**. Dragging the caption leaves the source video intact. The person or agent receiving the feedback makes the edits.

### <img src="assets/readme/marks/05.svg" width="43" align="absmiddle" alt="">Capture and compare

Press <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd> to take a screenshot. On macOS, use <kbd>Option</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd>. Annotate the selection or pin it beside the page you’re working on.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/capture-en-still.webp">
    <img src="assets/readme/capture-en.webp" width="1200" alt="Select the product photo, adjust the corners and shadow, then pin and move the screenshot.">
  </picture>
</p>

| Tool | What you can do |
| --- | --- |
| Scrolling capture | Select a region and scroll to stitch a long page into a single image for review. |
| Local OCR | Extract text from a screenshot, locate it on the image and copy one line or all of it. |
| Color picker | Press <kbd>C</kbd> during capture to copy the color under the pointer. |
| Pinned images | Zoom, rotate or lower the opacity of a reference to compare details. |

<details>
<summary><b>Watch a scrolling capture</b></summary>

<img src="assets/readme/scrolling-en.webp" width="1200" alt="Select the specification page, scroll to build a preview and open the stitched screenshot.">

</details>

<details>
<summary><b>Watch local OCR</b></summary>

<img src="assets/readme/ocr-en.webp" width="1200" alt="Select the specification table, run OCR and click a line to check it against the original.">

</details>

### <img src="assets/readme/marks/06.svg" width="43" align="absmiddle" alt="">AI Analysis · Labs

**This experimental desktop feature is off by default.** If the next tool only accepts text, turn screenshots, notes and layout changes into an editable checklist. Annotation, export and **Finish and return to AI** work with Labs turned off.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/ai-interpretation-en-still.webp">
    <img src="assets/readme/ai-interpretation-en.webp" width="1200" alt="Enable AI Analysis in Settings → Labs, check the provider, run the analysis, edit the checklist and copy it. The response is a local replay.">
  </picture>
</p>

In **Settings → Labs**, enable **AI Analysis** and configure a model provider with your own API key. Open AI Analysis in the workspace, check the inputs and run it. You can edit, copy or save the checklist as text.

<sub>The demo replays a sample response locally. Running an analysis sends the selected content to your provider and uses your API credits. [Setup and data handling](docs/AI-INSTRUCTIONS.en.md)</sub>

## <img src="assets/readme/marks/download.svg" width="37" align="absmiddle" alt="">Download and install

<a id="desktop-and-web-editions"></a>

| Platform | Get the latest release |
| --- | --- |
| **Windows x64** | [Installer](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe) or [portable ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64.zip). Extract the ZIP in full before opening `EditHere.exe`. |
| **macOS 14+** | [Universal DMG](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg) · Preview for Apple Silicon and Intel. |
| **Linux x86_64** | [AppImage](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage) · Preview. Make it executable and run it. |
| **Offline web** | [Web ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip). Extract and open `EditHere.html`. No installation or server required. |

[All releases](https://github.com/Inginnng/EditHere/releases) · [SHA-256 checksums](https://github.com/Inginnng/EditHere/releases/latest/download/SHA256SUMS.txt) · [Web guide](web/README.en.md) · [Platforms and packages](docs/DISTRIBUTION.en.md)

<p align="center"><sub>
  <a href="#platform-notes">Platform notes</a> &nbsp;·&nbsp;
  <a href="CHANGELOG.md">Changelog</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</sub></p>

## <img src="assets/readme/marks/connect.svg" width="37" align="absmiddle" alt="">Set up with AI

The [desktop setup guide](docs/AI-SETUP.en.md) explains how to connect your agent to EditHere and its skill. Once configured, ask for a review in your project chat.

> Open the home page, product details and shopping bag as one image set in EditHere. Wait for me to submit, apply my notes and replace only the screenshots that changed.

<details>
<summary><b>Portable setup, Web Agent, MCP and DeepSeek Harness</b></summary>

- **Portable Windows installation** — Add this to the [quick start prompt](#start-a-review-with-your-coding-agent). “Use the fully extracted ZIP and call `edithere-cli.exe` by its absolute path. Skip the installer and leave PATH and startup settings unchanged.”
- **Desktop MCP** — Connect an installed copy of EditHere using the [desktop connector](connector/README.md). For remote projects, see [VS Code Remote SSH](docs/AGENT-CLI.en.md#vs-code-remote-ssh-remote-projects-and-local-windows-annotation).
- **Web Agent** — [Download the ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web-agent.zip) and follow the [setup guide](web/AI-SETUP.en.md). MCP Apps can embed EditHere in compatible clients with Node.js 20+. Browser mode works with Node.js 18+ and usually needs you to return to the chat and say “Continue” after submitting.
- **DeepSeek Harness** — [Download the DSH package](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-dsh.zip) and follow the [DSH guide](dsh/README.md) for its local image-set service, CLI and skill.

</details>

<details>
<summary><b>How do I collect feedback from the command line?</b></summary>

Save your screenshot as `home.png` and open a terminal in the same folder. These commands assume `edithere-cli` is on PATH.

**Windows · PowerShell**

```powershell
$inputImage = (Resolve-Path ./home.png).Path
$outputFile = Join-Path $PWD ("review-" + [guid]::NewGuid() + ".json")
edithere-cli annotate $inputImage --output $outputFile
```

**macOS · Linux**

```sh
edithere-cli annotate "$PWD/home.png" --output "$PWD/review-$(date +%s).json"
```

`annotate` waits for the user to submit. `open` only opens the input. Keep the companion image with the feedback JSON. Coordinates are in image pixels, so account for scaling when mapping them to the page.

[CLI guide](docs/AGENT-CLI.en.md) · [Agent skill](skills/edithere/SKILL.md) · [Feedback format](docs/FEEDBACK.md) · [Image](schema/feedback-minimal-v4.schema.json) / [image set](schema/image-set-feedback-v1.schema.json) / [video](schema/video-feedback-v1.schema.json) schemas

</details>

## <img src="assets/readme/marks/faq.svg" width="37" align="absmiddle" alt="">FAQ

<details>
<summary><b>What leaves my device? Do I need AI Analysis in Labs?</b></summary>

Capture, region detection, OCR and annotation run locally. When you share feedback with an external AI tool, that tool handles the data. The desktop app checks for updates online. You can disable startup checks in settings.

For a text-only handoff, enable [AI Analysis](docs/AI-INSTRUCTIONS.en.md) in **Settings → Labs**. It is off by default. Starting an analysis sends the current images and notes to your chosen provider using your own API credits. You can edit, copy or save the resulting checklist.

</details>

<details>
<summary><b>Why is “Finish and return to AI” disabled?</b></summary>

The button is available while an agent is waiting for feedback. If you opened the image yourself or the session has ended, use the export menu to copy the annotated image or share the JSON with the original.

</details>

<details>
<summary><b>Can I come back to a project later?</b></summary>

Yes. Desktop projects use `.edithere` and web projects use `.edithere-web.json`. These are separate formats. Image sets keep all their pages. Video projects keep frames with notes or layout changes. Playback requires the source video, which you can relink if it moves.

</details>

## <img src="assets/readme/marks/awards.svg" width="37" align="absmiddle" alt="">Awards

**2026 HONOR × Intel AI Innovation Challenge**\
[**First Place, R&D Track**](https://finance.sina.com.cn/roll/2026-12-18/doc-inkephrn3139134.shtml)

**4th OpenAtom Competition · 2026 Open Source Industry Solutions Challenge**\
[**Software Innovation Award**](https://www.oschina.net/oa2026/winners#special-software) · *A Visual Feedback and Iteration Tool for AI-Generated Content*

## <img src="assets/readme/marks/community.svg" width="37" align="absmiddle" alt="">Community and contributions

[Report an issue](https://github.com/Inginnng/EditHere/issues) · [Build and development](docs/DEVELOPMENT.en.md) · [Contributing](CONTRIBUTING.md) · [Contributor agreement](CLA.md) · [Changelog in Chinese](CHANGELOG.md)

Please include your OS, EditHere version, steps to reproduce and an example you can share publicly. You can also join feedback group **1018416966** on QQ and mention GitHub.

## <img src="assets/readme/marks/thanks.svg" width="37" align="absmiddle" alt="">Support and credits

<a id="a-note-from-the-author"></a>

I'm Yinji, a student developer.

I started building EditHere because I could get a working interface from one sentence, then spend a whole paragraph trying to describe where a button should go. I wanted to point at the part I meant, show how big it should be and move it into place. That's how EditHere began.

If EditHere helps you, a star on [GitHub](https://github.com/Inginnng/EditHere) means a lot to me. You can also [share feedback](https://github.com/Inginnng/EditHere/issues) or [email me about sponsoring development](mailto:inginnng@163.com?subject=EditHere%20Sponsorship).

<p align="center">
  <a href="https://linux.do/"><img src="assets/readme/thanks/linux-do.png" width="72" alt="LINUX DO"></a>
  &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="assets/readme/thanks/hellogithub.png" width="72" alt="HelloGitHub"></a>
</p>

Thanks to [LINUX DO](https://linux.do/) for testing and feedback, to [HelloGitHub](https://hellogithub.com/repository/Inginnng/EditHere) for featuring EditHere in [issue 127](https://hellogithub.com/periodical/volume/127), and to everyone who has reported issues, contributed code or shared the project.

## <img src="assets/readme/marks/license.svg" width="37" align="absmiddle" alt="">License and commercial use

EditHere is source-available under [PolyForm Noncommercial 1.0.0](LICENSE). Follow the [license terms](LICENSING.md) and retain the required notices for noncommercial use, modification and distribution. **Commercial use requires separate written permission from the author.** See [commercial licensing](COMMERCIAL-LICENSE.md) or email <inginnng@163.com>.

[Trademark policy](TRADEMARK-POLICY.md) · [Third-party notices](packaging/THIRD-PARTY-NOTICES.md)

## <img src="assets/readme/marks/history.svg" width="37" align="absmiddle" alt="">Star History

<p align="center">
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date&amp;theme=dark">
      <img src="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date" width="820" alt="EditHere · GitHub Star History">
    </picture>
  </a>
</p>
