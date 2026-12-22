<p align="center">
  <img src="assets/icons/edithere-256.png" width="132" alt="EditHere app icon"><br>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/edithere-wordmark-light.svg">
    <img src="assets/brand/edithere-wordmark.svg" width="268" alt="EditHere">
  </picture>
</p>

<p align="center">
  <b>Show your AI exactly what to change.</b><br>
  Mark up screenshots and video locally. Box a button, move a card or mark a frame.<br>
  Codex or Claude Code can apply your notes to the code and show you the result.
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
  <a href="#features"><b>Demos</b></a> ·
  <a href="#quick-start">Start</a> ·
  <a href="#download-and-install">Download</a> ·
  <a href="#set-up-with-ai">AI</a> ·
  <a href="#support-and-credits">Support</a> ·
  <a href="README.md">中文</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (prefers-color-scheme: dark)" srcset="assets/readme/cover-en-dark.webp">
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/cover-en-light.webp">
    <img src="assets/readme/walkthrough-en.webp" width="1200" alt="Draw a box around Shop now, ask for the orange of the headphones, submit the note and review the orange button on the updated page.">
  </picture>
  <br><sub>Web Agent · Select → Annotate → Submit → Review</sub>
</p>

## Features

### Point to several changes on one screen

On a product page, you might want a different headline, an orange button and one fewer color option. **Each note has a number that matches a marker on the image.** Your agent receives the original image and the location of each change.

- **Point** to an icon or a line of text. Draw a **box** around a larger area.
- **Smart Select** highlights a region as you hover. Scroll to switch from a button to the card around it.
- Use a **global note** for a request like “Give this page more breathing room.” To replace a photo, drop in the new image, then position, resize or rotate it.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-en-dark.webp">
    <img src="assets/readme/result-en-light.webp" width="1200" alt="The three changes on the product page. The headline reads Hear every detail, the button is orange and the color picker is gone.">
  </picture>
  <br><sub><a href="assets/readme/cover-en-light.webp">See the three markers on the original</a> · <a href="assets/readme/annotate-en.gif">Watch point and box annotations</a></sub>
</p>

### Drag a layout into place with Explode

Want **Export** next to the heading? Turn on **Explode**, select the button and drag it into place. Drag an edge to resize it, or hold <kbd>Ctrl</kbd> / <kbd>⌘</kbd> and click to move several components together.

![Select the Export button in a dashboard, drag it next to Overview and see an arrow linking the original and new positions.](assets/readme/layout-en.webp)

The example above moves the button **513 pixels left** without a written note. EditHere records its original bounds and destination. Your agent uses that information to update the layout in code. The gap left by the move is part of the screenshot preview.

To select a smaller detail, press <kbd>R</kbd> and draw a box inside an existing selection. Press <kbd>Delete</kbd> to remove the selection and restore its position while keeping your text. [Watch a move and resize](assets/readme/explode-en.gif)

### Review several pages together

Put the home page, product details and shopping bag in one image set. Ask for a larger photo on the product page, then leave a **group note** asking for orange purchase buttons throughout the site.

![Switch pages, add individual and group notes, submit them together and review the revised screens in place.](assets/readme/image-set-zh.gif)

An [image set](docs/PROJECT-REVIEW.en.md) holds **up to 64 pages**. Feedback lists every page and includes screenshots only for those with notes or layout changes. The agent can replace just the screens it changed, keeping the others in their original order.

### Mark the exact video frame

A tooltip appears too soon in a game, or a subtitle covers a face. Pause, draw a box and leave a note. Resume playback to mark another moment. Click a timeline marker to jump back to it.

<p align="center">
  <img src="assets/readme/video-en.gif" width="760" alt="Pause a gameplay video at different times, add notes and revisit each marker on the timeline.">
</p>

Feedback includes the **timestamp, frame and location** of each change. Only frames with notes or layout changes are included. The person or agent receiving your feedback makes the actual edits.

### Capture and compare on the desktop

Press <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd> to take a screenshot. On macOS, use <kbd>Option</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd>. Annotate the selection immediately or pin it next to the page you’re working on.

<p align="center">
  <img src="assets/readme/capture-en.gif" width="760" alt="Select a region, style the screenshot and pin it over another window.">
</p>

| Tool | What you can do |
| --- | --- |
| [Scrolling capture](assets/readme/scrolling-en.gif) | Select a region and scroll to stitch a long page into one image for review. |
| [Local OCR](assets/readme/ocr-en.gif) | Extract text from a screenshot, locate it on the image and copy a line or the whole passage. |
| Color picker | Press <kbd>C</kbd> during capture to copy the color under your pointer. |
| Pinned images | Keep a reference visible above other windows. Zoom, rotate or lower its opacity to compare details. |

### Turn visual feedback into text with AI Analysis

If your next tool accepts only text, the desktop app can turn screenshots, notes and layout changes into a checklist. Review and edit it, then copy the result or save a TXT or Markdown file.

