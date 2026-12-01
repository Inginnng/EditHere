
const assert = require('node:assert/strict');
const { readFile } = require('node:fs/promises');
const { createServer } = require('node:http');
const path = require('node:path');
const test = require('node:test');
const { chromium } = require(process.env.EDITHERE_PLAYWRIGHT_MODULE || 'playwright-core');

const dist = path.resolve(__dirname, '../dist');
const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml' };

test('B2 workbench imports images, shares export choices, and keeps its loupe clear', async (t) => {
  const server = createServer(async (req, res) => {
    const url = new URL(req.url, 'http://localhost');
    const file = path.join(dist, url.pathname === '/' ? 'index.html' : url.pathname);
    try {
      res.writeHead(200, { 'content-type': types[path.extname(file)] ?? 'application/octet-stream' });
      res.end(await readFile(file));
    } catch {
      res.end();
    }
  });
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  t.after(() => server.close());
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const url = 'http://127.0.0.1:' + server.address().port;

  await t.test('a fresh workbench follows the system theme and display language', async (t) => {
    const fresh = await browser.newPage({ locale: 'zh-TW', colorScheme: 'dark' });
    t.after(() => fresh.close());
    fresh.setDefaultTimeout(8000);
    await fresh.goto(url);
    await fresh.locator('html[lang="zh-TW"][data-theme="dark"]').waitFor();
    await fresh.getByRole('button', { name: '設定與關於', exact: true }).click();
    const theme = fresh.locator('.segmented-control[aria-label="應用程式主題"]');
    const language = fresh.locator('.settings-row').filter({ hasText: '介面語言（Language）' });
    await theme.locator('button.selected').getByText('跟隨系統', { exact: true }).waitFor();
    await language.getByRole('button', { name: '跟隨系統', exact: true }).waitFor();
    await fresh.emulateMedia({ colorScheme: 'light' });
    await fresh.locator('html[data-theme="light"]').waitFor();

    await theme.getByRole('button', { name: '深色', exact: true }).click();
    await fresh.locator('html[data-theme="dark"]').waitFor();
    await fresh.reload();
    await fresh.locator('html[data-theme="dark"]').waitFor();
    await fresh.getByRole('button', { name: '設定與關於', exact: true }).click();
    assert.equal(await theme.locator('button.selected').textContent(), '深色');
  });

  const page = await browser.newPage({ viewport: { width: 1400, height: 900 } });
  page.setDefaultTimeout(8000);
  const errors = [];
  page.on('pageerror', (err) => errors.push(err.message));
  await page.addInitScript(() => {
    const events = new EventTarget();
    const source = document.createElement('canvas');
    source.width = 960;
    source.height = 480;
    const ctx = source.getContext('2d');
    ctx.fillStyle = '#d79644';
    ctx.fillRect(0, 0, source.width, source.height);
    const imageUrl = source.toDataURL();
    const firstPage = { id: 'one', name: 'Fixture', routeHint: 'fixture.png',
      imageUrl, width: 960, height: 480, blocks: [], annotations: [] };
    const pages = [firstPage];
    const messages = [];
    let activePageId = firstPage.id;
    let providerId = 'openai';
    let systemPrompt = '';
    const providers = ['openai', 'claude'].map((id) => ({
      id, presetId: id, name: id, model: 'fixture-' + id, saved: true, endpoint: 'https://example.invalid',
      protocol: 'responses', key: '', keyPreview: 'configured', region: 'cn', timeout: '90', note: '',
    }));
    const publishPages = () => queueMicrotask(() => send({ type: 'event', event: 'session.state',
      data: { pages, activePageId, workspaceGeneration: 1, hasDesktopPages: true } }));
    const send = (data) => events.dispatchEvent(new MessageEvent('message', { data }));
    Object.assign(window, { testMessages: messages, fixtureImage: imageUrl, testPages: pages });
    window.chrome ??= {};
    window.chrome.webview = {
      addEventListener: (...args) => events.addEventListener(...args),
      removeEventListener: (...args) => events.removeEventListener(...args),
      postMessage: ({ id, method, params }) => {
        messages.push({ method, params });
        const preferences = () => ({
          language: 'en',
          workspaceExportAction: localStorage.getItem('test-default') || 'annotated',
        });
        const reply = (data) => queueMicrotask(() => send({ type: 'rpcResult', id, ok: true, data }));
        const imageCall = method === 'image.import' || method === 'clipboard.pasteImage';
        const behavior = imageCall && window.testImageResponses?.shift();
        const addPage = (name) => {
          const imported = { ...firstPage, id: name, name };
          pages.push(imported);
          activePageId = imported.id;
          publishPages();
        };
        if (behavior?.code || behavior?.error) {
          queueMicrotask(() => send({ type: 'rpcResult', id, ok: false,
            error: behavior.error ?? 'Original decoder rejected image', errorCode: behavior.code }));
          return;
        }
        if (behavior?.transport) throw new Error("Transport failed");
        if (behavior?.timeout) {
          window.testLateImport = () => { addPage(params.name); reply({}); };
          return;
        }
        if (behavior?.pasted) {
          addPage('Native clipboard');
          reply({ pasted: true });
          return;
        }
        switch (method) {
          case 'bridge.handshake':
            reply({ pages, activePageId: firstPage.id, workspaceGeneration: 1, preferences: preferences(), hasDesktopPages: true });
            break;
          case 'ai.getState':
            reply({ defaultProviderId: providerId, defaultSystemPrompt: 'Default prompt', systemPrompt, providers });
            break;
          case 'ai.saveProviders':
            providerId = params.defaultProviderId ?? providerId;
            systemPrompt = params.systemPrompt ?? systemPrompt;
            reply({ defaultProviderId: providerId, defaultSystemPrompt: 'Default prompt', systemPrompt, providers });
            break;
          case 'ai.analyze':
            reply({ text: 'Fixture output' });
            break;
          case 'settings.save':
            localStorage.setItem('test-default', params.workspaceExportAction);
            reply(preferences());
            break;
          case 'image.import': {
            const name = params.name.replace(/\.png$/, '');
            addPage(name);
            reply({});
            break;
          }
          case 'page.rename':
            pages.find((item) => item.id === params.pageId).name = params.name;
            reply({});
            publishPages();
            break;
          case 'page.move': {
            const index = pages.findIndex((item) => item.id === params.pageId);
            const [item] = pages.splice(index, 1);
            pages.splice(index + params.offset, 0, item);
            reply({});
            publishPages();
            break;
          }
          case 'clipboard.pasteImage':
            reply({ pasted: false });
            break;
          case 'clipboard.copyFeedbackBundle':
            reply({ files: 2 });
            break;
          default:
            reply({});
        }
      },
    };
  });

  await page.goto(url);
  const dockExport = page.locator('.workspace-export').filter({ has: page.locator('.copy-cta') });
  const inspectorExport = page.locator('.inspector-footer .workspace-export');
  await dockExport.getByRole('button', { name: 'Copy Annotated Image' }).waitFor();
  if (!(await inspectorExport.count())) await page.locator('.inspector-toggle-btn').click();
  for (const [index, area] of [dockExport, inspectorExport].entries()) {
    await area.getByRole('button', { name: 'Copy Annotated Image' }).click();
    await page.waitForFunction((count) => window.testMessages.filter(({ method, params }) =>
      method === 'clipboard.copyImage' && params.page?.id === 'one').length === count, index + 1);
  }
  assert.deepEqual(await page.evaluate(() => window.testMessages.filter(({ method }) => method.startsWith('clipboard.'))
    .map(({ method }) => method)), ['clipboard.copyImage', 'clipboard.copyImage']);
  const toast = page.locator('.toast');
  await toast.waitFor();
  assert.equal(await toast.locator(':scope > svg').count(), 0, await toast.evaluate((el) => el.outerHTML));

  await inspectorExport.locator('button').last().click();
  await page.getByRole('menuitemradio', { name: 'Copy JSON & Original Image' }).click();
  await dockExport.getByRole('button', { name: 'Copy JSON & Original Image' }).waitFor();
  await inspectorExport.getByRole('button', { name: 'Copy JSON & Original Image' }).click();
  await page.waitForFunction(() => window.testMessages.some(({ method, params }) =>
    method === 'clipboard.copyFeedbackBundle' && params.payload?.pages?.[0]?.id === 'one'));

  await page.reload();
  await dockExport.getByRole('button', { name: 'Copy JSON & Original Image' }).waitFor();
  if (!(await inspectorExport.count())) await page.locator('.inspector-toggle-btn').click();
  await inspectorExport.getByRole('button', { name: 'Copy JSON & Original Image' }).waitFor();
  await dockExport.locator('button').last().click();
  await page.getByRole('menuitemradio', { name: 'Save Project' }).click();
  await inspectorExport.getByRole('button', { name: 'Save Project' }).waitFor();
  await page.locator('.analyze-cta').click();
  await page.getByRole('heading', { name: /Revision Checklist/i }).waitFor();
  const draft = page.getByRole('textbox', { name: /revision checklist/i });
  await draft.fill('Editable draft');
  await page.getByRole('button', { name: /Analysis model/ }).click();
  await page.getByRole('button', { name: 'Back to Analysis' }).click();
  assert.equal(await draft.inputValue(), 'Editable draft');
  await page.getByRole('combobox', { name: 'Analysis provider' }).selectOption('claude');
  await page.getByRole('button', { name: 'System prompt' }).click();
  const prompt = page.getByRole('textbox', { name: 'System prompt' });
  await prompt.fill('A local prompt');
  await page.getByRole('button', { name: 'Save prompt' }).click();
  await page.getByRole('textbox', { name: 'Instructions for this run' }).fill('Prioritize layout.');
  await page.getByRole('button', { name: /Run AI analysis again/i }).click();
  await page.waitForFunction(() => window.testMessages.some(({ method, params }) =>
    method === 'ai.analyze' && params.providerId === 'claude' && params.extraInstructions === 'Prioritize layout.'));
  assert.equal(await draft.inputValue(), 'Fixture output');
  await page.locator('.brand-lockup-btn').click();
  await dockExport.getByRole('button', { name: 'Save Project' }).waitFor();

  // A real browser File goes through FileReader and the same RPC as a WebView file drop.
  await page.evaluate(async () => {
    const image = await (await fetch(window.fixtureImage)).blob();
    const transfer = new DataTransfer();
    transfer.items.add(new File([image], 'Dropped.png', { type: image.type }));
    const accepted = !document.body.dispatchEvent(new DragEvent('dragover', {
      dataTransfer: transfer, bubbles: true, cancelable: true,
    }));
    if (!accepted) throw new Error('image dragover was not accepted');
    document.body.dispatchEvent(new DragEvent('drop', { dataTransfer: transfer, bubbles: true, cancelable: true }));
  });
  await page.waitForFunction(() => window.testMessages.some(({ method, params }) =>
    method === 'image.import' && params.name === 'Dropped.png' && params.base64.startsWith('iVBOR')));
  await page.evaluate(async () => {
    const transfer = new DataTransfer();
    const image = await (await fetch(window.fixtureImage)).blob();
    transfer.items.add(new File([image], 'Pasted.png', { type: image.type }));
    document.body.dispatchEvent(new ClipboardEvent('paste', { clipboardData: transfer, bubbles: true, cancelable: true }));
    const text = document.createElement('textarea');
    document.body.append(text);
    if (!text.dispatchEvent(new ClipboardEvent('paste', { clipboardData: transfer, bubbles: true, cancelable: true })))
      throw new Error('text field paste was intercepted');
    text.remove();
  });
  await page.waitForFunction(() => window.testMessages.some(({ method, params }) =>
    method === 'image.import' && params.name === 'Pasted.png' && params.base64.startsWith('iVBOR')));

  const gallery = page.locator('.gallery-strip');
  await gallery.getByRole('button', { name: 'Actions for Dropped' }).click();
  await page.getByRole('menuitem', { name: 'Rename page' }).click();
  await page.getByRole('textbox', { name: 'Rename page' }).fill('Renamed fixture');
  await page.getByRole('button', { name: 'Save name' }).click();
  await gallery.getByRole('button', { name: 'Actions for Renamed fixture' }).click();
  await page.getByRole('menuitem', { name: 'Move earlier' }).click();
  await page.waitForFunction(() => document.querySelector('.gallery-thumb-btn')?.textContent.includes('Renamed fixture'));
  await page.keyboard.press('F11');
  await page.waitForFunction(() => window.testMessages.some(({ method }) => method === 'window.fullscreen'));

  const artboard = page.locator('.artboard');
  await artboard.locator('img').last().waitFor();
  const magnifier = page.getByRole('button', { name: 'Pixel magnifier' });
  if (!((await magnifier.getAttribute('class')) ?? '').includes('active')) await magnifier.click();
  const zoom = page.getByRole('button', { name: 'Toggle actual pixel size' });
  const fit = await artboard.boundingBox();
  await zoom.click();
  await page.waitForFunction(() => {
    const rect = document.querySelector('.artboard').getBoundingClientRect();
    return Math.abs(rect.width * devicePixelRatio - 960) < 1 &&
      Math.abs(rect.height * devicePixelRatio - 480) < 1;
  });
  assert.equal((await zoom.textContent()).trim(), '100%');
  await zoom.click();
  await page.waitForFunction((width) =>
    Math.abs(document.querySelector('.artboard').getBoundingClientRect().width - width) < 1, fit.width);
  const bounds = await artboard.boundingBox();
  await page.mouse.move(bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  const loupe = page.locator('body > .pixel-loupe');
  await loupe.waitFor();
  assert.equal(await loupe.evaluate((el) => getComputedStyle(el).pointerEvents), 'none');
  const panel = await loupe.boundingBox();
  assert.ok(panel.x >= bounds.x + bounds.width || panel.x + panel.width <= bounds.x ||
    panel.y >= bounds.y + bounds.height || panel.y + panel.height <= bounds.y);
  await page.mouse.move(1, 1);
  await loupe.waitFor({ state: 'hidden' });

  await t.test('rectangle selection switches between its number and usable resize handles', async () => {
    await magnifier.click();
    await page.getByRole('button', { name: 'Collapse Annotation Panel' }).click();
    await page.getByRole('button', { name: 'Box Annotation', exact: true }).click();
    const drag = async (x, y, endX, endY) => {
      await page.mouse.move(x, y);
      await page.mouse.down();
      await page.mouse.move(endX, endY, { steps: 4 });
      await page.mouse.up();
    };
    const image = await artboard.boundingBox();
    await drag(image.x + 110, image.y + 105, image.x + 260, image.y + 200);
    const rect = artboard.locator('.box-annotation-rect').first();
    const badge = rect.locator('.corner-badge');
    const editor = rect.locator('.inline-note-popover textarea');
    await editor.fill('Keep this feedback');
    await editor.press('Enter');
    await drag(image.x + 12, image.y + image.height - 35, image.x + 32, image.y + image.height - 15);
    const smallRect = artboard.locator('.box-annotation-rect').nth(1);
    await smallRect.locator('.corner-badge').waitFor();

    const boxStyle = (box) => box.evaluate(({ style }) => [style.left, style.top, style.width, style.height]);
    const initial = await boxStyle(rect);
    await page.getByRole('button', { name: 'Select and Move' }).click();
    await rect.click();
    const handles = rect.locator('.annotation-resize-handles .explode-handle');
    const nw = rect.locator('.handle-nw');
    await nw.waitFor();
    assert.equal(await handles.count(), 8);
    assert.equal(await badge.count(), 0);
    assert.equal(await smallRect.locator('.corner-badge').textContent(), '2');

    const corner = await nw.boundingBox();
    await drag(corner.x + corner.width / 2, corner.y + corner.height / 2, corner.x - 30, corner.y - 18);
    const resized = await boxStyle(rect);
    assert.ok(resized.every((value, i) => i < 2 ? parseFloat(value) < parseFloat(initial[i]) : parseFloat(value) > parseFloat(initial[i])));
    await page.getByRole('button', { name: 'Undo', exact: true }).click();
    assert.deepEqual(await boxStyle(rect), initial);
    await page.getByRole('button', { name: 'Redo', exact: true }).click();
    assert.deepEqual(await boxStyle(rect), resized);

    const right = await rect.locator('.handle-e').boundingBox();
    await page.mouse.move(right.x + right.width / 2, right.y + right.height / 2);
    await page.mouse.down();
    await page.mouse.move(right.x + 25, right.y + right.height / 2, { steps: 4 });
    assert.notDeepEqual(await boxStyle(rect), resized);
    await page.keyboard.press('Escape');
    await page.mouse.up();
    assert.deepEqual(await boxStyle(rect), resized);
    await page.keyboard.press('Escape');
    await badge.waitFor();
    assert.equal(await handles.count(), 0);
    await badge.click();
    assert.equal(await editor.inputValue(), 'Keep this feedback');
    assert.equal(await handles.count(), 0);

    await page.getByRole('button', { name: 'Zoom Out', exact: true }).click();
    await page.waitForFunction((width) =>
      Math.abs(document.querySelector('.artboard').getBoundingClientRect().width - width / 1.2) < 1, image.width);
    const zoomedImage = await artboard.boundingBox();
    await smallRect.click();
    const smallHandles = smallRect.locator('.annotation-resize-handles .explode-handle');
    await smallHandles.first().waitFor();
    assert.equal(await badge.textContent(), '1');
    assert.equal(await smallHandles.evaluateAll((elements) => elements.filter((el) => {
      const rect = el.getBoundingClientRect();
      return document.elementFromPoint(rect.x + rect.width / 2, rect.y + rect.height / 2) === el;
    }).length), 8);
    const west = await smallRect.locator('.handle-w').boundingBox();
    await drag(west.x + west.width / 2, west.y + west.height / 2, zoomedImage.x - 12, west.y + west.height / 2);
    assert.equal((await boxStyle(smallRect))[0], '0%');
    await page.mouse.click(zoomedImage.x + zoomedImage.width / 2, zoomedImage.y + zoomedImage.height / 2);
    await smallRect.locator('.corner-badge').waitFor();
    assert.equal(await smallHandles.count(), 0);
  });
  await t.test('image fallback limits, resources, and native paste ordering', async (t) => {
    const unsupported = { code: 'image_unsupported_format' };
    const unreadable = { code: 'image_unreadable' };
    const originalMessage = 'Original decoder rejected image';
    const avif = 'AAAAIGZ0eXBhdmlmAAAAAGF2aWZtaWYxbWlhZk1BMUIAAADrbWV0YQAAAAAAAAAhaGRscgAAAAAAAAAAcGljdAAAAAAAAAAAAAAAAAAAAAAOcGl0bQAAAAAAAQAAAB5pbG9jAAAAAEQAAAEAAQAAAAEAAAETAAAAKAAAAChpaW5mAAAAAAABAAAAGmluZmUCAAAAAAEAAGF2MDFDb2xvcgAAAABqaXBycAAAAEtpcGNvAAAAFGlzcGUAAAAAAAAAAgAAAAIAAAAQcGl4aQAAAAADCAgIAAAADGF2MUOBAAwAAAAAE2NvbHJuY2x4AAEADQAGgAAAABdpcG1hAAAAAAAAAAEAAQQBAoMEAAAAMG1kYXQSAAoIGAA2iAhoNCAyGhTHh4ZlAgggnkAAAJBLsrmsZlHiUqLa9NUZ';
    const svg = '<svg xmlns="http://www.w3.org/2000/svg" width="2" height="2">' +
      '<path fill="red" d="M0 0h1v1H0z"/><path fill="lime" d="M1 0h1v1H1z"/>' +
      '<path fill="blue" d="M0 1h1v1H0z"/><path fill="white" opacity=".5" d="M1 1h1v1H1z"/></svg>';
    const svgFile = { name: 'image.original.svg', type: 'image/svg+xml', content: svg };
    const broken = { ...svgFile, name: 'broken.svg', content: 'invalid SVG' };

    const dispatch = ({ files, paste }) => {
      const transfer = new DataTransfer();
      for (const { name, type, content, encoding } of files) {
        let bytes = content;
        if (encoding === 'base64') bytes = Uint8Array.from(atob(content), (byte) => byte.charCodeAt(0));
        transfer.items.add(new File([bytes], name, { type }));
      }
      return !document.body.dispatchEvent(!paste
        ? new DragEvent('drop', { dataTransfer: transfer, bubbles: true, cancelable: true })
        : new ClipboardEvent('paste', { clipboardData: transfer, bubbles: true, cancelable: true }));
    };

    async function start({ files = [svgFile], responses = [unsupported], mode, paste = false, clock = false }) {
      await page.reload();
      await page.locator('.gallery-thumb-btn').first().waitFor();
      if (clock) await page.clock.install();
      const fixtures = await page.evaluate(async ({ files, responses, mode }) => {
        window.testImageResponses = responses;
        const state = window.imageFallbackProbe = { urls: [], revoked: [], canvases: [], images: [], draws: 0, encodes: 0 };
        const create = URL.createObjectURL;
        URL.createObjectURL = (blob) => {
          const url = create(blob);
          state.urls.push(url);
          return url;
        };
        const revoke = URL.revokeObjectURL;
        URL.revokeObjectURL = (url) => {
          state.revoked.push(url);
          revoke(url);
        };
        if (mode === 'zero') Object.defineProperty(HTMLImageElement.prototype, 'naturalWidth', { get: () => 0 });
        if (mode === 'large-file') Object.defineProperty(File.prototype, 'size', { get: () => 48 * 1024 ** 2 + 1 });
        const draw = CanvasRenderingContext2D.prototype.drawImage;
        CanvasRenderingContext2D.prototype.drawImage = function (image, ...args) {
          if (state.urls.includes(image.src)) {
            state.draws++;
            state.canvases.push(this.canvas);
            state.images.push(image);
          }
          return draw.call(this, image, ...args);
        };
        const encode = HTMLCanvasElement.prototype.toBlob;
        HTMLCanvasElement.prototype.toBlob = function (callback, ...args) {
          if (state.canvases.includes(this)) {
            state.encodes++;
            if (mode === 'null') return queueMicrotask(() => callback(null));
            if (mode === 'large-png') {
              const blob = new Blob(['placeholder'], { type: 'image/png' });
              Object.defineProperty(blob, 'size', { value: 48 * 1024 ** 2 + 1 });
              return queueMicrotask(() => callback(blob));
            }
          }
          return encode.call(this, callback, ...args);
        };
        return Promise.all(files.map(async (file) => {
          if (file.type !== 'image/webp') return file;
          const canvas = document.createElement('canvas');
          canvas.width = 3;
          canvas.height = 2;
          const context = canvas.getContext('2d');
          context.fillStyle = 'red';
          context.fillRect(0, 0, 3, 2);
          const blob = await new Promise((resolve) => canvas.toBlob(resolve, 'image/webp'));
          if (blob?.type !== 'image/webp') throw new Error('Chromium did not encode the WebP fixture');
          return { ...file, content: btoa(String.fromCharCode(...new Uint8Array(await blob.arrayBuffer()))),
            encoding: 'base64' };
        }));
      }, { files, responses, mode });
      assert.equal(await page.evaluate(dispatch, { files: fixtures, paste }), true);
    }

    async function check({ names, pageCount = 1, message, canvas = 0, urls = 0 }) {
      if (message) await page.locator('.toast').filter({ hasText: message }).waitFor();
      await page.waitForFunction(({ calls, pageCount }) => window.testPages.length === pageCount &&
        window.testMessages.filter(({ method }) => method === 'image.import' || method === 'clipboard.pasteImage').length === calls,
      { calls: names.length, pageCount });
      const actual = await page.evaluate(() => ({
        names: window.testMessages.flatMap(({ method, params }) =>
          method === 'image.import' ? [params.name] : method === 'clipboard.pasteImage' ? [method] : []),
        sizes: window.imageFallbackProbe.canvases.map(({ width, height }) => [width, height]),
        imageSources: window.imageFallbackProbe.images.map((image) => image.getAttribute("src")),
        draws: window.imageFallbackProbe.draws,
        encodes: window.imageFallbackProbe.encodes,
        urls: window.imageFallbackProbe.urls,
        revoked: window.imageFallbackProbe.revoked,
      }));
      assert.deepEqual(actual.names, names);
      assert.deepEqual(actual.imageSources, Array(canvas).fill(null));
      assert.equal(actual.draws, canvas);
      assert.equal(actual.encodes, canvas);
      assert.deepEqual(actual.sizes, Array.from({ length: canvas }, () => [0, 0]));
      assert.equal(actual.urls.length, urls);
      assert.deepEqual(actual.revoked, actual.urls);
      assert.equal(await page.locator('.toast').count(), message ? 1 : 0);
      assert.equal(await page.locator('.gallery-thumb-btn').count(), pageCount);
    }

    await t.test('SVG saves original pixels and transparencies on the one PNG retry for paste', async () => {
      await start({ responses: [unsupported, {}], paste: true });
      await check({ names: [svgFile.name, 'image.original.png'], pageCount: 2, canvas: 1, urls: 1 });
      const pixels = await page.evaluate(async () => {
        const { params } = window.testMessages.filter(({ method }) => method === 'image.import').at(-1);
        const image = new Image();
        image.src = 'data:image/png;base64,' + params.base64;
        await image.decode();
        const canvas = document.createElement('canvas');
        canvas.width = image.naturalWidth;
        canvas.height = image.naturalHeight;
        const ctx = canvas.getContext('2d');
        ctx.drawImage(image, 0, 0);
        return [canvas.width, canvas.height, ...ctx.getImageData(0, 0, canvas.width, canvas.height).data];
      });
      assert.deepEqual(pixels.slice(0, -1), [2, 2, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255]);
      assert.ok(Math.abs(pixels.at(-1) - 128) <= 1);
    });

    for (const [file, png] of [
      [{ name: 'browser.webp', type: 'image/webp' }, 'browser.png'],
      [{ name: 'no-extension', type: 'image/avif', encoding: 'base64', content: avif }, 'no-extension.png'],
    ]) {
      await t.test('decodes ' + file.type, async () => {
        await start({ files: [file], responses: [unreadable, {}] });
        await check({ names: [file.name, png], pageCount: 2, canvas: 1, urls: 1 });
      });
    }

    const cases = [
      ['original success', { responses: [{}] }, { names: [svgFile.name], pageCount: 2 }],
      ['fallback without a basename', { files: [{ ...svgFile, name: '.svg' }], responses: [unsupported, {}] },
        { names: ['.svg', 'Screenshot.png'], pageCount: 2, canvas: 1, urls: 1 }],
      ['byte limit from backend', { responses: [{ code: 'image_file_too_large', error: 'File too large' }], paste: true },
        { names: [svgFile.name], message: 'File too large' }],
      ['dimension limit from backend', { responses: [{ code: 'image_dimensions_exceeded', error: 'Too big' }], paste: true },
        { names: [svgFile.name], message: 'Too big' }],
      ['generic backend error', { responses: [{ error: 'Unknown application failure' }], paste: true },
        { names: [svgFile.name], message: 'Unknown application failure' }],
      ['transport error', { responses: [{ transport: true }], paste: true },
        { names: [svgFile.name], message: 'Transport failed' }],
      ['local source limit', { mode: 'large-file', paste: true }, { names: [], message: /48 MB/ }],
      ['local dimension limit', { files: [{ ...svgFile, content: svg.replace('width="2"', 'width="32768"') }], paste: true },
        { names: [svgFile.name], message: /32 million pixels/, urls: 1 }],
      ['zero natural dimension', { mode: 'zero' }, { names: [svgFile.name], message: originalMessage, urls: 1 }],
      ['null PNG', { mode: 'null' }, { names: [svgFile.name], message: originalMessage, canvas: 1, urls: 1 }],
      ['PNG output limit', { mode: 'large-png', paste: true }, { names: [svgFile.name], message: /48 MB/, canvas: 1, urls: 1 }],
      ['PNG RPC hard rejection', { responses: [unsupported, { code: 'image_file_too_large', error: 'PNG limit' }], paste: true },
        { names: [svgFile.name, 'image.original.png'], message: 'PNG limit', canvas: 1, urls: 1 }],
      ['native recovery', { files: [broken], responses: [unreadable, { pasted: true }], paste: true },
        { names: [broken.name, 'clipboard.pasteImage'], pageCount: 2, urls: 1 }],
      ['all files rejected allow one native call', {
        files: [broken, { ...broken, name: 'second.svg' }], responses: [unreadable, unsupported, { pasted: true }], paste: true,
      }, { names: [broken.name, 'second.svg', 'clipboard.pasteImage'], pageCount: 2, urls: 2 }],
      ['native recovery after PNG is rejected', { responses: [unsupported, unreadable, { pasted: true }], paste: true },
        { names: [svgFile.name, 'image.original.png', 'clipboard.pasteImage'], pageCount: 2, canvas: 1, urls: 1 }],
      ['native empty', { files: [broken], responses: [unreadable, {}], paste: true },
        { names: [broken.name, 'clipboard.pasteImage'], message: originalMessage, urls: 1 }],
      ['native failure', { files: [broken], responses: [unreadable, { code: 'image_unreadable', error: 'Native failure' }], paste: true },
        { names: [broken.name, 'clipboard.pasteImage'], message: 'Native failure', urls: 1 }],
      ['partial multi-file success', { files: [broken, svgFile], responses: [unreadable, {}], paste: true },
        { names: [broken.name, svgFile.name], pageCount: 2, message: originalMessage, urls: 1 }],
      ['no clipboard file', { files: [], responses: [{ pasted: true }], paste: true },
        { names: ['clipboard.pasteImage'], pageCount: 2 }],
    ];
    for (const [name, input, expected] of cases) {
      await t.test(name, async () => {
        await start(input);
        await check(expected);
      });
    }

    await t.test('paste timeout stays ambiguous when a success arrives late', async () => {
      await start({ responses: [{ timeout: true }], clock: true, paste: true });
      await page.waitForFunction(() => !!window.testLateImport);
      await page.clock.fastForward(15_100);
      await check({ names: [svgFile.name], message: /timed out/ });
      await page.evaluate(() => window.testLateImport());
      await check({ names: [svgFile.name], message: /timed out/, pageCount: 2 });
    });

    await t.test('browser paste uses the existing image import path', async (t) => {
      const web = await browser.newPage({ locale: 'en' });
      t.after(() => web.close());
      await web.goto(url);
      web.setDefaultTimeout(8000);
      await web.locator('.brand-lockup-btn').waitFor();
      assert.equal(await web.evaluate(dispatch, { files: [svgFile], paste: true }), true);
      await web.locator('.artboard img').last().waitFor();
      assert.equal(await web.locator('.artboard img').last().evaluate((image) => image.naturalWidth), 2);
    });
  });
  assert.deepEqual(errors, []);
});

