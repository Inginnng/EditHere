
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
  const mockBridge = () => {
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
    if (location.search.startsWith('?explode-')) {
      ctx.fillStyle = '#2050c0';
      ctx.fillRect(100, 100, 100, 80);
      firstPage.imageUrl = source.toDataURL();
      const rect = { x1: 100, y1: 100, x2: 200, y2: 180 };
      firstPage.blocks = [{ id: 'blue', source: rect, dest: rect }];
      for (const id of ['two', 'three', 'four']) pages.push({ ...firstPage, id, name: id, blocks: [] });
      if (location.search === '?explode-edits') {
        ctx.fillStyle = '#ffffff';
        for (let x = 102; x < 136; x += 2) ctx.fillRect(x, 102, 1, 32);
        firstPage.imageUrl = source.toDataURL();
        firstPage.annotations = [
          { id: 'child', kind: 'region', number: 10, text: 'Child', rect: { x1: 145, y1: 140, x2: 160, y2: 160 },
            parent: { source: rect, confirmed: true } },
          { id: 'pin', kind: 'point', number: 11, text: 'Point', point: { x: 500, y: 100 } },
          { id: 'small', kind: 'region', number: 12, text: 'Small', rect: { x1: 550, y1: 130, x2: 571, y2: 150 } },
        ];
      }
      if (location.search === '?explode-geometry') {
        const dest = { x1: 320.25, y1: 100.5, x2: 420.25, y2: 180.5 };
        const missing = { x1: 520.5, y1: 130.25, x2: 572.5, y2: 172.25 };
        const gold = { x1: 230, y1: 50, x2: 300, y2: 140 };
        firstPage.blocks[0].dest = dest;
        firstPage.blocks.push({ id: 'gold', source: gold, dest: { x1: 395, y1: 124, x2: 465, y2: 214 } });
        firstPage.annotations = [
          { id: 'linked', kind: 'region', number: 10, text: 'Fractional', blockId: 'blue', rect },
          { id: 'missing', kind: 'region', number: 11, text: 'Missing block', blockId: 'gone', rect,
            movement: { source: rect, rect: missing, dx: missing.x1 - rect.x1, dy: missing.y1 - rect.y1 } },
          { id: 'pin', kind: 'point', number: 12, text: 'Point', point: { x: 585, y: 150 } },
          { id: 'small', kind: 'region', number: 13, text: 'Small', rect: { x1: 640, y1: 150, x2: 651, y2: 162 } },
        ];
      }
    }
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
    Object.assign(window, { testMessages: messages, fixtureImage: imageUrl, testPages: pages, testPublishPages: publishPages });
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
          case 'page.select':
            activePageId = params.pageId;
            reply({});
            break;
          case 'page.remove': {
            const index = pages.findIndex((item) => item.id === params.pageId);
            pages.splice(index, 1);
            if (activePageId === params.pageId) activePageId = pages[Math.min(pages.length - 1, index)].id;
            reply({});
            publishPages();
            break;
          }
          case 'page.favorite': {
            const commit = () => {
              const item = pages.find((entry) => entry.id === params.pageId);
              item.favorite = params.favorite;
              send({ type: 'event', event: 'page.favoriteUpdated', data: { generation: 1, ...params } });
              reply({ ...params, changed: true });
            };
            if (window.testRejectFavorite) {
              queueMicrotask(() => send({ type: 'rpcResult', id, ok: false, error: 'Favorite update rejected' }));
            } else if (window.testDelayFavorite) {
              window.testCommitFavorite = commit;
            } else {
              queueMicrotask(commit);
            }
            break;
          }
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
  };
  await page.addInitScript(mockBridge);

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

  await t.test('rectangle selection keeps its number and all eight resize handles usable', async () => {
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
    const anchor = artboard.locator('.annotation-badge-anchor').first();
    const badge = anchor.locator('.corner-badge');
    const editor = anchor.locator('.inline-note-popover textarea');
    await editor.fill('Keep this feedback');
    await editor.press('Enter');
    await drag(image.x + 12, image.y + image.height - 35, image.x + 32, image.y + image.height - 15);
    const smallRect = artboard.locator('.box-annotation-rect').nth(1);
    const smallBadge = artboard.locator('.annotation-badge-anchor .corner-badge').nth(1);
    await smallBadge.waitFor();

    const boxStyle = (box) => box.evaluate(({ style }) => [style.left, style.top, style.width, style.height]);
    const center = (locator) => locator.evaluate((el) => {
      const rect = el.getBoundingClientRect();
      return [rect.x + rect.width / 2, rect.y + rect.height / 2];
    });
    const normalCenter = await center(badge);
    const initial = await boxStyle(rect);
    await page.getByRole('button', { name: 'Select and Move' }).click();
    await rect.click();
    const handles = rect.locator('.annotation-resize-handles .explode-handle');
    const nw = rect.locator('.handle-nw');
    await nw.waitFor();
    assert.equal(await handles.count(), 8);
    assert.equal(await badge.count(), 1);
    const selectedCenter = await center(badge);
    assert.ok(Math.hypot(selectedCenter[0] - normalCenter[0], selectedCenter[1] - normalCenter[1]) < 1);
    assert.equal(await smallBadge.textContent(), '2');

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
    assert.equal(await handles.count(), 8);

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
    await smallBadge.waitFor();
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
  await page.goto(url + '?explode-gallery');
  const explode = page.locator('.explode-btn');
  await explode.click();
  const board = await artboard.boundingBox();
  const projectPoint = (x, y) => [board.x + x * board.width / 960, board.y + y * board.height / 480];
  const explodeBlock = artboard.locator('.explode-block');
  await explodeBlock.waitFor();
  await page.mouse.move(...projectPoint(150, 140));
  await page.mouse.down();
  await page.mouse.move(...projectPoint(450, 240), { steps: 4 });
  await page.mouse.up();
  const movedBadge = artboard.locator('.corner-badge.explode');
  await movedBadge.waitFor();
  const movedBounds = await movedBadge.boundingBox();
  await explode.click();
  await t.test('moving a component preserves pixels when Explode closes', async () => {
    if (!(await magnifier.evaluate((el) => el.classList.contains('active')))) await magnifier.click();
    await page.mouse.move(...projectPoint(450, 240));
    await page.locator('.pixel-loupe-meta').filter({ hasText: '#2050C0' }).waitFor({ timeout: 2500 });
    const pixels = () => artboard.locator('.artboard-composite').evaluate((canvas) => {
      const ctx = canvas.getContext('2d');
      return [[150, 140], [450, 240]].map(([x, y]) => [...ctx.getImageData(x, y, 1, 1).data]);
    });
    assert.deepEqual(await pixels(), [[220, 223, 230, 255], [32, 80, 192, 255]]);
    await page.getByRole('button', { name: 'Hide Annotations', exact: true }).click();
    for (const key of ['v', 'b', 'p', 'r']) {
      await page.keyboard.press(key);
      assert.deepEqual(await pixels(), [[220, 223, 230, 255], [32, 80, 192, 255]]);
    }
    await page.getByRole('button', { name: 'Show Annotations', exact: true }).click();
  });
  await t.test('a moved note keeps its badge center when Explode closes', async () => {
    const normal = await artboard.locator('.corner-badge').boundingBox();
    assert.ok(Math.abs(normal.x + normal.width / 2 - movedBounds.x - movedBounds.width / 2) < 1);
    assert.ok(Math.abs(normal.y + normal.height / 2 - movedBounds.y - movedBounds.height / 2) < 1);
  });
  await t.test('favorites group pages without selecting them', async () => {
    const gallery = page.locator('.gallery-strip');
    await gallery.getByRole('button', { name: 'Favorite four', exact: true }).click({ timeout: 2500 });
    await gallery.getByRole('button', { name: 'Favorite two', exact: true }).press('Space');
    const names = () => gallery.locator('.gallery-thumb-btn > span:first-child').allTextContents();
    assert.deepEqual(await names(), ['two', 'four', 'Fixture', 'three']);
    assert.equal(await gallery.locator('.gallery-thumb-btn.active > span').first().textContent(), 'Fixture');
    await gallery.getByRole('button', { name: 'Unfavorite four', exact: true }).press('Enter');
    assert.deepEqual(await names(), ['two', 'Fixture', 'three', 'four']);
    assert.deepEqual(await page.evaluate(() => window.testPages.map((item) => item.id)), ['one', 'two', 'three', 'four']);

    await page.evaluate(() => { window.testDelayFavorite = true; });
    await gallery.getByRole('button', { name: 'Favorite three', exact: true }).click();
    await gallery.getByRole('button', { name: 'four 0', exact: true }).click();
    await page.evaluate(() => {
      window.testCommitFavorite();
      window.testDelayFavorite = false;
    });
    assert.equal(await gallery.locator('.gallery-thumb-btn.active > span').first().textContent(), 'four');
    await page.evaluate(() => { window.testRejectFavorite = true; });
    await gallery.getByRole('button', { name: 'Unfavorite two', exact: true }).click();
    await page.locator('.toast').getByText('Favorite update rejected').waitFor();
    assert.deepEqual(await names(), ['two', 'three', 'Fixture', 'four']);
    const favorite = gallery.getByRole('button', { name: 'Unfavorite two', exact: true });
    assert.equal(await favorite.evaluate((button) => document.activeElement === button), true);

    await gallery.getByRole('button', { name: 'Actions for two' }).click();
    await page.getByRole('menuitem', { name: 'Move earlier' }).click();
    await page.getByRole('button', { name: 'Actions for two' }).click();
    assert.equal(await page.getByRole('menuitem', { name: 'Move earlier' }).getAttribute('data-disabled'), '');
    await page.keyboard.press('Escape');
    await page.getByRole('menuitem', { name: 'Move earlier' }).waitFor({ state: 'hidden' });
    await page.evaluate(() => {
      window.testPages.splice(2, 1, { ...window.testPages[1], id: 'five', name: 'Fifth', blocks: [], annotations: [] });
      window.testPublishPages();
    });
    await gallery.locator('[data-page-id="five"]').waitFor();
    await gallery.locator('[data-page-id="one"] .gallery-thumb-btn').click();
    await page.getByRole('button', { name: 'Undo', exact: true }).click();
    await artboard.locator('.artboard-composite').waitFor({ state: 'hidden' });
    await page.getByRole('button', { name: 'Redo', exact: true }).click();
    await artboard.locator('.artboard-composite').waitFor();
    assert.deepEqual(await names(), ['two', 'Fixture', 'Fifth', 'four']);
    assert.equal(await favorite.getAttribute('aria-pressed'), 'true');
  });

  await t.test('pre- and post-move edits share the live, export, and project pixel coordinates', async () => {
    await page.evaluate(() => localStorage.setItem('test-default', 'annotated'));
    await page.goto(url + '?explode-edits');
    const canvas = artboard.locator('.artboard-composite');
    const bounds = await artboard.boundingBox();
    const at = (x, y) => [bounds.x + x * bounds.width / 960, bounds.y + y * bounds.height / 480];
    const drag = async (x1, y1, x2, y2, interrupt) => {
      await page.mouse.move(...at(x1, y1));
      await page.mouse.down();
      await page.mouse.move(...at(x2, y2), { steps: 4 });
      if (interrupt) await page.keyboard.press(interrupt);
      await page.mouse.up();
    };
    const sample = (points) => canvas.evaluate((el, coords) => {
      const ctx = el.getContext('2d');
      return coords.map(([x, y]) => [...ctx.getImageData(x, y, 1, 1).data]);
    }, points);
    const pngSample = (base64, points) => page.evaluate(async ({ base64, points }) => {
      const img = new Image();
      img.src = 'data:image/png;base64,' + base64;
      await img.decode();
      const c = document.createElement('canvas');
      c.width = img.width;
      c.height = img.height;
      const ctx = c.getContext('2d');
      ctx.drawImage(img, 0, 0);
      return points.map(([x, y]) => [...ctx.getImageData(x, y, 1, 1).data]);
    }, { base64, points });
    await page.getByRole('button', { name: 'Mosaic', exact: true }).click();
    await drag(101, 101, 136, 134);
    const pre = (await sample([[112, 115]]))[0];
    assert.notDeepEqual(pre, [255, 255, 255, 255]);

    await explode.click();
    const child = artboard.locator('.annotation-badge-anchor[data-note-id="child"]');
    await drag(180, 155, 480, 255, 'r');
    assert.equal(await explode.getAttribute('class').then((value) => value.includes('active')), false);
    assert.ok(Math.abs(parseFloat(await child.evaluate((el) => el.style.left)) - 445 * 100 / 960) < 0.001);
    const preMoved = (await sample([[412, 215]]))[0];
    assert.deepEqual(preMoved, pre);
    await page.getByRole('button', { name: 'Undo', exact: true }).click();
    assert.ok(Math.abs(parseFloat(await child.evaluate((el) => el.style.left)) - 145 * 100 / 960) < 0.001);
    await page.getByRole('button', { name: 'Redo', exact: true }).click();
    assert.deepEqual((await sample([[412, 215]]))[0], pre);

    await page.getByRole('button', { name: 'Mosaic', exact: true }).click();
    await drag(426, 203, 447, 232);
    await page.getByRole('button', { name: 'Brush', exact: true }).click();
    await drag(460, 223, 485, 223);
    await page.getByRole('button', { name: 'Hide Annotations', exact: true }).click();
    const locations = [[112, 115], [412, 215], [435, 214], [475, 223], [370, 213]];
    const visible = await sample(locations);
    assert.deepEqual(visible[1], pre);
    assert.notDeepEqual(visible[3], [32, 80, 192, 255]);

    const copyMessage = async (type, start) => {
      await page.waitForFunction(({ type, start }) => window.testMessages.slice(start).some(({ method, params }) =>
        method === 'clipboard.copyImage' && params[type]), { type, start });
      return page.evaluate(({ type, start }) => window.testMessages.slice(start).find(({ method, params }) =>
        method === 'clipboard.copyImage' && params[type]).params[type], { type, start });
    };
    let start = await page.evaluate(() => window.testMessages.length);
    await page.keyboard.press('Control+c');
    assert.deepEqual(await pngSample(await copyMessage('pngBase64', start), locations), visible);
    await page.getByRole('button', { name: 'Show Annotations', exact: true }).click();
    start = await page.evaluate(() => window.testMessages.length);
    await page.keyboard.press('Control+c');
    assert.notDeepEqual(await pngSample(await copyMessage('pngBase64', start), [[370, 213]]), [visible[4]]);
    start = await page.evaluate(() => window.testMessages.length);
    await dockExport.getByRole('button', { name: 'Copy Annotated Image' }).click();
    const saved = await copyMessage('page', start);
    assert.deepEqual(saved.mosaics.map((edit) => edit.layer), ['pre-explode', 'post-explode']);
    assert.equal(saved.brushStrokes[0].layer, 'post-explode');
    assert.deepEqual(await pngSample(saved.redactedPngBase64, [[112, 115], [135, 114], [175, 123], [475, 223]]),
      [visible[1], visible[2], visible[3], [215, 150, 68, 255]]);

    await page.getByRole('button', { name: 'Crop', exact: true }).click();
    const crop = artboard.locator('.crop-window');
    await crop.waitFor();
    const corner = await crop.locator('.handle-se').boundingBox();
    await page.mouse.move(corner.x + corner.width / 2, corner.y + corner.height / 2);
    await page.mouse.down();
    await page.mouse.move(...at(650, 340), { steps: 4 });
    await page.mouse.up();
    await page.getByRole('button', { name: 'Apply Crop', exact: true }).click();
    await page.waitForFunction(() => window.testMessages.some(({ method }) => method === 'image.updatePage'));
    const cropped = await page.evaluate(() => window.testMessages.find(({ method }) => method === 'image.updatePage').params);
    // The crop starts at the initial 8% inset, and bakes the translated pre-move redaction.
    assert.deepEqual(await pngSample(cropped.pngBase64, [[412 - 77, 215 - 38]]), [pre]);
    await page.getByRole('button', { name: 'Undo', exact: true }).click();
    await page.waitForFunction(() => window.testMessages.some(({ method, params }) => method === 'image.updatePage' && params.layoutPage));
    await canvas.waitFor();
    assert.deepEqual(await sample(locations), visible);
  });

  await t.test('fractional, missing-block, small and point badges stay anchored at high DPI', async (t) => {
    const scaled = await browser.newPage({ deviceScaleFactor: 2, viewport: { width: 1400, height: 900 } });
    t.after(() => scaled.close());
    scaled.setDefaultTimeout(8000);
    await scaled.addInitScript(mockBridge);
    await scaled.goto(url + '?explode-geometry');
    const board = scaled.locator('.artboard');
    const toggle = scaled.locator('.explode-btn');
    const linkedAnchor = board.locator('.annotation-badge-anchor[data-note-id="linked"]');
    const measure = () => board.locator('.annotation-badge-anchor').evaluateAll((anchors) => {
      const image = document.querySelector('.artboard').getBoundingClientRect();
      return anchors.map((anchor) => {
        const b = anchor.querySelector('button').getBoundingClientRect();
        return [b.x + b.width / 2 - image.x, b.y + b.height / 2 - image.y];
      });
    });
    await linkedAnchor.locator('button').waitFor();
    const panel = scaled.locator('.inspector-toggle-btn');
    const target = [[320.25, 100.5], [520.5, 130.25], [585, 150], [640, 150]];
    for (const collapsed of [false, true]) {
      if (await scaled.locator('.workspace-root.inspector-collapsed').count() !== Number(collapsed)) await panel.click();
      const original = await measure();
      const image = await board.boundingBox();
      for (const [index, [x, y]] of target.entries()) {
        if (!(collapsed && index === 3)) {
          assert.ok(Math.hypot(original[index][0] - x * image.width / 960, original[index][1] - y * image.height / 480) < 1);
        }
      }
      for (const key of ['e', 'p', 'v', 'b', 'r']) {
        await scaled.keyboard.press(key);
        const next = await measure();
        for (const [index, [x, y]] of original.entries()) {
          assert.ok(Math.hypot(next[index][0] - x, next[index][1] - y) < 1);
        }
      }
    }
    await toggle.click();
    const block = board.locator('.explode-block').first();
    await block.click({ position: { x: 45, y: 35 } });
    assert.equal(await block.locator('.explode-handle').count(), 8);
    const badge = linkedAnchor.locator('button');
    const nw = await block.locator('.handle-nw').boundingBox();
    const resizeStart = [nw.x + nw.width / 2, nw.y + nw.height / 2];
    await scaled.mouse.move(...resizeStart);
    await scaled.mouse.down();
    await scaled.mouse.move(resizeStart[0] - 12, resizeStart[1] - 8, { steps: 3 });
    await scaled.mouse.up();
    assert.ok(parseFloat(await linkedAnchor.evaluate((el) => el.style.left)) < 320.25 * 100 / 960);
    await scaled.getByRole('button', { name: 'Undo', exact: true }).click();

    const imageScale = (await board.boundingBox()).width / 960;
    const blockHeight = () => block.evaluate((el) => parseFloat(el.style.height) * 480 / 100);
    for (const delta of [1, 2]) {
      const south = await block.locator('.handle-s').boundingBox();
      const x = south.x + south.width / 2;
      const y = south.y + south.height / 2;
      await scaled.mouse.move(x, y);
      await scaled.mouse.down();
      await scaled.mouse.move(x, y + delta * imageScale);
      await scaled.mouse.up();
      assert.ok(Math.abs(await blockHeight() - (80 + delta)) < 0.01);
      await scaled.getByRole('button', { name: 'Undo', exact: true }).click();
      assert.ok(Math.abs(await blockHeight() - 80) < 0.01);
    }
    await badge.click();
    await linkedAnchor.locator('textarea').waitFor();
    await scaled.keyboard.press('Escape');
    const cutBoard = await board.boundingBox();
    await scaled.mouse.move(cutBoard.x + 750 * imageScale, cutBoard.y + 270 * imageScale);
    await scaled.mouse.down();
    await scaled.mouse.move(cutBoard.x + 810 * imageScale, cutBoard.y + 320 * imageScale);
    await board.locator('.box-draft-rect').waitFor();
    await scaled.keyboard.press('Escape');
    await scaled.mouse.up();
    await board.locator('.box-draft-rect').waitFor({ state: 'hidden' });
    await toggle.click();
    assert.equal(await board.locator('.explode-block').count(), 2);
    await scaled.getByRole('button', { name: 'Smart Select', exact: true }).click();
    const image = await board.boundingBox();
    await scaled.mouse.click(image.x + 408 * image.width / 960, image.y + 155 * image.height / 480);
    const smartRect = board.locator('.box-annotation-rect').last();
    assert.ok(Math.abs(parseFloat(await smartRect.evaluate((el) => el.style.left)) - 395 * 100 / 960) < 0.001);
  });
  assert.deepEqual(errors, []);
});