![Review, edit and copy a checklist in AI Analysis. The demo uses a recorded response.](assets/readme/ai-interpretation-zh.gif)

<sub>Some recordings use the Chinese interface or an earlier desktop version. This demo replays a sample response locally. Optional [AI Analysis](docs/AI-INSTRUCTIONS.en.md) requires a provider in Settings → Labs. Starting an analysis sends your current images and notes to that provider and uses your API credits.</sub>

## Quick start

<a id="try-it-in-your-project"></a>

### Start a review with your coding agent

On Windows or macOS, open your project in Codex or Claude Code and paste this prompt. The agent needs to run the project, take screenshots and edit source files. On Linux, see the [AppImage and CLI guide](docs/LINUX.en.md).

```text
Follow https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.en.md
to set up EditHere and the edithere skill. Reuse any existing installation.
Verify the CLI and skill, run this project and take a screenshot of its home page.
Open the screenshot in EditHere and wait for me to submit my notes.
Apply the changes, test them and show me a fresh screenshot for review.
```

Mark what you want changed and click **Finish and return to AI**. In the Web Agent browser session shown above, click **反馈** (Submit feedback), then return to the chat and say “Continue.” [Watch a desktop review](assets/readme/hero-en.gif)

### Capture or import your own material

1. Take a screenshot in the [desktop app](#download-and-install) or drop in your own image or video. You can also extract the [offline web app](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip) and open `EditHere.html` in your browser.
2. Press <kbd>R</kbd> to draw a box, type a note and save it. To show a layout change, enable Explode and drag the component.
3. On desktop, copy the annotated image into a chat. In the offline editor, click **导出反馈** (Export feedback), leave **原图嵌入 JSON** (Embed image) unchecked, then click **复制 JSON 与图片** (Copy JSON and image). Extract the downloaded ZIP and send both the original image and the JSON to your agent.

**Capture, annotation and export run locally without a model API key.** You choose who receives the exported files.

## Download and install

<a id="desktop-and-web-editions"></a>

| Platform | Get the latest release |
| --- | --- |
| **Windows x64** | [Installer](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe) or [portable ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64.zip). Extract the ZIP in full before opening `EditHere.exe`. |
| **macOS 14+** | [Universal DMG](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg) · Preview for Apple Silicon and Intel. |
| **Linux x86_64** | [AppImage](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage) · Preview. Make it executable and run it. |
| **Offline web** | [Web ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip). Extract and open `EditHere.html`. No installation or server required. |

[All releases](https://github.com/Inginnng/EditHere/releases) · [SHA-256 checksums](https://github.com/Inginnng/EditHere/releases/latest/download/SHA256SUMS.txt) · [Web guide](web/README.en.md) · [Platforms and packages](docs/DISTRIBUTION.en.md)

<details>
<summary><b>Permissions, upgrades and system warnings</b></summary>

- **Windows** targets Windows 10 version 1809 or later. The installer runs per user. If you add EditHere to PATH, restart your terminal and AI tool. In-app updates verify a project signature and SHA-256. Windows may still show an unknown publisher warning. Versions 0.12.7 and earlier need [one manual upgrade](docs/SECURITY.md).
- **macOS** preview builds have not been notarized. Drag the app to Applications. Screen capture requires Screen Recording permission. Reading system control bounds requires Accessibility. You can import existing images without either permission.
- The **Linux** preview targets Ubuntu 24.04. Capture and automatic scrolling depend on X11 or Wayland. Local OCR uses Tesseract. See the [Linux guide](docs/LINUX.en.md).

</details>

<p align="center"><sub>
  <a href="CHANGELOG.md">Changelog</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</sub></p>

## Set up with AI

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

## FAQ

<details>
<summary><b>What leaves my device? When would I use AI Analysis?</b></summary>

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

## Community and contributions

[Report an issue](https://github.com/Inginnng/EditHere/issues) · [Build and development](docs/DEVELOPMENT.en.md) · [Contributing](CONTRIBUTING.md) · [Contributor agreement](CLA.md) · [Changelog in Chinese](CHANGELOG.md)

Please include your OS, EditHere version, steps to reproduce and an example you can share publicly. You can also join feedback group **1018416966** on QQ and mention GitHub.

## Support and credits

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

## License and commercial use

EditHere is source-available under [PolyForm Noncommercial 1.0.0](LICENSE). Follow the [license terms](LICENSING.md) and retain the required notices for noncommercial use, modification and distribution. **Commercial use requires separate written permission from the author.** See [commercial licensing](COMMERCIAL-LICENSE.md) or email <inginnng@163.com>.

[Trademark policy](TRADEMARK-POLICY.md) · [Third-party notices](packaging/THIRD-PARTY-NOTICES.md)

## Star History

<p align="center">
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date&amp;theme=dark">
      <img src="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date" width="820" alt="EditHere · GitHub Star History">
    </picture>
  </a>
</p>
