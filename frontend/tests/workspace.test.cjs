
const assert = require('node:assert/strict');
const { readFile } = require('node:fs/promises');
const { createServer } = require('node:http');
const { buildSync } = require('esbuild');
const path = require('node:path');
const test = require('node:test');
const { chromium } = require(process.env.EDITHERE_PLAYWRIGHT_MODULE || 'playwright-core');

const dist = path.resolve(__dirname, '../dist');
const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml' };

function loadWorkspaceModule(name) {
  const result = buildSync({
    entryPoints: [path.resolve(__dirname, '../src/utils/' + name + '.ts')],
    bundle: true, write: false, platform: 'node', format: 'cjs',
  });
  const sandbox = { exports: {} };
  new Function('exports', 'module', result.outputFiles[0].text)(sandbox.exports, sandbox);
  return sandbox.exports;
}

test('canvas history keeps page metadata, late detections and the restored bitmap across ordinary undo', () => {
  const { editCanvasPage, recordCanvasStep, restoreCanvasStep, retainCanvasHistory } = loadWorkspaceModule('canvasHistory');
  const history = { undo: [], redo: [] };
  const original = { id: 'one', imageUrl: 'host://image/one', width: 200, blocks: [], annotations: [] };
  const second = { ...original, id: 'two' };
  const edited = editCanvasPage(history, [original, second], 'one', page => ({ ...page, annotations: [{ text: 'A' }] }));
  const late = { ...edited[0], blocksDetected: true, blocks: [{ id: 'late' }], imageUrl: 'data:image/png;base64,full' };
  recordCanvasStep(history, late, true);
  const cropped = { ...late, name: 'Renamed', favorite: true, imageUrl: 'data:image/png;base64,crop', width: 140, blocks: [] };
  const restored = restoreCanvasStep(history, [second, cropped], true, history.undo.at(-1));
  assert.equal(restored[1].name, 'Renamed');
  assert.equal(restored[1].favorite, true);
  assert.equal(restored[1].width, original.width);
  assert.equal(restored[1].annotations, late.annotations);
  const undone = restoreCanvasStep(history, restored, true, history.undo.at(-1));
  assert.equal(undone[0], second);
  assert.equal(undone[1].imageUrl, late.imageUrl);
  assert.equal(undone[1].blocks, late.blocks);
  assert.equal(undone[1].blocksDetected, true);
  assert.deepEqual(undone[1].annotations, []);
  assert.equal(editCanvasPage(history, undone, 'one', page => page), undone);
  assert.equal(history.redo.length, 2);
  const pending = history.redo.at(-1);
  retainCanvasHistory(history, [original]);
  assert.equal(history.redo.at(-1), pending);
  retainCanvasHistory(history, [second]);
  assert.equal(history.redo.length, 0);
});

test('undo keeps later detections alongside the capture but drops the undone manual cut', () => {
  const { editCanvasPage, restoreCanvasStep } = loadWorkspaceModule('canvasHistory');
  const { appendDetectedBlocks } = loadWorkspaceModule('workspaceGeometry');
  const history = { undo: [], redo: [] };
  const capture = { id: 'input', dest: { x1: 10 } };
  const moved = { ...capture, dest: { x1: 20 } };
  const button = { id: 'button' };
  const original = { id: 'one', blocks: [moved], annotations: [] };
  const [edited] = editCanvasPage(history, [original], 'one', page =>
    ({ ...page, blocks: [...page.blocks, { id: 'cut', manual: true }] }));
  const received = { ...edited, blocksDetected: true, blocks: appendDetectedBlocks(edited.blocks, [capture, button]) };
  assert.deepEqual(received.blocks, [moved, { id: 'cut', manual: true }, button]);
  const [undone] = restoreCanvasStep(history, [received], true, history.undo.at(-1));
  assert.deepEqual(undone.blocks, [moved, button]);
  assert.equal(undone.blocksDetected, true);
  const [redone] = restoreCanvasStep(history, [undone], false, history.redo.at(-1));
  assert.deepEqual(redone.blocks, received.blocks);
});

test('canvas history preserves edits on another page while the native host accepts a redo', () => {
  const { editCanvasPage, restoreCanvasStep } = loadWorkspaceModule('canvasHistory');
  const original = { id: 'one', width: 200, blocks: [], annotations: [] };
  const second = { ...original, id: 'two' };
  const redo = { page: { ...original, width: 140 }, bitmap: true };
  const history = { undo: [], redo: [redo], restoring: redo };
  const pages = [original, second];
  const add = page => ({ ...page, annotations: [{ text: 'A' }] });
  assert.equal(editCanvasPage(history, pages, 'one', add), pages);
  const edited = editCanvasPage(history, pages, 'two', add);
  assert.deepEqual(history.redo, []);
  const both = restoreCanvasStep(history, edited, false, redo);
  assert.equal(both[0].width, 140);
  assert.equal(both[1], edited[1]);
  assert.deepEqual(history.undo.map(({ page }) => page.id), ['two', 'one']);
  assert.equal(restoreCanvasStep(history, [second], false, redo)[0], second);
});

test('rectangle mapping stays finite for an empty source dimension', () => {
  const { mapRectBetween } = loadWorkspaceModule('workspaceGeometry');
  const to = { x1: 100, y1: 30, x2: 200, y2: 110 };
  const vertical = { x1: 20, y1: 10, x2: 20, y2: 30 };
  const horizontal = { x1: 20, y1: 10, x2: 40, y2: 10 };
  assert.deepEqual(mapRectBetween(vertical, vertical, to), { ...to, x2: to.x1 });
  assert.deepEqual(mapRectBetween(horizontal, horizontal, to), { ...to, y2: to.y1 });
});

test('new notes avoid imported IDs and stay within the native integer range', () => {
  const { nextNoteNumber, unusedNoteId } = loadWorkspaceModule('workspaceEdits');
  const notes = [{ id: 'g-5', number: 1 }, { id: 'g-5-2', number: 2147483647 }];
  assert.equal(unusedNoteId(notes, 'g-5'), 'g-5-3');
  assert.equal(nextNoteNumber(notes), 2);
  assert.equal(nextNoteNumber([{ number: 80 }]), 81);
});

test('component moves preserve imported note IDs, child geometry and no-op history', () => {
  const { applyCanvasEdit, dragCanvasEdit } = loadWorkspaceModule('workspaceEdits');
  const source = { x1: 20, y1: 20, x2: 80, y2: 70 };
  const block = { id: 'blue', source, dest: source };
  const existing = { id: 'move-blue', number: 1, kind: 'global', text: 'Keep this imported note' };
  const child = { id: 'child', number: 2, kind: 'region', text: 'Child', parent: { source, confirmed: true },
    rect: { x1: 22, y1: 32, x2: 42, y2: 44 } };
  const page = { id: 'one', blocks: [block], annotations: [existing, child] };
  const start = { kind: 'block', pageId: page.id, block, dest: source };
  assert.equal(applyCanvasEdit(page, dragCanvasEdit(start, 0.3, 0, 200, 150)), page);
  const edit = dragCanvasEdit(start, 500, -500, 200, 150);
  const moved = applyCanvasEdit(page, edit);
  assert.deepEqual(edit.dest, { x1: 140, y1: 0, x2: 200, y2: 50 });
  assert.equal(moved.annotations[0], existing);
  assert.deepEqual(moved.annotations[1].rect, { x1: 142, y1: 12, x2: 162, y2: 24 });
  assert.equal(moved.annotations[2].blockId, 'blue');
  assert.notEqual(moved.annotations[2].id, existing.id);
  assert.equal(applyCanvasEdit(moved, edit), moved, 'do not replay a stale drag');
  const reset = applyCanvasEdit(moved, { ...start, block: moved.blocks[0] });
  assert.deepEqual(reset.annotations, [existing, { ...child, parent: null }]);
});

test('crop keeps an intact OCR-only card but removes its text when clipped or masked', () => {
  const { cropPageEdits } = loadWorkspaceModule('workspaceEdits');
  const { collectPreviewIssues } = loadWorkspaceModule('annotationValidation');
  const page = { id: 'page', blocks: [], annotations: [{ id: 'ocr', kind: 'region', number: 1,
    rect: { x1: 20, y1: 10, x2: 40, y2: 30 }, text: '', movementCard: true, ocrtext: 'Title' }] };
  const crop = (x1, masked = false) => cropPageEdits(page, { x1, y1: 5, x2: 75, y2: 55 },
    { dataUrl: 'cropped.png', width: 75 - x1, height: 50 }, [], new Set(masked ? ['mask'] : []), new Set());
  const intact = crop(10);
  assert.equal(intact.annotations[0].ocrtext, 'Title');
  assert.deepEqual(intact.annotations[0].rect, { x1: 10, y1: 5, x2: 30, y2: 25 });
  assert.deepEqual(collectPreviewIssues([intact], []), []);
  assert.deepEqual(crop(25).annotations, []);
  assert.deepEqual(crop(10, true).annotations, []);
});

test('flattening a moved component retains its visible OCR and discards empty movement guides', () => {
  const { cropPageEdits, moveBlock, removeOutline } = loadWorkspaceModule('workspaceEdits');
  const source = { x1: 0, y1: 0, x2: 20, y2: 15 };
  const dest = { x1: 40, y1: 10, x2: 60, y2: 25 };
  const block = { id: 'block', source, dest };
  const annotation = { id: 'move', blockId: 'block', kind: 'region', text: '', rect: source,
    movement: { source, rect: dest }, ocrtext: 'Read this' };
  const page = { blocks: [block], annotations: [annotation, { ...annotation, id: 'guide', ocrtext: '' }] };
  const crop = (x1, mask = false) => cropPageEdits(page, { x1, y1: 4, x2: 70, y2: 40 },
    { width: 70 - x1, height: 36, dataUrl: 'cropped' }, [], new Set(mask ? ['mask'] : []), new Set());
  const check = (result, rect) => {
    assert.equal(result.annotations.length, 1);
    const [note] = result.annotations;
    assert.equal(note.ocrtext, 'Read this');
    assert.equal(note.movementCard, true);
    assert.equal(note.movement, undefined);
    assert.deepEqual(note.rect, rect);
  };
  check(crop(35), { x1: 5, y1: 6, x2: 25, y2: 21 });
  assert.deepEqual(crop(45).annotations, []);
  assert.deepEqual(crop(35, true).annotations, []);
  check(moveBlock(page, block, source), source);
  check(removeOutline(page, block), source);
});

test('crop accepts a freehand path larger than the JavaScript argument limit', () => {
  const { cropPageEdits } = loadWorkspaceModule('workspaceEdits');
  const stroke = { id: 'freehand', points: Array(150000).fill({ x: 20, y: 20 }), width: 4 };
  const page = { blocks: [], annotations: [], brushStrokes: [stroke] };
  const cropped = cropPageEdits(page, { x1: 10, y1: 8, x2: 50, y2: 40 },
    { dataUrl: 'cropped.png', width: 40, height: 32 }, [], new Set(), new Set());
  assert.equal(cropped.brushStrokes[0].points.length, stroke.points.length);
  assert.deepEqual(cropped.brushStrokes[0].points.at(-1), { x: 10, y: 12 });
});

test('detected regions stay on the true pixels of narrow and short crops', async (t) => {
  const bundle = buildSync({
    entryPoints: [path.resolve(__dirname, '../src/utils/regionDetector.ts')],
    bundle: true, write: false, platform: 'browser', format: 'iife', globalName: 'regions',
  });
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const tab = await browser.newPage();
  await tab.addScriptTag({ content: bundle.outputFiles[0].text });
  const cases = await tab.evaluate(() => [[16, 180], [180, 12], [640, 20]].map(([width, height]) => {
    const canvas = document.createElement('canvas');
    canvas.width = width;
    canvas.height = height;
    const ctx = canvas.getContext('2d');
    ctx.fillStyle = 'white';
    ctx.fillRect(0, 0, width, height);
    ctx.fillStyle = 'black';
    ctx.fillRect(width / 2, height / 2, width / 4, height / 4);
    return { width, height, blocks: regions.detectImageRegions(canvas, width, height) };
  }));
  for (const { width, height, blocks } of cases) {
    assert.equal(blocks.length, 1);
    const { source, dest } = blocks[0];
    assert.deepEqual(dest, source);
    assert.ok(source.x1 >= 0 && source.x2 <= width && source.y1 >= 0 && source.y2 <= height, JSON.stringify(source));
    assert.ok(source.x1 <= width / 2 && source.x2 >= width * 0.75);
    assert.ok(source.y1 <= height / 2 && source.y2 >= height * 0.75);
  }
});

test('project redactions follow the visible pixels through holes in moved blocks', async (t) => {
  const bundle = buildSync({
    entryPoints: [path.resolve(__dirname, '../src/utils/canvasCompose.ts')],
    bundle: true, write: false, platform: 'browser', format: 'iife', globalName: 'compose',
  });
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const tab = await browser.newPage();
  await tab.addScriptTag({ content: bundle.outputFiles[0].text });
  const samples = await tab.evaluate(async () => {
    const canvas = document.createElement('canvas');
    canvas.width = 400;
    canvas.height = 240;
    const ctx = canvas.getContext('2d', { willReadFrequently: true });
    const rect = (x1, y1, x2, y2) => ({ x1, y1, x2, y2 });
    const dest = rect(150, 0, 250, 100);
    const parent = { id: 'parent', source: rect(0, 0, 100, 100), dest };
    const child = { id: 'child', source: rect(20, 20, 60, 60), dest: rect(300, 0, 340, 40) };
    const nested = { id: 'nested', source: rect(25, 25, 35, 35), dest: rect(350, 0, 360, 10) };
    const lower = { id: 'lower', source: rect(0, 120, 100, 220), dest };
    ctx.fillStyle = '#ffffff';
    ctx.fillRect(0, 0, 400, 240);
    ctx.fillStyle = '#0000ff';
    ctx.fillRect(0, 0, 100, 100);
    ctx.fillStyle = '#00ff00';
    ctx.fillRect(0, 120, 100, 100);
    ctx.fillStyle = '#000000';
    ctx.fillRect(174, 42, 3, 14);
    ctx.fillRect(24, 162, 3, 14);
    const imageUrl = canvas.toDataURL();
    const pixel = (x, y) => Array.from(ctx.getImageData(x, y, 1, 1).data);
    const roundTrip = async (blocks) => {
      const page = { imageUrl, width: 400, height: 240, blocks, annotations: [], brushStrokes: [
        { id: 'line', layer: 'post-explode', points: [{ x: 155, y: 30 }, { x: 200, y: 30 }], color: '#ff0000', width: 8 },
      ], mosaics: [
        { id: 'mask', layer: 'post-explode', style: 'pixelate', strength: 16, rect: rect(174, 42, 190, 56) },
      ] };
      const original = await compose.loadBitmapForPage(page);
      const preview = await compose.composePageToPng(page, original, false);
      const rendered = await compose.loadBitmapForPage({ imageUrl: preview.dataUrl });
      ctx.drawImage(rendered, 0, 0);
      const liveMask = pixel(175, 47);
      const { pages: [saved] } = await compose.attachRedactedPagesToPayload([page], [], (key) => key);
      const image = new Image();
      image.src = 'data:image/png;base64,' + saved.redactedPngBase64;
      await image.decode();
      ctx.drawImage(image, 0, 0);
      const source = [pixel(180, 30), pixel(30, 150), pixel(30, 30), pixel(10, 30), pixel(10, 150)];
      ctx.drawImage(compose.composePageLayers({ ...page, brushStrokes: [], mosaics: [] }, image).composite, 0, 0);
      return { liveMask, savedMask: pixel(175, 47), source, visible: [pixel(160, 30), pixel(180, 30), pixel(195, 30), pixel(355, 5)] };
    };
    return [await roundTrip([parent, child, nested]), await roundTrip([lower, parent, child, nested])];
  });
  const red = [255, 0, 0, 255], blue = [0, 0, 255, 255], green = [0, 255, 0, 255], white = [255, 255, 255, 255];
  for (const { liveMask, savedMask, visible } of samples) {
    assert.notDeepEqual(liveMask, [0, 0, 0, 255]);
    assert.deepEqual(savedMask, liveMask);
    assert.deepEqual(visible, [red, red, red, blue]);
  }
  assert.deepEqual(samples[0].source, [red, green, blue, red, green]);
  assert.deepEqual(samples[1].source, [white, red, blue, red, green]);
});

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
  const errors = [];
  const newPage = async (options) => {
    const page = await browser.newPage(options);
    page.on('pageerror', (error) => errors.push(error.message));
    return page;
  };

  await t.test('a fresh workbench follows the system theme and display language', async (t) => {
    const fresh = await newPage({ locale: 'zh-TW', colorScheme: 'dark' });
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

  const page = await newPage({ viewport: { width: 1400, height: 900 } });
  page.setDefaultTimeout(8000);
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
    if (location.search === '?analysis-stop') {
      localStorage.setItem('test-ai-analysis', 'true');
      firstPage.mosaics = [{ id: 'masked', rect: { x1: 0, y1: 0, x2: 64, y2: 32 }, style: 'pixelate', strength: 8 }];
    }
    if (location.search === '?embedded-note') {
      firstPage.annotations = [{ id: 'covering-note', kind: 'region', number: 1, text: 'Review the logo',
        rect: { x1: 340, y1: 150, x2: 700, y2: 370 } }];
    }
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
      if (location.search === '?explode-nested') {
        firstPage.blocks[0].dest = { x1: 300, y1: 100, x2: 400, y2: 180 };
        const inner = { x1: 120, y1: 120, x2: 160, y2: 152 };
        const middle = { x1: 110, y1: 110, x2: 180, y2: 164 };
        firstPage.blocks.push({ id: 'inner', source: inner, dest: inner }, { id: 'middle', source: middle, dest: middle });
      }
      if (location.search === '?explode-dense') {
        const block = (id, x1, y1, x2, y2) => ({ id, source: { x1, y1, x2, y2 }, dest: { x1, y1, x2, y2 } });
        firstPage.blocks = Array.from({ length: 240 }, (_, i) => {
          const x = 30 + (i % 40) * 20;
          const y = 260 + Math.floor(i / 40) * 25;
          return block('item-' + i, x, y, x + 17, y + 17);
        });
        firstPage.blocks.push(block('small', 130, 120, 160, 145), block('medium', 100, 95, 230, 190),
          block('large', 45, 55, 450, 240));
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
    const validationFixture = location.search.startsWith('?validation');
    const validationGroupNotes = location.search === '?validation-group'
      ? [{ id: 'blank', number: 1, text: ' ' }, { id: 'long', number: 3, text: 'x'.repeat(10001) }]
      : [];
    if (validationFixture) {
      pages.push({ ...firstPage, id: 'two', name: 'Second', annotations: [{
        id: 'target', kind: 'region', number: 7, text: '', rect: { x1: 20, y1: 20, x2: 70, y2: 60 },
      }] });
    }
    if (location.search === '?validation-masked') {
      firstPage.mosaics = [{ id: 'masked', rect: { x1: 10, y1: 10, x2: 100, y2: 80 }, style: 'pixelate', strength: 8 }];
      pages[1].annotations[0].text = 'Keep this note';
    }
    const messages = [];
    let activePageId = firstPage.id;
    let workspaceGeneration = 1;
    let shortcutBindings;
    let providerId = 'openai';
    let systemPrompt = '';
    const providers = ['openai', 'claude'].map((id) => ({
      id, presetId: id, name: id, model: 'fixture-' + id, saved: true, endpoint: 'https://example.invalid',
      protocol: 'responses', key: '', keyPreview: 'configured', region: 'cn', timeout: '90', note: '',
    }));
    const publishPages = () => queueMicrotask(() => send({ type: 'event', event: 'session.state',
      data: { pages, activePageId, workspaceGeneration, hasDesktopPages: true } }));
    const send = (data) => events.dispatchEvent(new MessageEvent('message', { data }));
    Object.assign(window, {
      testMessages: messages, fixtureImage: imageUrl, testPages: pages, testPublishPages: publishPages,
      testNewWorkspace: () => { workspaceGeneration++; publishPages(); },
      testUpdateReplies: [],
      testDesktopEvent: (event, data) => send({ type: 'event', event, data }),
      testUpdateBlocks: (pageId, blocks) => send({ type: 'event', event: 'page.blocksUpdated',
        data: { generation: workspaceGeneration, pageId, blocks } }),
    });
    if (location.search === '?explode-crop' || location.search === '?validation-masked') {
      const OriginalImage = window.Image;
      window.Image = class extends OriginalImage {
        set src(value) {
          if (window.testPauseBitmap && value === firstPage.imageUrl) {
            window.testPauseBitmap = false;
            window.testResumeBitmap = () => { super.src = value; };
          } else {
            super.src = value;
          }
        }
        get src() { return super.src; }
      };
    }
    window.chrome ??= {};
    window.chrome.webview = {
      addEventListener: (...args) => events.addEventListener(...args),
      removeEventListener: (...args) => events.removeEventListener(...args),
      postMessageWithAdditionalObjects: (message, files) => {
        if (message.method === 'image.resolveDropPaths') {
          queueMicrotask(() => send({ type: 'rpcResult', id: message.id, ok: true,
            data: { paths: files.map((file) => 'C:/Fixtures/' + file.name) } }));
          return;
        }
        messages.push({ method: 'drop-files', params: { message, fileNames: files.map((file) => file.name) } });
      },
      postMessage: ({ id, method, params }) => {
        if (/^page\.(select|remove|favorite|rename|move|reorder)$/.test(method) && params.generation !== workspaceGeneration)
          throw new Error('Stale or missing gallery generation for ' + method);
        messages.push({ method, params });
        const preferences = () => ({
          language: 'en',
          aiAnalysisEnabled: localStorage.getItem('test-ai-analysis') === 'true',
          workspaceExportAction: localStorage.getItem('test-default') || 'annotated',
          shortcuts: shortcutBindings,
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
            reply({ pages, activePageId: firstPage.id, workspaceGeneration: 1, preferences: preferences(), hasDesktopPages: true, agentSessionActive: validationFixture, groupNotes: validationGroupNotes });
            break;
          case 'agent.complete': {
            if (params.payload.changedSinceSnapshot) {
              queueMicrotask(() => send({ type: 'rpcResult', id, ok: false, error: 'Workspace changed. Retry submission.' }));
              break;
            }
            const target = params.payload.pages[1].annotations[0];
            const issues = [];
            if (!target.text.trim()) issues.push({
              scope: 'page_note', reason: 'empty_text', field: 'text', expected: 'non_empty', actual: 0,
              pageId: 'two', pageIndex: 2, noteId: 'target', noteIndex: 1, noteNumber: 7,
            });
            if (params.payload.groupNotes[1]?.text.length > 10000) issues.push({
              scope: 'group_note', reason: 'group_note_too_long', field: 'text', expected: '<=10000', actual: 10001,
              groupNoteId: 'long', groupNoteIndex: 2,
            });
            if (!issues.length) {
              reply({ annotations: 1 });
              queueMicrotask(() => send({ type: 'event', event: 'agent.state', data: { active: false } }));
              break;
            }
            const failValidation = () => queueMicrotask(() => send({
              type: 'rpcResult', id, ok: false, error: 'Enter annotation text.', errorCode: 'validation_failed',
              errorDetails: { issues },
            }));
            if (window.delayValidation) window.releaseValidation = failValidation;
            else failValidation();
            break;
          }
          case 'ai.getState':
            reply({ defaultProviderId: providerId, defaultSystemPrompt: 'Default prompt', systemPrompt, providers });
            break;
          case 'ai.saveProviders':
            if (window.testRejectProviderSave) {
              queueMicrotask(() => send({ type: 'rpcResult', id, ok: false, error: 'Provider save failed' }));
              break;
            }
            if (params.providers) {
              for (const provider of providers) {
                const profile = params.providers.find(({ id }) => id === provider.id);
                if (profile) provider.model = profile.model;
              }
            }
            providerId = params.defaultProviderId ?? providerId;
            systemPrompt = params.systemPrompt ?? systemPrompt;
            reply({ defaultProviderId: providerId, defaultSystemPrompt: 'Default prompt', systemPrompt, providers });
            break;
          case 'ai.analyze':
            if (window.testDelayAnalysis) window.releaseAnalysis = () => reply({ text: 'Late result' });
            else reply({ text: 'Fixture output' });
            break;
          case 'updates.check':
            window.testUpdateReplies.push(reply);
            break;
          case 'settings.save':
            if (typeof params.aiAnalysisEnabled === 'boolean')
              localStorage.setItem('test-ai-analysis', String(params.aiAnalysisEnabled));
            if (params.workspaceExportAction) localStorage.setItem('test-default', params.workspaceExportAction);
            if (params.shortcuts) shortcutBindings = params.shortcuts;
            reply(preferences());
            break;
          case 'image.import': {
            const name = params.name.replace(/\.png$/, '');
            if (behavior?.firstPage) {
              pages.length = 0;
              workspaceGeneration++;
            }
            addPage(name);
            reply(behavior?.firstPage ? { generation: workspaceGeneration } : {});
            break;
          }
          case 'page.rename':
            pages.find((item) => item.id === params.pageId).name = params.name;
            reply({});
            publishPages();
            break;
          case 'image.updatePage': {
            const blocks = [{ id: 'cropped', source: { x1: 20, y1: 20, x2: 80, y2: 80 },
              dest: { x1: 20, y1: 20, x2: 80, y2: 80 } }];
            if (window.testDelayCrop && !params.layoutPage) window.testCommitCrop = () => reply({ blocks });
            else if (window.testDelayUndo && params.layoutPage) {
              window.testCommitUndo = () => reply({});
              window.testFailUndo = () => send({ type: 'rpcResult', id, ok: false, error: 'Old undo failed' });
            } else reply({});
            break;
          }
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
              send({ type: 'event', event: 'page.favoriteUpdated', data: { ...params } });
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
          case 'page.reorder': {
            const index = pages.findIndex((item) => item.id === params.pageId);
            const [item] = pages.splice(index, 1);
            const clamped = Math.max(0, Math.min(params.targetIndex, pages.length));
            pages.splice(clamped, 0, item);
            reply({ pageId: params.pageId, targetIndex: clamped });
            publishPages();
            break;
          }
          case 'clipboard.readFilePaths':
            reply({ paths: window.testClipboardPaths ?? [] });
            break;
          case 'video.openPath':
            reply({ opened: true });
            break;
          case 'video.previewFeedback':
            reply({ json: JSON.stringify({ schemaVersion: 'video-feedback-1',
              frames: [{ timestampUs: window.testFrame.timestampUs, annotations: params.payload.pages[0].annotations }] }) });
            break;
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
  await t.test('changing update source discards late replies and keeps fresh results from the same snapshot', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    const button = (name) => editor.getByRole('button', { name, exact: true });
    await button('Settings and About').click();
    await button('Diagnostics and About').click();
    const check = button('Check for Updates'), install = button('Update Now');
    const message = editor.locator('.settings-row p');
    const snapshot = (updateSource, update) => editor.evaluate(({ updateSource, update }) => {
      window.testDesktopEvent('session.state', { preferences: { updateSource }, update });
    }, { updateSource, update });
    await check.click();
    await snapshot('github', { status: 'available', updateSource: 'github', canInstall: true, message: 'New GitHub result' });
    await install.waitFor();
    await check.click();
    await editor.evaluate(() => {
      window.testUpdateReplies.shift()({ status: 'upToDate', message: 'Obsolete manual result' });
      window.testDesktopEvent('updates.result', { status: 'failed', updateSource: 'auto', message: 'Obsolete event' });
    });
    await message.filter({ hasText: 'New GitHub result' }).waitFor();
    assert.ok(await check.isDisabled(), 'old completion must not unblock a newer request');
    await editor.evaluate(() => window.testUpdateReplies.shift()({
      status: 'available', updateSource: 'github', canInstall: true, message: 'Latest GitHub result',
    }));
    await message.filter({ hasText: 'Latest GitHub result' }).waitFor();
    await snapshot('github');
    assert.ok(await install.isEnabled(), 'an unchanged source retains a valid result');
    await snapshot('gitee');
    await install.waitFor({ state: 'detached' });
    assert.equal(await message.filter({ hasText: 'Latest GitHub result' }).count(), 0);
    await snapshot('atomgit', { status: 'failed', updateSource: 'atomgit', rateLimited: true, message: 'AtomGit HTTP 429' });
    await button('Check other sources once').click();
    assert.equal(await editor.evaluate(() => window.testMessages.filter(m => m.method === 'updates.check').at(-1).params.autoOnce), true);
    await editor.evaluate(() => window.testUpdateReplies.shift()({
      status: 'upToDate', updateSource: 'atomgit', message: 'Checked with GitHub and Gitee',
    }));
    await message.filter({ hasText: 'Checked with GitHub and Gitee' }).waitFor();
    assert.equal(await button('Check other sources once').count(), 0);
    assert.equal(await editor.locator('.settings-row').filter({ has: check })
      .getByRole('button', { name: 'AtomGit', exact: true }).count(), 1);
  });

  await t.test('desktop video uses decoded timestamps and keeps edits on their own frames', async (t) => {
    const editor = await newPage({ viewport: { width: 1060, height: 710 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    await editor.locator('.artboard').waitFor();
    await editor.evaluate(() => window.testNewWorkspace());
    await editor.evaluate(() => {
      const frame = { ...window.testPages[0], isVideo: true, name: 'test.mp4', timestampUs: 1333667 };
      window.testVideo = { playing: false, seeking: false, available: true, positionMs: 1333, durationMs: 60100, generation: 2 };
      window.testFrame = frame;
      window.testDesktopEvent('session.state', { video: window.testVideo, workspaceGeneration: 2,
        pages: [frame], activePageId: frame.id, hasDesktopPages: true });
    });
    const time = editor.locator('.video-transport code');
    await time.waitFor();
    assert.equal(await time.textContent(), '00:01.333 / 01:00.100');
    assert.equal(await editor.locator('.gallery-strip').count(), 0);
    await editor.locator('.inspector-subbar button').click();
    await editor.locator('.inspector-list textarea').first().fill('Keep the first frame');
    await editor.getByRole('button', { name: 'Forward 1 second' }).click();
    const seek = await editor.evaluate(() => window.testMessages.filter(m => m.method === 'video.transport').at(-1).params);
    assert.deepEqual(seek, { generation: 2, pageId: 'one', action: 'seek', positionMs: 2333, discardPreview: false });
    await editor.evaluate(() => {
      window.testDesktopEvent('session.state', { video: { ...window.testVideo, positionMs: 2333 },
        workspaceGeneration: 2, pages: [window.testFrame, { ...window.testFrame, id: 'next', timestampUs: 2333667 }],
        activePageId: 'next', hasDesktopPages: true });
    });
    await time.filter({ hasText: '00:02.333' }).waitFor();
    assert.equal(await editor.locator('.video-frame-marker').count(), 1);
    await editor.getByRole('button', { name: 'Play', exact: true }).click();
    assert.ok(await editor.evaluate(() => window.testMessages.filter(m => m.method === 'video.transport').at(-1).params.discardPreview));
    await editor.evaluate(() => window.testDesktopEvent('video.state', { ...window.testVideo, playing: true }));
    await editor.locator('.video-surface').waitFor();
    await editor.evaluate(() => window.testDesktopEvent('video.preview', { generation: 2, positionMs: 3000, url: window.fixtureImage }));
    await time.filter({ hasText: '00:03.000' }).waitFor();
    await editor.evaluate(() => window.testDesktopEvent('video.state', { ...window.testVideo, playing: false }));
    await editor.locator('.video-surface').waitFor({ state: 'detached' });
    await editor.evaluate(() => window.testDesktopEvent('video.state', { ...window.testVideo, generation: 1, playing: true }));
    assert.equal(await editor.locator('.video-surface').count(), 0);
    await editor.locator('.video-frame-marker').click();
    const selected = await editor.evaluate(() => window.testMessages.filter(m => m.method === 'page.select').at(-1).params);
    assert.deepEqual(selected, { generation: 2, pageId: 'one', discardPreviewId: 'next' });
    await editor.locator('.workspace-export button[aria-haspopup="menu"]:visible').first().click();
    await editor.getByRole('menuitem', { name: 'View or Export JSON' }).click();
    const preview = editor.locator('.json-preview-pre').filter({ hasText: 'Keep the first frame' });
    await preview.waitFor();
    const feedback = JSON.parse(await preview.textContent());
    assert.equal(feedback.schemaVersion, 'video-feedback-1');
    assert.equal(feedback.frames[0].timestampUs, 1333667);
  });

  await t.test('zooming from actual pixels keeps its direction on very small and very large images', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    const board = editor.locator('.artboard');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    await board.waitFor();
    for (const [width, height] of [[64, 64], [12000, 100]]) {
      await editor.evaluate(({ width, height }) => {
        const image = document.createElement('canvas');
        image.width = width;
        image.height = height;
        Object.assign(window.testPages[0], { width, height, imageUrl: image.toDataURL() });
        window.testNewWorkspace();
      }, { width, height });
      await editor.waitForFunction((w) => document.querySelector('.artboard').style.aspectRatio.startsWith(w + ' /'), width);
      const actual = button('Toggle actual pixel size');
      await actual.click();
      assert.equal((await actual.textContent()).trim(), '100%');
      await button(width < 100 ? 'Zoom Out' : 'Zoom In').click();
      assert.equal((await actual.textContent()).trim(), width < 100 ? '83%' : '120%');
      await board.dispatchEvent('wheel', { ctrlKey: true, deltaY: width < 100 ? -100 : 100 });
      await editor.waitForFunction(() => document.querySelector('.canvas-zoom-pill [aria-label="Toggle actual pixel size"]').textContent.trim() === '100%');
    }
  });

  await t.test('interrupted gallery drags leave page order and keyboard selection alone', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-gallery');
    const thumb = editor.locator('[data-page-id="four"] .gallery-thumb-btn');
    const from = await thumb.boundingBox();
    const to = await editor.locator('[data-page-id="one"]').boundingBox();
    for (const interruption of ['pointercancel', 'blur', 'Escape']) {
      await editor.mouse.move(from.x + from.width / 2, from.y + from.height / 2);
      await editor.mouse.down();
      await editor.mouse.move(to.x, to.y + to.height / 2, { steps: 3 });
      await editor.locator('.gallery-thumb.is-dragging').waitFor();
      if (interruption === 'Escape') await editor.keyboard.press('Escape');
      else await editor.evaluate((type) => window.dispatchEvent(type === 'blur' ? new Event(type) :
        new PointerEvent(type, { pointerId: 1, clientX: 0 })), interruption);
      await editor.mouse.up();
      assert.deepEqual(await editor.evaluate(() => window.testPages.map(({ id }) => id)), ['one', 'two', 'three', 'four']);
    }
    await thumb.press('Enter');
    assert.equal(await thumb.getAttribute('aria-pressed'), 'true');
  });

  await t.test('drag previews never replace the saved page or discard redo before pointerup', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-edits');
    const board = editor.locator('.artboard');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    const dirty = () => editor.evaluate(() => window.testMessages.some(({ method }) => method === 'workspace.changed'));
    await button('Select and Move').click();
    const pin = board.locator('[data-note-id="pin"] .point-pin');
    await pin.waitFor();
    const box = await pin.boundingBox(), x = box.x + box.width / 2, y = box.y + box.height / 2;
    const anchor = board.locator('.annotation-badge-anchor[data-note-id="pin"]');
    const original = await anchor.getAttribute('style');
    const start = async () => {
      await editor.mouse.move(x, y);
      await editor.mouse.down();
      await editor.mouse.move(x + 45, y + 15, { steps: 4 });
      assert.notEqual(await anchor.getAttribute('style'), original);
    };
    await start();
    assert.equal(await dirty(), false, 'live previews must not mark the workspace as edited');
    await editor.keyboard.press('Escape');
    await editor.mouse.up();
    assert.equal(await anchor.getAttribute('style'), original);
    assert.ok(await button('Undo').isDisabled());
    await start();
    await editor.mouse.up();
    assert.ok(await dirty());
    await button('Undo').click();
    await start();
    await editor.mouse.move(x, y);
    await editor.mouse.up();
    assert.ok(await button('Undo').isDisabled(), 'a round trip has no net edit');
    assert.ok(await button('Redo').isEnabled(), 'a round trip preserves redo');

    await editor.mouse.move(x, y);
    await editor.mouse.down();
    await pin.dispatchEvent('pointerup', { pointerId: 1, pointerType: 'mouse', clientX: x + 60, clientY: y });
    await editor.mouse.up();
    assert.notEqual(await anchor.getAttribute('style'), original, 'a final position can arrive without pointermove');
    await button('Undo').click();
    assert.equal(await anchor.getAttribute('style'), original);

    await editor.locator('.explode-btn').click();
    const area = await board.boundingBox();
    const block = board.locator('.explode-block').first();
    const position = await block.getAttribute('style');
    await editor.mouse.move(area.x + area.width * 170 / 960, area.y + area.height * 120 / 480);
    await editor.mouse.down();
    await editor.mouse.move(area.x + area.width / 2, area.y + area.height / 2, { steps: 3 });
    assert.notEqual(await block.getAttribute('style'), position);
    await editor.evaluate(() => window.dispatchEvent(new PointerEvent('pointercancel', { pointerId: 1 })));
    await editor.mouse.up();
    assert.equal(await block.getAttribute('style'), position, 'cancelled component drags cannot commit a move');
    assert.ok(await button('Redo').isEnabled());
  });

  await t.test('point notes stay on a valid pixel when added or dragged to the bottom right edge', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    const board = editor.locator('.artboard');
    await board.waitFor();
    await editor.keyboard.press('p');
    const { x, y, width, height } = await board.boundingBox();
    const point = board.locator('.annotation-badge-anchor').last();
    const pixel = () => point.evaluate(({ style }) =>
      [Math.round(parseFloat(style.left) * 9.6), Math.round(parseFloat(style.top) * 4.8)]);
    await board.dispatchEvent('pointerdown', { pointerId: 1, isPrimary: true, button: 0,
      clientX: x + width - .1, clientY: y + height - .1 });
    assert.deepEqual(await pixel(), [959, 479]);
    await editor.keyboard.press('Escape');
    await editor.mouse.click(x + width / 2, y + height / 2);
    await editor.keyboard.press('Escape');
    await editor.keyboard.press('v');
    const pin = await point.locator('button').boundingBox();
    await editor.mouse.move(pin.x + pin.width / 2, pin.y + pin.height / 2);
    await editor.mouse.down();
    await editor.mouse.move(x + width + 10, y + height + 10, { steps: 4 });
    await editor.mouse.up();
    assert.deepEqual(await pixel(), [959, 479]);
  });

  await t.test('cropping keeps thin notes and the visible edge of a mosaic mask', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    const board = editor.locator('.artboard');
    await board.waitFor();
    await editor.evaluate(() => {
      const page = window.testPages[0];
      page.mosaics = [{ id: 'edge', rect: { x1: 50, y1: 60, x2: 80, y2: 110 }, style: 'pixelate', strength: 8 }];
      page.annotations = [{ id: 'thin', kind: 'region', number: 1, text: 'Align border',
        rect: { x1: 110, y1: 75, x2: 113, y2: 105 } }];
      window.testNewWorkspace();
    });
    await board.locator('.box-annotation-rect').waitFor();
    await editor.getByRole('button', { name: 'Crop', exact: true }).click();
    await editor.getByRole('button', { name: 'Apply Crop', exact: true }).click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    await editor.keyboard.press('v');
    for (const selector of ['.mosaic-region-outline', '.box-annotation-rect']) {
      const item = board.locator(selector);
      assert.equal(await item.count(), 1, selector);
      assert.ok(Math.abs(await item.evaluate(el => parseFloat(el.style.width)) * 806 / 100 - 3) < .01);
    }
  });

  await t.test('a completed native crop survives Settings and keeps only valid OCR through undo and redo', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-crop');
    const board = editor.locator('.artboard');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    const save = async () => {
      const count = await editor.evaluate(() => window.testMessages.length);
      await editor.keyboard.press('Control+s');
      await editor.waitForFunction(start => window.testMessages.slice(start).some(m => m.method === 'file.saveProject'), count);
      return editor.evaluate(start => window.testMessages.slice(start)
        .find(m => m.method === 'file.saveProject').params.payload.pages[0], count);
    };
    await board.waitFor();
    await editor.evaluate(() => {
      const current = window.testPages[0];
      current.annotations = [
        { id: 'edge', number: 1, kind: 'region', text: 'Keep edge note', ocrtext: 'partial secret',
          rect: { x1: 55, y1: 60, x2: 110, y2: 90 } },
        { id: 'middle', number: 2, kind: 'region', text: 'Keep inner note', ocrtext: 'still visible',
          rect: { x1: 360, y1: 130, x2: 440, y2: 200 } },
      ];
      window.testDelayCrop = true;
      window.testNewWorkspace();
    });
    await board.locator('[data-note-id="edge"]').first().waitFor();
    await button('Crop').click();
    await button('Apply Crop').click();
    await editor.waitForFunction(() => window.testCommitCrop);
    await button('Settings and About').click();
    await board.waitFor({ state: 'detached' });
    await editor.evaluate(() => window.testCommitCrop());
    await button('Back to Workspace').click();
    await board.waitFor();
    assert.equal(await board.evaluate(el => el.style.aspectRatio), '806 / 404');
    const cropped = await save();
    assert.deepEqual(cropped.annotations.map(note => [note.text, note.ocrtext]),
      [['Keep edge note', ''], ['Keep inner note', 'still visible']]);
    await button('Undo').click();
    assert.equal((await save()).annotations[0].ocrtext, 'partial secret');
    await button('Redo').click();
    const layout = await editor.evaluate(() => window.testMessages.filter(m =>
      m.method === 'image.updatePage' && m.params.layoutPage).at(-1).params.layoutPage);
    assert.equal(layout.annotations[0].ocrtext, '', 'redo explicitly clears the previous native OCR value');

    await editor.evaluate(() => {
      const current = window.testPages[0];
      current.mosaics = [{ id: 'mask', rect: current.annotations[1].rect, style: 'pixelate', strength: 8 }];
      current.blocks[0].dest = { x1: 250, y1: 150, x2: 350, y2: 230 };
      window.testCommitCrop = null;
      window.testNewWorkspace();
    });
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '960 / 480');
    await button('Crop').click();
    await button('Apply Crop').click();
    await editor.waitForFunction(() => window.testCommitCrop);
    await button('Settings and About').click();
    await button('Back to Workspace').click();
    assert.ok(await button('Crop').isDisabled(), 'the remounted view cannot start a competing crop');
    await editor.evaluate(() => window.testCommitCrop());
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    const flattened = await save();
    assert.deepEqual(flattened.mosaics, []);
    assert.ok(flattened.annotations.every(note => !note.ocrtext), 'baked masks must not leave recoverable OCR text');
  });

  await t.test('interrupted crop and pan gestures restore the exact last committed position', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    const board = editor.locator('.artboard');
    await editor.getByRole('button', { name: 'Crop', exact: true }).click();
    const crop = board.locator('.crop-window');
    const drag = async (pan, interruption) => {
      const view = pan ? board : crop;
      const before = await view.getAttribute('style');
      const { x, y, width, height } = await crop.boundingBox();
      await editor.mouse.move(x + width / 2, y + height / 2);
      const button = pan ? 'middle' : 'left';
      await editor.mouse.down({ button });
      await editor.mouse.move(x + width / 2 + 26, y + height / 2 + 13, { steps: 4 });
      assert.notEqual(await view.getAttribute('style'), before);
      if (interruption === 'Escape') await editor.keyboard.press('Escape');
      else if (interruption === 'blur') await editor.evaluate(() => window.dispatchEvent(new Event('blur')));
      else if (interruption === 'lostpointercapture') {
        const target = pan ? editor.locator('.canvas-stage-wrap') : crop;
        await target.evaluate(el => el.releasePointerCapture(1));
        await editor.mouse.move(x + width / 2 + 32, y + height / 2 + 20);
      } else if (interruption) {
        await editor.evaluate(() => window.dispatchEvent(new PointerEvent('pointercancel', { pointerId: 1 })));
      }
      await editor.mouse.up({ button });
      if (interruption) assert.equal(await view.getAttribute('style'), before, button + ' ' + interruption);
    };
    await drag(false, null); // A cancelled move must retain the earlier custom crop, not reset to the inset.
    for (const interruption of ['pointercancel', 'lostpointercapture', 'blur', 'Escape']) {
      await drag(false, interruption);
      await drag(true, interruption);
    }
    assert.ok(await editor.getByRole('button', { name: 'Undo', exact: true }).isDisabled());
  });

  await t.test('bitmap redo closes only the stale crop rectangle and a rejected redo preserves it', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-crop');
    const button = name => editor.getByRole('button', { name, exact: true });
    const crop = editor.locator('.crop-window');
    await button('Crop').click();
    await button('Apply Crop').click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    await button('Undo').click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '960 / 480');
    await button('Crop').click();
    const before = await crop.getAttribute('style');
    await editor.evaluate(() => { window.testDelayUndo = true; });
    await button('Redo').click();
    await editor.waitForFunction(() => window.testFailUndo);
    await editor.evaluate(() => window.testFailUndo());
    await editor.getByText('Old undo failed').waitFor();
    assert.equal(await crop.getAttribute('style'), before);
    await editor.evaluate(() => { window.testDelayUndo = false; });
    await button('Redo').click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    assert.equal(await crop.count(), 0, 'old crop would extend beyond the restored image');
    await button('Crop').click();
    await crop.waitFor();
    await button('Apply Crop').click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '678 / 340');
  });

  await t.test('locked crops resize from both vertical handles while keeping the opposite edge fixed', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    await editor.getByRole('button', { name: 'Crop', exact: true }).click();
    await editor.getByRole('button', { name: '1:1', exact: true }).click();
    const crop = editor.locator('.crop-window');
    for (const edge of ['n', 's']) {
      const before = await crop.boundingBox();
      const handle = await crop.locator('.handle-' + edge).boundingBox();
      const x = handle.x + handle.width / 2, y = handle.y + handle.height / 2;
      await editor.mouse.move(x, y);
      await editor.mouse.down();
      await editor.mouse.move(x, y + (edge === 'n' ? 50 : -50), { steps: 4 });
      await editor.mouse.up();
      const after = await crop.boundingBox();
      assert.ok(Math.abs(before.height - after.height - 50) < 2, edge);
      assert.ok(Math.abs(after.width - after.height) < 1);
      const fixed = (box) => edge === 'n' ? box.y + box.height : box.y;
      assert.ok(Math.abs(fixed(before) - fixed(after)) < 1);
    }
  });

  await t.test('analysis cancellation protects pending image preparation and ignores late results', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 } });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?analysis-stop');
    await editor.locator('.analyze-cta').click();
    await editor.locator('.analysis-preview-box img').waitFor();
    const start = editor.getByRole('button', { name: 'Run AI Analysis Again' });
    const stop = editor.getByRole('button', { name: 'Stop Analysis' });
    const output = editor.getByRole('textbox', { name: /revision checklist/i });
    const requests = () => editor.evaluate(() => window.testMessages.map(({ method }) => method)
      .filter((method) => method === 'ai.analyze' || method === 'ai.cancel'));

    // Hold the next bitmap load until the user has already stopped the run.
    await editor.evaluate(() => {
      const OriginalImage = window.Image;
      window.Image = class extends OriginalImage {
        set src(value) {
          window.Image = OriginalImage;
          window.finishImage = () => new Promise((resolve) => {
            this.addEventListener('load', () => requestAnimationFrame(() => resolve()), { once: true });
            super.src = value;
          });
        }
      };
    });
    await start.click();
    await editor.waitForFunction(() => !!window.finishImage);
    await stop.click();
    await editor.evaluate(() => window.finishImage());
    assert.deepEqual(await requests(), []);

    await editor.evaluate(() => { window.testDelayAnalysis = true; });
    await start.click();
    await editor.waitForFunction(() => !!window.releaseAnalysis);
    await stop.click();
    await editor.evaluate(() => { window.testDelayAnalysis = false; });
    await start.click();
    await editor.waitForFunction(() => document.querySelector('.analysis-textarea')?.value === 'Fixture output');
    await editor.evaluate(() => window.releaseAnalysis());
    assert.deepEqual(await requests(), ['ai.analyze', 'ai.cancel', 'ai.analyze']);
    const [oldRun, cancel, nextRun] = await editor.evaluate(() => window.testMessages
      .filter(m => m.method === 'ai.analyze' || m.method === 'ai.cancel').map(m => m.params.runId));
    assert.equal(typeof oldRun, 'number');
    assert.equal(cancel, oldRun);
    assert.notEqual(nextRun, oldRun);
    assert.equal(await output.inputValue(), 'Fixture output');
    assert.deepEqual(await editor.evaluate(() => window.testMessages.filter(({ method }) => method === 'ai.analyze')
      .map(({ params: { payload } }) => [payload.generation, payload.changedSinceSnapshot])), [[1, false], [1, false]]);

    await editor.evaluate(() => {
      window.testPages[0].imageUrl = 'data:image/png;base64,AAAA';
      window.testNewWorkspace();
    });
    await editor.locator('.analysis-preview-box [role="alert"]').waitFor();
    assert.equal(await editor.locator('.analysis-preview-box img').count(), 0);
    await start.click();
    await editor.locator('.toast').filter({ hasText: /could not apply brush or mosaic edits.*Fixture/i }).waitFor();
    await start.waitFor();
    assert.deepEqual(await requests(), ['ai.analyze', 'ai.cancel', 'ai.analyze']);

    await editor.evaluate(() => {
      window.testPages.length = 0;
      window.testNewWorkspace();
    });
    await editor.locator('.workspace-empty').waitFor();
    await editor.keyboard.press('Control+2');
    await editor.getByRole('button', { name: 'Settings and About', exact: true }).click();
    await editor.getByRole('button', { name: 'Back to Workspace' }).click();
    await editor.locator('.workspace-empty').waitFor();
  });

  await page.addInitScript(mockBridge);

  await page.goto(url);
  const dockExport = page.locator('.workspace-export').filter({ has: page.locator('.copy-cta') });
  const inspectorExport = page.locator('.inspector-footer .workspace-export');
  await dockExport.getByRole('button', { name: 'Copy Annotated Image' }).waitFor();
  if (!(await inspectorExport.count())) await page.locator('.inspector-toggle-btn').click();
  for (const [index, area] of [dockExport, inspectorExport].entries()) {
    await area.getByRole('button', { name: 'Copy Annotated Image' }).click();
    await page.waitForFunction((count) => window.testMessages.filter(({ method, params }) =>
      method === 'clipboard.copyImage' && params.page?.id === 'one' && params.generation === 1).length === count, index + 1);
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
    method === 'clipboard.copyFeedbackBundle' && params.payload?.pages?.[0]?.id === 'one' && params.payload.generation === 1));

  await page.reload();
  await dockExport.getByRole('button', { name: 'Copy JSON & Original Image' }).waitFor();
  if (!(await inspectorExport.count())) await page.locator('.inspector-toggle-btn').click();
  await inspectorExport.getByRole('button', { name: 'Copy JSON & Original Image' }).waitFor();
  await dockExport.locator('button').last().click();
  await page.getByRole('menuitemradio', { name: 'Save Project' }).click();
  await inspectorExport.getByRole('button', { name: 'Save Project' }).waitFor();
  const analysisButtons = page.getByRole('button', { name: 'AI Analysis', exact: true });
  const settingsButton = page.getByRole('button', { name: 'Settings and About', exact: true });
  const labsTab = page.getByRole('button', { name: 'Labs', exact: true });
  const analysisSwitch = page.getByRole('switch', { name: 'AI Analysis' });
  const backToWorkspace = page.getByRole('button', { name: 'Back to Workspace' });
  assert.equal(await analysisButtons.count(), 0);
  assert.equal(await page.locator('.analyze-cta').count(), 0);
  await page.keyboard.press('Control+2');
  await inspectorExport.getByRole('button', { name: 'Save Project' }).waitFor();
  assert.equal(await page.evaluate(() => window.testMessages.some(({ method }) => method.startsWith('ai.'))), false);
  await settingsButton.click();
  await labsTab.click();
  assert.equal(await analysisSwitch.getAttribute('aria-checked'), 'false');
  assert.equal(await page.getByRole('heading', { name: 'Model Providers' }).count(), 0);
  await analysisSwitch.click();
  await page.getByRole('heading', { name: 'Model Providers' }).waitFor();
  await page.evaluate(() => { window.testRejectProviderSave = true; });
  const setDefault = page.getByRole('button', { name: 'Set as Default' });
  await setDefault.click();
  await toast.getByText('Provider save failed').waitFor();
  assert.equal(await page.evaluate(() => window.testMessages.find(({ method }) => method === 'ai.saveProviders')
    .params.providers), undefined);
  await page.getByRole('button', { name: 'Edit', exact: true }).first().click();
  const model = page.locator('#cfg-model');
  await model.fill('retry-model');
  const saveProfile = page.getByRole('button', { name: 'Save Configuration' });
  await saveProfile.click();
  await page.waitForFunction(() => window.testMessages.filter(({ method }) => method === 'ai.saveProviders').length === 2);
  assert.equal(await model.inputValue(), 'retry-model');
  await toast.getByText('Provider save failed').waitFor();
  await page.evaluate(() => { window.testRejectProviderSave = false; });
  await saveProfile.click();
  await page.locator('.provider-list').getByText('retry-model', { exact: true }).waitFor();
  await backToWorkspace.click();
  await page.reload();
  await page.locator('.analyze-cta').waitFor();
  if (!(await inspectorExport.count())) await page.locator('.inspector-toggle-btn').click();
  await page.locator('.inspector-footer').getByRole('button', { name: 'AI Analysis', exact: true }).waitFor();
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
  await settingsButton.click();
  await labsTab.click();
  await analysisSwitch.click();
  await backToWorkspace.click();
  assert.equal(await page.locator('.analyze-cta').count(), 0);
  assert.equal(await analysisButtons.count(), 0);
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
  await gallery.locator('[data-page-id="Dropped"]').click({ button: 'right' });
  await page.getByRole('menuitem', { name: 'Rename page' }).click();
  await page.getByRole('textbox', { name: 'Rename page' }).fill('Renamed fixture');
  await page.getByRole('button', { name: 'Save name' }).click();
  await gallery.locator('[data-page-id="Dropped"]').click({ button: 'right' });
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

    await t.test('a delayed read cannot paste into a replacement workspace, even with reused page IDs', async () => {
      await page.reload();
      await page.locator('.gallery-thumb-btn').first().waitFor();
      await page.evaluate(() => {
        const read = FileReader.prototype.readAsDataURL;
        FileReader.prototype.readAsDataURL = function (blob) {
          FileReader.prototype.readAsDataURL = read;
          window.resumeImport = () => new Promise((resolve) => {
            this.addEventListener('loadend', resolve, { once: true });
            read.call(this, blob);
          });
        };
      });
      await page.evaluate(dispatch, { files: [svgFile, broken], paste: true });
      await page.waitForFunction(() => window.resumeImport);
      await page.evaluate(() => window.testNewWorkspace());
      await page.evaluate(() => window.resumeImport());
      // A subsequent valid import also serves as a completion barrier.
      await page.evaluate(dispatch, { files: [{ ...svgFile, name: 'fresh.svg' }] });
      await page.waitForFunction(() => window.testPages.some(p => p.name === 'fresh.svg'));
      assert.deepEqual(await page.evaluate(() => window.testMessages
        .filter(m => ['image.import', 'clipboard.pasteImage'].includes(m.method))
        .map(m => [m.params.name, m.params.generation])), [['fresh.svg', 2]]);
    });

    await t.test('first import transfers the batch to its confirmed workspace and rejects late state', async () => {
      await start({ files: [svgFile, { ...svgFile, name: 'next.svg' }], responses: [{ firstPage: true }, {}] });
      await check({ names: [svgFile.name, 'next.svg'], pageCount: 2 });
      await page.evaluate(() => {
        window.testDesktopEvent('session.state', { workspaceGeneration: 1, pages: [], hasDesktopPages: false });
      });
      await page.evaluate(dispatch, { files: [{ ...svgFile, name: 'last.svg' }] });
      await page.waitForFunction(() => window.testPages.length === 3);
      assert.deepEqual(await page.evaluate(() => window.testMessages.filter(m => m.method === 'image.import')
        .map(m => m.params.generation)), [1, 2, 2]);
    });

    await t.test('browser paste uses the existing image import path', async (t) => {
      const web = await newPage({ locale: 'en' });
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
  await t.test('favorites toggle without selecting and cards keep authored order', async () => {
    const gallery = page.locator('.gallery-strip');
    const names = () => gallery.locator('.gallery-thumb-btn > span:first-child').allTextContents();
    // Favorites are a per-card marker now; order stays as authored (no auto-grouping).
    assert.deepEqual(await names(), ['Fixture', 'two', 'three', 'four']);
    await gallery.getByRole('button', { name: 'Favorite four', exact: true }).click({ timeout: 2500 });
    await gallery.getByRole('button', { name: 'Favorite two', exact: true }).press('Space');
    assert.deepEqual(await names(), ['Fixture', 'two', 'three', 'four']);
    assert.equal(await gallery.locator('.gallery-thumb-btn.active > span').first().textContent(), 'Fixture');
    await gallery.getByRole('button', { name: 'Unfavorite four', exact: true }).press('Enter');
    assert.deepEqual(await names(), ['Fixture', 'two', 'three', 'four']);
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
    assert.deepEqual(await names(), ['Fixture', 'two', 'three', 'four']);
    const favorite = gallery.getByRole('button', { name: 'Unfavorite two', exact: true });
    assert.equal(await favorite.evaluate((button) => document.activeElement === button), true);

    // The removed ellipsis button is replaced by a right-click context menu.
    await gallery.locator('[data-page-id="two"]').click({ button: 'right' });
    await page.getByRole('menuitem', { name: 'Move earlier' }).click();
    await gallery.locator('[data-page-id="two"]').click({ button: 'right' });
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

  await t.test('cards reorder by drag and delete from the context menu', async () => {
    await page.goto(url + '?explode-gallery');
    const gallery = page.locator('.gallery-strip');
    const names = () => gallery.locator('.gallery-thumb-btn > span:first-child').allTextContents();
    await gallery.locator('[data-page-id="four"]').waitFor();
    assert.deepEqual(await names(), ['Fixture', 'two', 'three', 'four']);

    const fourThumb = gallery.locator('[data-page-id="four"]');
    const oneThumb = gallery.locator('[data-page-id="one"]');
    const fb = await fourThumb.boundingBox();
    const oneBox = await oneThumb.boundingBox();
    await page.mouse.move(fb.x + fb.width / 2, fb.y + fb.height / 2);
    await page.mouse.down();
    await page.mouse.move(oneBox.x - 12, fb.y + fb.height / 2, { steps: 10 });
    await page.mouse.up();
    await page.waitForFunction(() => window.testMessages.some(({ method, params }) =>
      method === 'page.reorder' && params.pageId === 'four' && params.targetIndex === 0));
    await page.waitForFunction(() => {
      const first = document.querySelector('.gallery-strip .gallery-thumb-btn > span:first-child');
      return first?.textContent === 'four';
    });
    assert.deepEqual(await names(), ['four', 'Fixture', 'two', 'three']);

    await gallery.locator('[data-page-id="two"]').click({ button: 'right' });
    await page.getByRole('menuitem', { name: 'Remove two' }).click();
    await page.getByRole('button', { name: 'Confirm removal' }).click();
    await gallery.locator('[data-page-id="two"]').waitFor({ state: 'detached' });
  });

  await t.test('mixed video+image drop opens the video path and skips images', async () => {
    await page.goto(url);
    await page.locator('.gallery-strip').waitFor();
    await page.evaluate(() => {
      const video = new File(['video'], 'clip.mp4', { type: 'video/mp4' });
      const image = new File(['img'], 'photo.png', { type: 'image/png' });
      const transfer = new DataTransfer();
      transfer.items.add(video);
      transfer.items.add(image);
      document.body.dispatchEvent(new DragEvent('dragover', { dataTransfer: transfer, bubbles: true, cancelable: true }));
      document.body.dispatchEvent(new DragEvent('drop', { dataTransfer: transfer, bubbles: true, cancelable: true }));
    });
    await page.waitForFunction(() => window.testMessages.some(({ method, params }) =>
      method === 'drop-files' && params.fileNames?.length === 2));
    assert.equal(await page.evaluate(() => window.testMessages.some(({ method }) => method === 'image.import')), false);
  });

  await t.test('Ctrl+V opens a copied video in the empty workbench', async () => {
    await page.goto(url);
    await page.locator('.gallery-strip').waitFor();
    const videoPath = 'C:\\Example\\clip.mp4';
    await page.evaluate((path) => {
      window.testPages.splice(0);
      window.testNewWorkspace();
      window.testClipboardPaths = [path];
    }, videoPath);
    await page.locator('.workspace-empty').waitFor();
    await page.evaluate(() => {
      document.body.dispatchEvent(new ClipboardEvent('paste', { bubbles: true, cancelable: true }));
    });
    await page.waitForFunction((path) => window.testMessages.some(({ method, params }) =>
      method === 'video.openPath' && params.path === path), videoPath);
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
    assert.equal(await explode.getAttribute('aria-pressed'), 'true');
    assert.match(await page.getByRole('button', { name: 'Box Annotation', exact: true }).getAttribute('class'), /active/);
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

  await t.test('brush and highlighter strokes stay visible above committed strokes before pointerup', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    const board = editor.locator('.artboard');
    await board.waitFor();
    await editor.getByRole('button', { name: 'Brush', exact: true }).click();
    const box = await board.boundingBox();
    const x = box.x + box.width / 3, y = box.y + box.height / 3;
    await editor.mouse.click(x, y);
    const composite = board.locator('.artboard-composite');
    await composite.waitFor();
    const settings = editor.getByRole('region', { name: 'Brush Options' });
    const brush = board.locator('.brush-svg-layer');
    for (const [tool, opacity, offset] of [['Highlighter', '0.38', 20], ['Brush', '1', 40]]) {
      await settings.getByRole('button', { name: tool, exact: true }).click();
      await editor.mouse.move(x, y + offset);
      await editor.mouse.down();
      await brush.locator('path').waitFor();
      assert.equal(await brush.locator('path').getAttribute('stroke-opacity'), opacity);
      assert.match(await brush.locator('path').getAttribute('d'), /L/, 'single-point preview must have a visible cap');
      await editor.mouse.move(x + 55, y + offset, { steps: 5 });
      assert.match(await brush.locator('path').getAttribute('d'), /Q/);
      const levels = await board.evaluate((element) => ['.brush-svg-layer', '.artboard-composite']
        .map((selector) => Number(getComputedStyle(element.querySelector(selector)).zIndex)));
      assert.ok(await composite.isVisible() && levels[0] > levels[1]);
      await editor.mouse.up();
      await brush.waitFor({ state: 'detached' });
    }
  });

  await t.test('editing a note is one undo step and cancelling an empty box cannot revive it', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?embedded-note');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    const body = editor.locator('.note-card .note-body-btn');
    const input = editor.locator('.note-card textarea');
    await body.click();
    await input.fill('Updated');
    await input.pressSequentially(' text');
    await input.blur();
    await button('Undo').click();
    assert.equal(await body.textContent(), 'Review the logo');
    assert.ok(await button('Undo').isDisabled());
    await button('Redo').click();
    assert.equal(await body.textContent(), 'Updated text');
    await button('Undo').click();
    await body.click();
    await input.fill('Temporary');
    await input.fill('Review the logo');
    await input.blur();
    assert.ok(await button('Undo').isDisabled());
    assert.ok(await button('Redo').isEnabled(), 'restoring the original text keeps the redo branch');
    await body.click();
    await input.fill('New branch');
    await input.blur();
    assert.ok(await button('Redo').isDisabled());
    await button('Box Annotation').click();
    const board = editor.locator('.artboard');
    const b = await board.boundingBox();
    const draw = async () => {
      await editor.mouse.move(b.x + 40, b.y + 45);
      await editor.mouse.down();
      await editor.mouse.move(b.x + 125, b.y + 105, { steps: 4 });
      await editor.mouse.up();
    };
    await draw();
    await input.press('Escape');
    assert.equal(await body.count(), 1);
    await button('Undo').click();
    assert.equal(await body.textContent(), 'Review the logo');
    assert.equal(await body.count(), 1);
    await draw();
    await input.press('Escape');
    assert.ok(await button('Redo').isEnabled(), 'discarding a new empty draft keeps the redo branch');
    await draw();
    await input.fill('Typed with creation');
    await input.blur();
    await button('Undo').click();
    assert.equal(await body.count(), 1);
    await button('Redo').click();
    assert.equal(await body.last().textContent(), 'Typed with creation');
  });

  await t.test('canvas history survives Settings, skips removed pages and resets on a new workspace', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-interactions');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    const board = editor.locator('.artboard');
    const canvas = board.locator('.artboard-composite');
    const settingsRoundTrip = async () => {
      await button('Settings and About').click();
      await button('Back to Workspace').click();
      await board.waitFor();
    };
    await button('Brush').click();
    const box = await board.boundingBox();
    await editor.mouse.move(box.x + box.width / 4, box.y + box.height / 2);
    await editor.mouse.down();
    // A fast swipe may reach pointerup before the browser delivers another pointermove.
    await board.evaluate((el) => {
      const bounds = el.getBoundingClientRect();
      el.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 1, pointerType: 'mouse',
        clientX: bounds.left + bounds.width * 0.75, clientY: bounds.top + bounds.height / 2 }));
    });
    await editor.mouse.up();
    await canvas.waitFor();
    const middle = () => canvas.evaluate((el) => Array.from(el.getContext('2d').getImageData(480, 240, 1, 1).data));
    const ink = await middle();
    assert.notDeepEqual(ink, [215, 150, 68, 255]);
    await settingsRoundTrip();
    await button('Undo').click();
    await canvas.waitFor({ state: 'hidden' });
    await settingsRoundTrip();
    await button('Redo').click();
    await canvas.waitFor();
    assert.deepEqual(await middle(), ink);

    const thumb = (id) => editor.locator('[data-page-id="' + id + '"] .gallery-thumb-btn');
    await thumb('two').click();
    await button('Brush').click();
    await board.click();
    await canvas.waitFor();
    await thumb('one').click();
    await editor.evaluate(() => {
      window.testPages.splice(1, 1);
      window.testPublishPages();
    });
    await thumb('two').waitFor({ state: 'detached' });
    await button('Undo').click();
    await canvas.waitFor({ state: 'hidden' });
    assert.equal(await button('Undo').isDisabled(), true);
    assert.equal(await button('Redo').isEnabled(), true);
    await editor.evaluate(() => window.testNewWorkspace());
    await editor.waitForFunction(() => !!document.querySelector('.artboard') &&
      [...document.querySelectorAll('button')].some((el) => el.getAttribute('aria-label') === 'Redo' && el.disabled));
    assert.equal(await button('Undo').isDisabled(), true);
    assert.equal(await button('Redo').isDisabled(), true);
  });

  await t.test('dropped images can be resized, exported, cropped and restored', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en', deviceScaleFactor: 2 });
    t.after(() => editor.close());
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?embedded-note');
    const board = editor.locator('.artboard');
    const images = board.locator('.artboard-embedded-image');
    const outline = board.locator('.embedded-image-outline');
    await board.waitFor();
    const box = await board.boundingBox();
    const drop = (type, { x = box.x + box.width / 2, y = box.y + box.height / 2, alt = false, name = 'logo.png' } = {}) =>
      editor.evaluate(async ({ type, x, y, alt, name }) => {
        const canvas = document.createElement('canvas');
        canvas.width = 120; canvas.height = 60;
        const context = canvas.getContext('2d');
        context.fillStyle = '#14ba68'; context.fillRect(0, 0, 120, 60);
        const blob = await new Promise((resolve) => canvas.toBlob(resolve));
        const transfer = new DataTransfer();
        transfer.items.add(name.endsWith('.heic') ? new File(['unsupported'], name, { type: 'image/heic' }) :
          new File([blob], name, { type: name.endsWith('.json') ? 'application/json' : 'image/png' }));
        document.elementFromPoint(x, y).dispatchEvent(new DragEvent(type, {
          bubbles: true, cancelable: true, clientX: x, clientY: y, altKey: alt, dataTransfer: transfer,
        }));
      }, { type, x, y, alt, name });
    await drop('dragenter', { name: 'project.edithere-web.json' });
    assert.equal(await editor.locator('.image-drop-overlay').count(), 0);
    await drop('dragleave');
    await drop('dragenter');
    await editor.locator('.image-drop-embed.is-active').waitFor();
    await editor.keyboard.press('Escape');
    await editor.locator('.image-drop-overlay').waitFor({ state: 'detached' });
    await drop('dragleave');
    await drop('dragenter', { alt: true });
    await editor.locator('.image-drop-top.is-active').waitFor();
    await drop('dragover');
    await editor.locator('.image-drop-embed.is-active').waitFor();
    await drop('drop', { name: 'logo.heic' });
    await editor.getByText('This image format is unsupported by the browser.', { exact: false }).waitFor();
    await drop('drop');
    await images.waitFor();
    assert.equal(await editor.locator('.gallery-thumb-btn').count(), 1);
    assert.equal(await outline.locator('.embedded-image-handle').count(), 8);
    const card = editor.locator('.note-card').filter({ hasText: 'logo.png' });
    const pin = board.locator('.embedded-note-pin');
    await card.waitFor();
    assert.equal(await card.locator('.note-num').textContent(), await pin.textContent());
    await card.locator('.note-body-btn').click();
    await card.locator('textarea').fill('Keep the logo');
    await card.locator('textarea').press('Escape');
    await editor.mouse.click(box.x + box.width / 5, box.y + box.height / 4);
    await outline.waitFor({ state: 'detached' });
    await editor.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
    await outline.waitFor();
    await editor.keyboard.press('Control+s');
    await editor.waitForFunction(() => window.testMessages.some(({ method }) => method === 'file.saveProject'));
    const saved = await editor.evaluate(() => window.testMessages.find(({ method }) => method === 'file.saveProject').params.payload.pages[0]);
    assert.equal(saved.embeddedImages[0].sourcePath, 'C:/Fixtures/logo.png');
    const savedNote = saved.annotations.find(note => note.embeddedImageId === saved.embeddedImages[0].id);
    assert.equal(savedNote.text, 'Keep the logo');
    assert.deepEqual(savedNote.rect, saved.embeddedImages[0].rect);
    assert.equal(saved.redactedPngBase64, undefined);
    const resize = async (handle, dx, dy, shift) => {
      const corner = await outline.locator(`[data-embed-handle="${handle}"]`).boundingBox();
      const x = corner.x + corner.width / 2, y = corner.y + corner.height / 2;
      if (shift) await editor.keyboard.down('Shift');
      await editor.mouse.move(x, y);
      await editor.mouse.down();
      await editor.mouse.move(x + dx, y + dy, { steps: 4 });
      await editor.mouse.up();
      if (shift) await editor.keyboard.up('Shift');
    };
    const initial = await images.boundingBox();
    await resize('e', 45, 0, false);
    const stretched = await images.boundingBox();
    assert.ok(stretched.width > initial.width + 40);
    assert.ok(Math.abs(stretched.height - initial.height) < 1);
    await resize('se', 22, 47, true);
    const scaled = await images.boundingBox();
    assert.ok(Math.abs(scaled.width / scaled.height - 2) < .02);
    await editor.keyboard.press('Backspace');
    await images.waitFor({ state: 'detached' });
    await card.waitFor({ state: 'detached' });
    await editor.evaluate(() => { window.testMessages.length = 0; });
    await editor.keyboard.press('Control+s');
    await editor.waitForFunction(() => window.testMessages.some(({ method }) => method === 'file.saveProject'));
    const removed = await editor.evaluate(() => window.testMessages.find(({ method }) =>
      method === 'file.saveProject').params.payload.pages[0]);
    assert.deepEqual(removed.embeddedImages, []);
    assert.ok(Array.isArray(removed.annotations) && !removed.annotations.some(note => note.embeddedImageId));
    await editor.keyboard.press('Control+z');
    await images.waitFor();
    assert.equal(await card.locator('.note-body-btn').textContent(), 'Keep the logo');
    await editor.keyboard.press('Meta+Shift+z');
    await images.waitFor({ state: 'detached' });
    await editor.keyboard.press('Meta+z');
    await images.waitFor();

    await card.locator('.note-body-btn').click();
    await card.locator('textarea').fill('');
    await card.locator('textarea').press('Escape');
    await outline.waitFor();
    await editor.getByRole('button', { name: 'Hide Annotations', exact: true }).click();
    await pin.waitFor({ state: 'detached' });
    await outline.waitFor({ state: 'detached' });
    assert.equal(await images.count(), 1);
    await editor.keyboard.press('Control+c');
    await editor.waitForFunction(() => window.testMessages.some(({ method, params }) => method === 'clipboard.copyImage' && params.pngBase64));
    const exported = await editor.evaluate(async () => {
      const image = new Image();
      image.src = 'data:image/png;base64,' + window.testMessages.find(({ method, params }) =>
        method === 'clipboard.copyImage' && params.pngBase64).params.pngBase64;
      await image.decode();
      const canvas = document.createElement('canvas');
      canvas.width = image.naturalWidth; canvas.height = image.naturalHeight;
      const ctx = canvas.getContext('2d');
      ctx.drawImage(image, 0, 0);
      return [...ctx.getImageData(480, 240, 1, 1).data];
    });
    assert.deepEqual(exported, [20, 186, 104, 255]);
    await editor.getByRole('button', { name: 'Show Annotations', exact: true }).click();
    await editor.getByRole('button', { name: 'Crop', exact: true }).click();
    const corner = await board.locator('.crop-window .handle-se').boundingBox();
    await editor.mouse.move(corner.x + corner.width / 2, corner.y + corner.height / 2);
    await editor.mouse.down();
    await editor.mouse.move(box.x + box.width / 2, box.y + box.height * .8, { steps: 4 });
    await editor.mouse.up();
    await editor.getByRole('button', { name: 'Apply Crop', exact: true }).click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio !== '960 / 480');
    assert.ok(parseFloat(await images.locator('img').evaluate(img => img.style.width)) > 100);
    await editor.keyboard.press('Control+z');
    assert.equal(await images.locator('img').evaluate(img => img.style.width), '100%');

    await editor.keyboard.press('v');
    await editor.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
    await outline.waitFor();
    const rotate = async (degrees, snap) => {
      const layer = await outline.boundingBox();
      const handle = await outline.locator('[data-embed-handle="rotate"]').boundingBox();
      const {x,y} = { x:handle.x+handle.width/2, y:handle.y+handle.height/2 };
      const cx = layer.x+layer.width/2, cy = layer.y+layer.height/2, dx = x-cx, dy = y-cy;
      const angle = degrees*Math.PI/180;
      await editor.mouse.move(x,y);
      if(snap) await editor.keyboard.down('Shift');
      await editor.mouse.down();
      await editor.mouse.move(cx+dx*Math.cos(angle)-dy*Math.sin(angle),cy+dx*Math.sin(angle)+dy*Math.cos(angle),{steps:5});
      const value = Number((await outline.locator('.embedded-image-angle').textContent()).slice(0,-1));
      await editor.mouse.up();
      if(snap) await editor.keyboard.up('Shift');
      return value;
    };
    const freeAngle = await rotate(32,false);
    assert.ok(Math.abs(freeAngle-32)<3);
    assert.equal(await rotate(15,true),45);
    await editor.keyboard.press('Control+z');
    assert.equal(await images.evaluate(img => img.style.transform), `rotate(${freeAngle}deg)`);
    await editor.keyboard.press('Control+y');
    assert.equal(await images.evaluate(img => img.style.transform), 'rotate(45deg)');
    await editor.getByRole('button', { name: 'Crop', exact: true }).click();
    const rotatedCrop = await board.locator('.crop-window .handle-se').boundingBox();
    await editor.mouse.move(rotatedCrop.x + rotatedCrop.width / 2, rotatedCrop.y + rotatedCrop.height / 2);
    await editor.mouse.down();
    await editor.mouse.move(box.x + box.width / 2, box.y + box.height * .8, { steps: 4 });
    await editor.mouse.up();
    await editor.getByRole('button', { name: 'Apply Crop', exact: true }).click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio !== '960 / 480');
    assert.equal(await images.locator('img').evaluate(img => img.style.width), '100%');
    await editor.evaluate(() => { window.testMessages.length = 0; });
    await editor.keyboard.press('Control+s');
    await editor.waitForFunction(() => window.testMessages.some(({ method }) => method === 'file.saveProject'));
    const rotatedPage = await editor.evaluate(() => window.testMessages.find(({method}) =>
      method === 'file.saveProject').params.payload.pages[0]);
    const rotatedLayer = rotatedPage.embeddedImages[0];
    const rotatedNote = rotatedPage.annotations.find(note => note.embeddedImageId === rotatedLayer.id);
    assert.equal(rotatedNote.text, '');
    assert.equal(rotatedNote.rect.x2, rotatedPage.width);
    assert.equal(rotatedLayer.rotation,45);
    assert.ok(rotatedLayer.rect.x2 > 480);
    await editor.keyboard.press('Control+z');
    await card.getByRole('button', { name: 'Delete Annotation' }).click();
    await images.waitFor({ state: 'detached' });
    await editor.keyboard.press('Control+z');
    await card.waitFor();
    await drop('drop', { alt: true, name: 'new-page.png' });
    await editor.waitForFunction(() => document.querySelectorAll('.gallery-thumb-btn').length === 2);
    await board.evaluate(async (canvas) => {
      const image = document.createElement('canvas');
      image.width = image.height = 20;
      const blob = await new Promise(resolve => image.toBlob(resolve));
      const clipboardData = new DataTransfer();
      clipboardData.items.add(new File([blob], 'clipboard.png', { type: 'image/png' }));
      canvas.dispatchEvent(new ClipboardEvent('paste', { clipboardData, bubbles: true, cancelable: true }));
    });
    await editor.locator('.note-card').filter({ hasText: 'clipboard.png' }).waitFor();
    assert.equal(await editor.locator('.gallery-thumb-btn').count(), 2);
  });

  await t.test('fractional, missing-block, small and point badges stay anchored at high DPI', async (t) => {
    const scaled = await newPage({ deviceScaleFactor: 2, viewport: { width: 1400, height: 900 } });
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
        assert.equal(await toggle.getAttribute('aria-pressed'), 'true');
        const next = await measure();
        for (const [index, [x, y]] of original.entries()) {
          assert.ok(Math.hypot(next[index][0] - x, next[index][1] - y) < 1);
        }
      }
      await scaled.keyboard.press('e');
      assert.equal(await toggle.getAttribute('aria-pressed'), 'false');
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
    assert.equal(await toggle.getAttribute('aria-pressed'), 'true');
    assert.equal(await board.locator('.explode-block.passive').count(), 0);
    assert.equal(await board.locator('.explode-block').count(), 2);
    await scaled.getByRole('button', { name: 'Smart Select', exact: true }).click();
    const image = await board.boundingBox();
    await scaled.mouse.click(image.x + 408 * image.width / 960, image.y + 155 * image.height / 480);
    const smartRect = board.locator('.box-annotation-rect').last();
    assert.ok(Math.abs(parseFloat(await smartRect.evaluate((el) => el.style.left)) - 395 * 100 / 960) < 0.001);
  });
  await t.test('Exploded View stays on through editing, and Smart Select uses a cancellable click or drag', async (t) => {
    const interaction = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => interaction.close());
    interaction.setDefaultTimeout(8000);
    await interaction.addInitScript(mockBridge);
    await interaction.goto(url + '?explode-interactions');
    const board = interaction.locator('.artboard');
    const toggle = interaction.locator('.explode-btn');
    const subbar = interaction.locator('.dock-subbar');
    const button = (name) => interaction.getByRole('button', { name, exact: true });
    const returnButton = button('Adjust / split components');
    const closeRequests = () => interaction.evaluate(() => window.testMessages.filter(({ method }) => method === 'window.close').length);
    const count = () => board.locator('.box-annotation-rect').count();
    const dragStart = async (x, y) => {
      const bounds = await board.boundingBox();
      const at = (x, y) => [bounds.x + x * bounds.width / 960, bounds.y + y * bounds.height / 480];
      await interaction.mouse.move(...at(x, y));
      await interaction.mouse.down();
      return async (endX, endY) => interaction.mouse.move(...at(endX, endY), { steps: 3 });
    };
    const clickAt = async (x, y, options) => {
      const rect = await board.boundingBox();
      await interaction.mouse.click(rect.x + x * rect.width / 960, rect.y + y * rect.height / 480, options);
    };
    const draft = board.locator('.box-draft-rect');
    await toggle.waitFor();
    await interaction.keyboard.press('e');
    assert.equal(await toggle.getAttribute('aria-pressed'), 'true');
    await interaction.keyboard.press('Escape');
    assert.equal(await closeRequests(), 0);
    for (const [key, tool] of [['r', 'Box Annotation'], ['p', 'Point Annotation'], ['b', 'Smart Select'], ['v', 'Select and Move']]) {
      await interaction.keyboard.press(key);
      assert.equal(await toggle.getAttribute('aria-pressed'), 'true');
      assert.match(await button(tool).getAttribute('class'), /active/);
    }
    for (const tool of ['Brush', 'Mosaic', 'Crop']) {
      await button(tool).click();
      assert.equal(await subbar.count(), 1);
      assert.equal(await returnButton.count(), 1);
      await returnButton.click();
      assert.equal(await toggle.getAttribute('aria-pressed'), 'true');
      assert.equal(await board.locator('.explode-block.passive').count(), 0);
    }
    await interaction.keyboard.press('r');
    await interaction.keyboard.press('Escape');
    assert.equal(await closeRequests(), 0);
    const block = board.locator('.explode-block').first();
    const blockStyle = await block.getAttribute('style');
    const box = await dragStart(115, 110);
    await box(165, 155);
    await draft.waitFor();
    await interaction.mouse.up();
    const manual = board.locator('.explode-block[data-block-id^="manual-"]');
    assert.equal(await count(), 0, 'a cut must not create a required blank comment');
    assert.equal(await manual.locator('.explode-handle').count(), 8);
    assert.equal(await block.getAttribute('style'), blockStyle);
    const move = await dragStart(135, 130);
    await move(335, 230);
    await interaction.mouse.up();
    assert.equal(await count(), 1);
    assert.equal(await block.getAttribute('style'), blockStyle, 'moving the cut leaves its parent in place');
    const samples = await board.locator('.artboard-composite').evaluate((canvas) => {
      const ctx = canvas.getContext('2d');
      return [[135, 130], [180, 164], [335, 230]].map(([x, y]) => [...ctx.getImageData(x, y, 1, 1).data]);
    });
    assert.notDeepEqual(samples[0], [32, 80, 192, 255]);
    assert.deepEqual(samples.slice(1), [[32, 80, 192, 255], [32, 80, 192, 255]]);
    await button('Undo').click();
    assert.equal(await count(), 0);
    await button('Add annotation').click();
    const sliceText = interaction.locator('.note-card textarea');
    await sliceText.fill('Keep this detail');
    await sliceText.blur();
    const moveAgain = await dragStart(135, 130);
    await moveAgain(335, 230);
    await interaction.mouse.up();
    assert.equal(await count(), 1, 'a comment follows its manual slice without creating a second note');
    await interaction.locator('.note-card').filter({ hasText: 'Keep this detail' }).waitFor();
    await button('Remove outline').click();
    assert.equal(await manual.count(), 0);
    assert.equal(await block.getAttribute('style'), blockStyle);
    await interaction.keyboard.press('Control+s');
    await interaction.waitForFunction(() => window.testMessages.some(({ method }) => method === 'file.saveProject'));
    const saved = await interaction.evaluate(() =>
      window.testMessages.find(({ method }) => method === 'file.saveProject').params.payload.pages[0]);
    assert.deepEqual(saved.blocks, []);
    assert.equal(saved.annotations.length, 1);
    const [kept] = saved.annotations;
    assert.equal(kept.text, 'Keep this detail');
    assert.equal(kept.blockId, undefined);
    assert.equal(kept.movement, undefined);
    assert.equal(kept.parent, null);
    assert.ok(Math.abs(kept.rect.x1 - 115) <= 1 && Math.abs(kept.rect.y1 - 110) <= 1);
    await button('Undo').click();
    assert.equal(await manual.count(), 1);
    assert.equal(await board.locator('.explode-block.moved').count(), 1);
    await button('Undo').click();
    await button('Undo').click();
    await button('Undo').click();
    assert.equal(await manual.count(), 0);
    await clickAt(140, 140);
    await button('Remove outline').click();
    assert.equal(await board.locator('.explode-block').count(), 0);
    await interaction.evaluate(() => {
      window.testUpdateBlocks('one', window.testPages[0].blocks);
      window.testPublishPages();
    });
    await toggle.click();
    await toggle.click();
    assert.equal(await board.locator('.explode-block').count(), 0);
    await button('Undo').click();
    await clickAt(140, 140);
    await interaction.keyboard.press('Delete');
    assert.equal(await board.locator('.explode-block').count(), 0);
    await interaction.keyboard.press('Control+z');
    await interaction.keyboard.press('m');
    assert.equal(await block.locator('.explode-handle').count(), 8);
    const cut = await dragStart(720, 260);
    await cut(780, 320);
    await interaction.mouse.up();
    assert.equal(await board.locator('.explode-block').count(), 2);

    await button('Smart Select').click();
    await clickAt(180, 164);
    assert.equal(await count(), 1);
    const candidate = await board.locator('.box-annotation-rect').last().evaluate((el) => parseFloat(el.style.width));
    assert.ok(Math.abs(candidate - 100 * 100 / 960) < 0.01);
    await clickAt(850, 360);
    const warning = interaction.locator('.toast').filter({ hasText: 'No detected region here' });
    await warning.waitFor();
    assert.equal(await count(), 1);
    await warning.waitFor({ state: 'hidden' });
    for (const [x, y] of [[158, 143], [500, 245]]) {
      const drag = await dragStart(x, y);
      await drag(x + 55, y + 42);
      await draft.waitFor();
      assert.equal(await board.locator('.smart-block-hover').count(), 0);
      await interaction.mouse.up();
      const width = await board.locator('.box-annotation-rect').last().evaluate((el) => parseFloat(el.style.width));
      assert.ok(Math.abs(width - 55 * 100 / 960) < 0.25);
    }
    assert.equal(await count(), 3);
    const shrink = await dragStart(188, 170);
    await shrink(250, 218);
    await draft.waitFor();
    await shrink(191, 173);
    await interaction.mouse.up();
    assert.equal(await count(), 3);
    assert.equal(await warning.count(), 0);

    for (const cancellation of ['early Escape', 'Escape', 'pointercancel', 'lostpointercapture', 'blur', 'tool', 'page']) {
      const drag = await dragStart(530, 300);
      if (cancellation !== 'early Escape') {
        await drag(580, 350);
        await draft.waitFor();
      }
      if (cancellation.endsWith('Escape')) await interaction.keyboard.press('Escape');
      else if (cancellation === 'tool') await interaction.keyboard.press('p');
      else if (cancellation === 'page') {
        await interaction.locator('[data-page-id="two"] .gallery-thumb-btn').evaluate((el) => el.click());
      } else if (cancellation === 'blur') {
        await interaction.evaluate(() => window.dispatchEvent(new FocusEvent('blur')));
      } else {
        await board.evaluate((el, kind) => {
          if (kind === 'lostpointercapture') el.releasePointerCapture(1);
          else el.dispatchEvent(new PointerEvent(kind, { pointerId: 1, bubbles: true }));
        }, cancellation);
        if (cancellation === 'lostpointercapture')
          await interaction.mouse.move(5, 5);
      }
      await interaction.mouse.up();
      await draft.waitFor({ state: 'hidden' });
      if (cancellation === 'page')
        await interaction.locator('[data-page-id="one"] .gallery-thumb-btn').click();
      assert.equal(await count(), 3, cancellation);
      assert.equal(await warning.count(), 0, cancellation);
      assert.equal(await toggle.getAttribute('aria-pressed'), 'true', cancellation);
      await button('Smart Select').click();
    }
    await clickAt(110, 110, { button: 'right' });
    assert.equal(await count(), 3);
    await toggle.click();
    assert.equal(await toggle.getAttribute('aria-pressed'), 'false');
    await interaction.keyboard.press('Escape');
    await interaction.waitForFunction(() => window.testMessages.some(({ method }) => method === 'window.close'));
  });

  await t.test('Remove outline follows the selection, flips below the top edge and works on a fresh cut', async (t) => {
    const editor = await newPage({ viewport: { width: 1450, height: 720 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-interactions');
    await editor.locator('.explode-btn').click();
    const board = editor.locator('.artboard');
    const manual = board.locator('.explode-block[data-block-id^="manual-"]');
    const remove = editor.getByRole('button', { name: 'Remove outline', exact: true });
    const draw = async (y) => {
      await editor.keyboard.press('r');
      const box = await board.boundingBox();
      await editor.mouse.move(box.x + box.width * .35, box.y + box.height * y);
      await editor.mouse.down();
      await editor.mouse.move(box.x + box.width * .55, box.y + box.height * (y + .12), { steps: 3 });
      await editor.mouse.up();
    };
    const placement = async (below) => {
      await remove.waitFor();
      const box = await manual.boundingBox(), button = await remove.boundingBox();
      const gap = below ? button.y - box.y - box.height : box.y - button.y - button.height;
      assert.ok(gap >= 7 && gap <= 13, 'clear the resize handles and stay next to the selection');
      assert.ok(Math.abs(box.x + box.width / 2 - button.x - button.width / 2) < 2);
      assert.ok(await remove.evaluate((el) => {
        const { x, y, width, height } = el.getBoundingClientRect();
        return el.contains(document.elementFromPoint(x + width / 2, y + height / 2));
      }));
      return button.width;
    };
    await draw(.01);
    await placement(true);
    await editor.keyboard.press('Delete');
    assert.equal(await manual.count(), 0);
    assert.equal(await remove.count(), 0);
    await editor.keyboard.press('Control+z');
    assert.equal(await manual.count(), 1);
    await editor.getByRole('button', { name: 'Redo', exact: true }).click();
    assert.equal(await manual.count(), 0);
    await draw(.45);
    const width = await placement(false);
    await editor.getByRole('button', { name: 'Zoom In', exact: true }).click();
    await board.evaluate((el) => Promise.all(el.getAnimations().map(animation => animation.finished)));
    assert.equal(await placement(false), width, 'zooming does not scale the button');
    await remove.click();
    assert.equal(await manual.count(), 0);
    assert.equal(await board.locator('.explode-block').count(), 1);
    await editor.locator('.explode-btn').click();
    await draw(.35);
    assert.equal(await board.locator('.box-annotation-rect').count(), 1);
    assert.equal(await remove.count(), 0);
  });

  await t.test('clicking a different annotation clears the slice before Delete', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-edits');
    await editor.locator('.explode-btn').click();
    const board = editor.locator('.artboard');
    const bounds = await board.boundingBox();
    const at = (x, y) => [bounds.x + x * bounds.width / 960, bounds.y + y * bounds.height / 480];
    await editor.keyboard.press('r');
    await editor.mouse.move(...at(300, 210));
    await editor.mouse.down();
    await editor.mouse.move(...at(395, 275), { steps: 3 });
    await editor.mouse.up();
    const manual = board.locator('.explode-block[data-block-id^="manual-"]');
    const remove = editor.getByRole('button', { name: 'Remove outline', exact: true });
    await remove.waitFor();
    await board.locator('[data-note-id="pin"] .point-pin').click();
    assert.equal(await remove.count(), 0);
    await editor.keyboard.press('Delete');
    assert.equal(await manual.count(), 1);
    assert.equal(await board.locator('[data-note-id="pin"]').count(), 0);
    await editor.mouse.click(...at(340, 240));
    await remove.waitFor();
    await editor.locator('.note-body-btn').filter({ hasText: 'Small' }).click();
    assert.equal(await remove.count(), 0);
    assert.equal(await manual.count(), 1);
  });

  await t.test('a cut drawn on a moved component takes its visible pixels and leaves no duplicate', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-nested');
    await editor.locator('.explode-btn').click();
    const board = editor.locator('.artboard');
    const bounds = await board.boundingBox();
    const at = (x, y) => [bounds.x + x * bounds.width / 960, bounds.y + y * bounds.height / 480];
    const drag = async (x, y, endX, endY) => {
      await editor.mouse.move(...at(x, y));
      await editor.mouse.down();
      await editor.mouse.move(...at(endX, endY), { steps: 3 });
      await editor.mouse.up();
    };
    const pixels = () => board.locator('.artboard-composite').evaluate((canvas) => {
      const ctx = canvas.getContext('2d');
      return [[320, 115], [345, 135], [545, 235]].map(([x, y]) => [...ctx.getImageData(x, y, 1, 1).data]);
    });
    const before = await pixels();
    assert.deepEqual(before, [[32, 80, 192, 255], [32, 80, 192, 255], [215, 150, 68, 255]]);
    await editor.keyboard.press('r');
    await drag(325, 120, 365, 150);
    assert.deepEqual(await pixels(), before);
    await drag(345, 135, 545, 235);
    assert.deepEqual(await pixels(), [before[0], before[2], before[1]]);
    await editor.keyboard.press('Control+z');
    assert.deepEqual(await pixels(), before);
    await editor.getByRole('button', { name: 'Redo', exact: true }).click();
    assert.deepEqual(await pixels(), [before[0], before[2], before[1]]);
    await editor.mouse.click(...at(545, 235));
    await editor.getByRole('button', { name: 'Remove outline', exact: true }).click();
    assert.deepEqual(await pixels(), before, 'the cut returns to the moved parent');
    assert.equal(await board.locator('.explode-block.moved').count(), 1);
    assert.equal(await board.locator('.box-annotation-rect').count(), 0, 'empty movement note is removed');
    await editor.keyboard.press('Control+z');
    assert.deepEqual(await pixels(), [before[0], before[2], before[1]]);
  });

  await t.test('Smart Select cycles overlapping boxes and narrow boxes retain their moved parent', async (t) => {
    const nested = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => nested.close());
    nested.setDefaultTimeout(8000);
    await nested.addInitScript(mockBridge);
    await nested.goto(url + '?explode-nested');
    const board = nested.locator('.artboard');
    await nested.getByRole('button', { name: 'Smart Select', exact: true }).click();
    const bounds = await board.boundingBox();
    const at = (x, y) => [bounds.x + x * bounds.width / 960, bounds.y + y * bounds.height / 480];
    const highlight = board.locator('.smart-block-hover');
    await nested.mouse.move(...at(340, 135));
    await highlight.getByText('40 × 32', { exact: true }).waitFor();
    await highlight.getByText('1 / 3 · Scroll to switch', { exact: true }).waitFor();
    await nested.mouse.wheel(0, -100);
    await highlight.getByText('70 × 54', { exact: true }).waitFor();
    await highlight.getByText('2 / 3 · Scroll to switch', { exact: true }).waitFor();
    await nested.mouse.move(...at(345, 134));
    await highlight.getByText('2 / 3 · Scroll to switch', { exact: true }).waitFor();
    await nested.mouse.wheel(0, -100);
    await highlight.getByText('100 × 80', { exact: true }).waitFor();
    await highlight.getByText('3 / 3 · Scroll to switch', { exact: true }).waitFor();
    await nested.mouse.wheel(0, 100);
    await highlight.getByText('2 / 3 · Scroll to switch', { exact: true }).waitFor();
    await nested.mouse.click(...at(345, 134));
    const drag = async (x1, y1, x2, y2) => {
      await nested.mouse.move(...at(x1, y1));
      await nested.mouse.down();
      await nested.mouse.move(...at(x2, y2), { steps: 3 });
      await nested.mouse.up();
    };
    await drag(367, 150, 379, 162);
    await nested.getByRole('button', { name: 'Box Annotation', exact: true }).click();
    await drag(394, 152, 422, 170);
    await board.locator('.box-annotation-rect.pending-parent').waitFor();
    await nested.getByRole('button', { name: 'Keep as child note', exact: true }).click();
    await board.locator('.box-annotation-rect.pending-parent').waitFor({ state: 'hidden' });
    await drag(394, 110, 422, 130);
    await board.locator('.box-annotation-rect.pending-parent').waitFor();
    await nested.getByRole('button', { name: 'Keep separate', exact: true }).click();
    await board.locator('.box-annotation-rect.pending-parent').waitFor({ state: 'hidden' });

    const menu = nested.locator('.workspace-export').filter({ has: nested.locator('.copy-cta') });
    await menu.locator('button').last().click();
    await nested.getByRole('menuitemradio', { name: 'Copy JSON & Original Image' }).click();
    await menu.getByRole('button', { name: 'Copy JSON & Original Image' }).click();
    const sent = await nested.waitForFunction(() => window.testMessages
      .find(({ method }) => method === 'clipboard.copyFeedbackBundle'));
    const { params } = await sent.jsonValue();
    const notes = params.payload.pages[0].annotations;
    const source = { x1: 100, y1: 100, x2: 200, y2: 180 };
    assert.equal(notes.length, 4);
    assert.deepEqual(notes[0].rect, { x1: 310, y1: 110, x2: 380, y2: 164 });
    assert.ok(notes[1].rect.x2 - notes[1].rect.x1 < 14);
    assert.deepEqual(notes.slice(0, 3).map(({ parent }) => parent), Array(3).fill({ source, confirmed: true }));
    assert.ok(!notes[3].parent);

    await nested.getByRole('button', { name: 'Settings and About', exact: true }).click();
    await nested.getByRole('button', { name: 'Diagnostics and About', exact: true }).click();
    const about = nested.locator('section').filter({ has: nested.getByRole('heading', { name: 'About EditHere' }) });
    await about.getByText('If EditHere helps you, please give the project a star on GitHub.').waitFor();
    await about.getByRole('button', { name: 'GitHub', exact: true }).click();
    await nested.waitForFunction(() => window.testMessages.some(({ method, params }) =>
      method === 'shell.openExternal' && params.url === 'https://github.com/Inginnng/EditHere'));
  });

  await t.test('dense exploded views keep small components clickable under larger boxes', async (t) => {
    const dense = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => dense.close());
    dense.setDefaultTimeout(8000);
    await dense.addInitScript(mockBridge);
    await dense.goto(url + '?explode-dense');
    const board = dense.locator('.artboard');
    await dense.locator('.explode-btn').click();
    await board.locator('.explode-block[data-block-id="small"]').waitFor();
    assert.equal(await board.locator('.explode-block').count(), 243);
    const rect = await board.boundingBox();
    const at = (x, y) => [rect.x + x * rect.width / 960, rect.y + y * rect.height / 480];
    await dense.mouse.move(...at(141, 132));
    await board.locator('.explode-block.hovered[data-block-id="small"]').waitFor();
    await dense.mouse.down();
    await dense.mouse.move(...at(290, 175), { steps: 8 });
    await dense.mouse.up();
    await board.locator('.explode-block.moved[data-block-id="small"]').waitFor();
    await dense.mouse.click(...at(141, 132));
    await board.locator('.explode-block.selected[data-block-id="medium"]').waitFor();
  });

  await t.test('copy, save and pin wait for the committed bitmap and use its workspace identity', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-crop');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    const output = async () => {
      await editor.keyboard.press('Control+c');
      await button('Save Image').click();
      await button('Pin Image').click();
    };
    const actions = () => editor.evaluate(() => window.testMessages
      .filter(m => ['clipboard.copyImage', 'file.saveImage', 'pin.page'].includes(m.method))
      .map(m => [m.method, m.params.pageId, m.params.generation]));
    await button('Crop').click();
    await editor.evaluate(() => { window.testDelayCrop = true; });
    await button('Apply Crop').click();
    await editor.waitForFunction(() => window.testCommitCrop);
    await output();
    assert.deepEqual(await actions(), []);
    await editor.locator('.toast').filter({ hasText: /still loading/i }).waitFor();
    await editor.evaluate(() => window.testCommitCrop());
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    await output();
    await editor.waitForFunction(() => window.testMessages.some(m => m.method === 'pin.page'));
    assert.deepEqual(await actions(), [
      ['clipboard.copyImage', 'one', 1], ['file.saveImage', 'one', 1], ['pin.page', 'one', 1],
    ]);
  });

  await t.test('a late detection extends the initial capture without duplicating its outline', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(5000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-capture');
    await editor.locator('.explode-btn').click();
    const blocks = editor.locator('.artboard .explode-block');
    await blocks.first().waitFor();
    assert.equal(await blocks.count(), 1);
    await editor.evaluate(() => {
      const rect = { x1: 120, y1: 120, x2: 160, y2: 152 };
      window.testUpdateBlocks('one', [...window.testPages[0].blocks, { id: 'button', source: rect, dest: rect }]);
    });
    await editor.locator('.explode-block[data-block-id="button"]').waitFor();
    assert.equal(await blocks.count(), 2);
    assert.equal(await editor.locator('.explode-block[data-block-id="blue"]').count(), 1);
  });

  await t.test('a late detection cannot populate a page that reuses an old media identity', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url);
    await editor.locator('.explode-btn').click();
    await editor.evaluate(() => {
      const rect = { x1: 30, y1: 20, x2: 140, y2: 100 };
      for (const [id, imageUrl] of [['old', 'obsolete'], ['current', window.testPages[0].imageUrl]]) {
        window.testDesktopEvent('page.blocksUpdated', {
          generation: 1, pageId: 'one', imageUrl, blocks: [{ id, source: rect, dest: rect }],
        });
      }
    });
    const block = editor.locator('.artboard .explode-block').first();
    await block.waitFor();
    assert.equal(await block.getAttribute('data-block-id'), 'current');
  });

  await t.test('Pin Image uses the workbench binding and browser settings show four scopes', async (t) => {
    const shortcuts = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => shortcuts.close());
    shortcuts.setDefaultTimeout(8000);
    await shortcuts.addInitScript(mockBridge);
    await shortcuts.goto(url);
    await shortcuts.getByRole('button', { name: 'Pin Image', exact: true }).hover();
    await shortcuts.getByRole('tooltip').filter({ hasText: 'Ctrl+T' }).waitFor();
    await shortcuts.keyboard.press('Control+t');
    const request = await shortcuts.waitForFunction(() => window.testMessages.find(({ method }) => method === 'pin.page'));
    assert.equal((await request.jsonValue()).params.pageId, 'one');

    await shortcuts.getByRole('button', { name: 'Settings and About', exact: true }).click();
    await shortcuts.getByRole('button', { name: 'Shortcuts', exact: true }).click();
    for (const name of ['Global Shortcuts', 'Capture Shortcuts', 'Pinned Image Shortcuts', 'In-app Shortcuts'])
      await shortcuts.getByRole('heading', { name, exact: true }).waitFor();
    const workspace = shortcuts.locator('.settings-group').filter({
      has: shortcuts.getByRole('heading', { name: 'In-app Shortcuts', exact: true }),
    });
    const recorder = workspace.locator('.settings-row').filter({
      has: shortcuts.getByText('Pin Image', { exact: true }),
    }).locator('.shortcut-capture-btn');
    await recorder.click();
    await recorder.press('Alt+Shift+t');
    await workspace.getByRole('button', { name: 'Alt+Shift+T', exact: true }).waitFor();
    await shortcuts.getByRole('button', { name: 'Back to Workspace' }).click();
    await shortcuts.keyboard.press('Control+t');
    await shortcuts.keyboard.press('Alt+Shift+t');
    await shortcuts.waitForFunction(() => window.testMessages.filter(({ method }) => method === 'pin.page').length === 2);
  });

  await t.test('Escape rolls back the active drag without changing annotation order or other pages', async (t) => {
    const gestures = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => gestures.close());
    gestures.setDefaultTimeout(8000);
    await gestures.addInitScript(mockBridge);
    await gestures.goto(url + '?explode-cancel');
    const board = gestures.locator('.artboard');
    const toggle = gestures.locator('.explode-btn');
    const getIds = () => board.locator('.annotation-badge-anchor').evaluateAll((nodes) => nodes.map((node) => node.dataset.noteId));
    const sample = () => board.locator('.artboard-composite').evaluate((el) =>
      [...el.getContext('2d').getImageData(380, 250, 1, 1).data]);
    const at = async (x, y) => {
      const b = await board.boundingBox();
      return [b.x + b.width * x / 960, b.y + b.height * y / 480];
    };
    const drag = async (x, y, endX, endY) => {
      await gestures.mouse.move(...await at(x, y));
      await gestures.mouse.down();
      await gestures.mouse.move(...await at(endX, endY), { steps: 4 });
    };
    await toggle.click();
    await drag(150, 140, 380, 250);
    await gestures.mouse.up();
    await gestures.keyboard.press('p');
    await gestures.mouse.click(...await at(640, 220));
    const order = await getIds();
    assert.equal(order[0], 'move-blue');
    assert.equal(order.length, 2);
    const moved = await sample();
    const block = board.locator('.explode-block').first();
    const position = await block.getAttribute('style');

    await gestures.keyboard.press('m');
    await drag(380, 250, 150, 140);
    assert.deepEqual(await getIds(), [order[1]]);
    await gestures.evaluate(() => {
      const rect = { x1: 26, y1: 70, x2: 90, y2: 140 };
      window.testUpdateBlocks('two', [{ id: 'arrived', source: rect, dest: rect }]);
    });
    await gestures.keyboard.press('Escape');
    await gestures.mouse.up();
    assert.deepEqual(await getIds(), order);
    assert.equal(await block.getAttribute('style'), position);
    assert.deepEqual(await sample(), moved);
    await gestures.locator('[data-page-id="two"] .gallery-thumb-btn').click();
    assert.equal(await board.locator('.explode-block').count(), 1);
    await gestures.locator('[data-page-id="one"] .gallery-thumb-btn').click();

    await gestures.keyboard.press('v');
    const point = board.locator('.annotation-badge-anchor').last();
    const original = await point.getAttribute('style');
    const b = await point.locator('button').boundingBox();
    await gestures.mouse.move(b.x + b.width / 2, b.y + b.height / 2);
    await gestures.mouse.down();
    await gestures.mouse.move(b.x + 50, b.y + 45, { steps: 4 });
    assert.notEqual(await point.getAttribute('style'), original);
    await gestures.keyboard.press('Escape');
    await gestures.mouse.up();
    assert.equal(await point.getAttribute('style'), original);
    await gestures.getByRole('button', { name: 'Undo', exact: true }).click();
    assert.deepEqual(await getIds(), [order[0]]);
    await gestures.getByRole('button', { name: 'Undo', exact: true }).click();
    assert.deepEqual(await getIds(), []);
  });

  for (const method of ['agent.complete', 'file.saveProject']) {
    await t.test(`copying JSON cannot hide edits made while ${method} is encoding`, async (t) => {
      const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
      t.after(() => editor.close());
      editor.setDefaultTimeout(8000);
      await editor.addInitScript(mockBridge);
      await editor.addInitScript(() => localStorage.setItem('test-default', 'text'));
      await editor.goto(url + '?validation-masked');
      await editor.locator('[data-page-id="two"] .gallery-thumb-btn').click();
      await editor.locator('.note-card .note-body-btn').waitFor();
      await editor.evaluate(() => { window.testPauseBitmap = true; });
      const submit = () => method === 'agent.complete'
        ? editor.getByRole('button', { name: 'Finish and Return to AI', exact: true }).click()
        : editor.keyboard.press('Control+s');
      await submit();
      await editor.waitForFunction(() => window.testResumeBitmap);
      await editor.locator('.note-card .note-body-btn').click();
      await editor.locator('.note-card textarea').fill('New text during encoding');
      await editor.locator('.workspace-export > button').first().click();
      await editor.waitForFunction(() => window.testMessages.some(m => m.method === 'clipboard.copyJsonText'));
      await editor.evaluate(() => window.testResumeBitmap());
      await editor.waitForFunction(key => window.testMessages.some(m => m.method === key), method);
      const snapshots = () => editor.evaluate(key => window.testMessages
        .filter(m => m.method === key || m.method === 'clipboard.copyJsonText')
        .map(({ params: { payload } }) => [payload.pages[1].annotations[0].text, payload.changedSinceSnapshot]), method);
      assert.deepEqual(await snapshots(), [['New text during encoding', false], ['Keep this note', true]]);

      await submit();
      await editor.waitForFunction(key => window.testMessages.filter(m => m.method === key).length === 2, method);
      assert.deepEqual((await snapshots()).at(-1), ['New text during encoding', false]);
    });
  }

  await t.test('replacing the AI request while encoding never submits the old snapshot to the new client', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?validation-masked');
    const finish = editor.getByRole('button', { name: 'Finish and Return to AI', exact: true });
    await finish.waitFor();
    await editor.evaluate(() => {
      window.testDesktopEvent('agent.state', { active: true, agentGeneration: 11 });
      window.testPauseBitmap = true;
    });
    await finish.click();
    await editor.waitForFunction(() => window.testResumeBitmap);
    await editor.evaluate(() => {
      window.testDesktopEvent('agent.state', { active: true, agentGeneration: 12 });
      window.testDesktopEvent('agent.state', { active: false, agentGeneration: 11 });
      window.testResumeBitmap();
    });
    await finish.click();
    await editor.waitForFunction(() => window.testMessages.some(m => m.method === 'agent.complete'));
    assert.deepEqual(await editor.evaluate(() => window.testMessages.filter(m => m.method === 'agent.complete')
      .map(m => m.params.agentGeneration)), [12]);
  });

  await t.test('a failed canvas encode blocks submission and pinning until the edited page can be rendered', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?validation-masked');
    const finish = editor.getByRole('button', { name: 'Finish and Return to AI', exact: true });
    await finish.waitFor();
    await editor.evaluate(() => {
      const original = HTMLCanvasElement.prototype.toDataURL;
      HTMLCanvasElement.prototype.toDataURL = () => 'data:,';
      window.restoreEncoder = () => { HTMLCanvasElement.prototype.toDataURL = original; };
    });
    await finish.click();
    await editor.locator('.toast').filter({ hasText: /could not apply brush or mosaic edits.*Fixture/i }).waitFor();
    await editor.keyboard.press('Control+t');
    await editor.locator('.toast').filter({ hasText: /canvas image couldn.t be encoded/i }).waitFor();
    assert.deepEqual(await editor.evaluate(() => window.testMessages.map(m => m.method)
      .filter(method => method === 'agent.complete' || method === 'pin.page')), []);
    await editor.evaluate(() => window.restoreEncoder());
    await finish.click();
    await editor.waitForFunction(() => window.testMessages.some(m => m.method === 'agent.complete'));
    const { pages } = await editor.evaluate(() => window.testMessages.find(m => m.method === 'agent.complete').params.payload);
    assert.match(pages[0].redactedPngBase64, /^iVBORw0KGgo/);
    assert.equal(pages[1].annotations[0].text, 'Keep this note');
    assert.ok(!JSON.stringify(pages).includes('data:image'));
  });

  await t.test('agent validation opens the exact note on another page and exports an image-free draft', async (t) => {
    const workbench = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => workbench.close());
    workbench.setDefaultTimeout(8000);
    await workbench.addInitScript(mockBridge);
    await workbench.goto(url + '?validation');
    const finish = workbench.getByRole('button', { name: 'Finish and Return to AI', exact: true });
    const banner = workbench.locator('.validation-banner');
    const card = workbench.locator('.note-card.validation-error');
    await finish.click();
    await banner.getByText('Page 2 · Annotation #7', { exact: false }).waitFor();
    const editor = card.locator('textarea');
    await editor.waitFor();
    await workbench.waitForFunction(() => document.activeElement?.closest('.note-card.validation-error'));
    assert.equal(await workbench.locator('.box-annotation-rect.validation-error').count(), 1);
    assert.equal(await workbench.locator('[data-page-id="two"] .gallery-count-pill.validation-error').count(), 1);

    await banner.getByRole('button', { name: 'Export draft JSON' }).click();
    const draft = await workbench.evaluate(() =>
      window.testMessages.find(({ method, params }) => method === 'file.saveText' && params.text)?.params);
    assert.match(draft.defaultName, /^edithere-draft-.*\.json$/);
    const saved = JSON.parse(draft.text);
    assert.equal(saved.schemaVersion, 'edithere-draft-snapshot-1');
    assert.equal(saved.pages.length, 2);
    assert.equal(saved.pages[1].annotations[0].number, 7);
    assert.equal(saved.validationIssues[0].reason, 'empty_text');
    assert.ok(!draft.text.includes('imageUrl') && !draft.text.includes('data:image'));
    await banner.getByRole('button', { name: 'Go to next issue' }).click();
    await editor.fill('Restored text');
    await banner.waitFor({ state: 'hidden' });
    await finish.click();
    await workbench.waitForFunction(() => window.testMessages.filter(({ method }) => method === 'agent.complete').length === 2);
  });

  await t.test('next validation issue opens the group tab and focuses the original group note', async (t) => {
    const workbench = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => workbench.close());
    workbench.setDefaultTimeout(8000);
    await workbench.addInitScript(mockBridge);
    await workbench.goto(url + '?validation-group');
    await workbench.getByRole('button', { name: 'Finish and Return to AI', exact: true }).click();
    const banner = workbench.locator('.validation-banner');
    await banner.getByText('Page 2 · Annotation #7', { exact: false }).waitFor();
    await banner.getByRole('button', { name: 'Go to next issue' }).click();
    await banner.getByText('Image-set note #3', { exact: false }).waitFor();
    const textarea = workbench.locator('.note-card.validation-error.selected textarea');
    await textarea.waitFor();
    assert.equal((await textarea.inputValue()).length, 10001);
    assert.ok(await textarea.evaluate((el) => el === document.activeElement));
    await textarea.fill('Shared correction');
    await banner.getByText('Page 2 · Annotation #7', { exact: false }).waitFor();
  });

  await t.test('validation response from an edited snapshot does not change the selection', async (t) => {
    const workbench = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => workbench.close());
    workbench.setDefaultTimeout(8000);
    await workbench.addInitScript(mockBridge);
    await workbench.goto(url + '?validation');
    await workbench.evaluate(() => { window.delayValidation = true; });
    const finish = workbench.getByRole('button', { name: 'Finish and Return to AI', exact: true });
    await finish.click();
    await workbench.waitForFunction(() => window.releaseValidation);
    await workbench.locator('[data-page-id="two"] .gallery-thumb-btn').click();
    await workbench.locator('.note-card .note-body-btn').click();
    await workbench.locator('.note-card textarea').fill('Edited after submitting');
    const firstPage = workbench.locator('[data-page-id="one"] .gallery-thumb-btn');
    await firstPage.click();
    assert.equal(await firstPage.getAttribute('aria-pressed'), 'true');
    await workbench.evaluate(() => window.releaseValidation());
    await workbench.waitForFunction(() => document.querySelector('button[title="Submit your annotations to the waiting AI."]:enabled'));
    assert.equal(await workbench.locator('.validation-banner').count(), 0);
    assert.equal(await firstPage.getAttribute('aria-pressed'), 'true');
  });

  await t.test('cropping removes an empty movement note and undo restores it', async (t) => {
    const workbench = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => workbench.close());
    workbench.setDefaultTimeout(8000);
    await workbench.addInitScript(mockBridge);
    await workbench.goto(url + '?validation');
    await workbench.locator('[data-page-id="two"] .gallery-thumb-btn').waitFor();
    await workbench.evaluate(() => {
      const source = { x1: 140, y1: 140, x2: 190, y2: 180 };
      const rect = { x1: 240, y1: 140, x2: 290, y2: 180 };
      const note = window.testPages[1].annotations[0];
      Object.assign(note, { rect, movement: { source, rect, dx: 100, dy: 0 } });
      window.testNewWorkspace();
    });
    await workbench.locator('[data-page-id="two"] .gallery-thumb-btn').click();
    const marker = workbench.locator('.corner-badge.explode').filter({ hasText: '7' });
    await marker.waitFor();
    assert.equal(await workbench.locator('.note-card.validation-error').count(), 0);
    await workbench.getByRole('button', { name: 'Crop', exact: true }).click();
    await workbench.getByRole('button', { name: 'Apply Crop', exact: true }).click();
    await marker.waitFor({ state: 'detached' });
    assert.equal(await workbench.locator('.note-card').count(), 0);
    await workbench.getByRole('button', { name: 'Undo', exact: true }).click();
    await marker.waitFor();
    assert.equal(await workbench.locator('.note-card.validation-error').count(), 0);
  });

  await t.test('a native restore follows the workspace through Settings and ignores late errors after replacement', async (t) => {
    const editor = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => editor.close());
    editor.setDefaultTimeout(8000);
    await editor.addInitScript(mockBridge);
    await editor.goto(url + '?explode-crop');
    const button = (name) => editor.getByRole('button', { name, exact: true });
    const board = editor.locator('.artboard');
    await button('Crop').click();
    await button('Apply Crop').click();
    await editor.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    await editor.evaluate(() => { window.testDelayUndo = true; });
    await button('Undo').click();
    await editor.waitForFunction(() => window.testCommitUndo);
    await button('Settings and About').click();
    await board.waitFor({ state: 'detached' });
    await editor.evaluate(() => { window.testCommitUndo(); window.testFailUndo = null; });
    await button('Back to Workspace').click();
    assert.equal(await board.evaluate(el => el.style.aspectRatio), '960 / 480');
    await button('Redo').click();
    await editor.waitForFunction(() => window.testFailUndo);
    await editor.evaluate(() => window.testNewWorkspace());
    await editor.waitForFunction(() => [...document.querySelectorAll('button')].some(el =>
      el.getAttribute('aria-label') === 'Redo' && el.disabled));
    await editor.evaluate(() => window.testFailUndo());
    await button('Crop').click();
    assert.ok(await button('Apply Crop').isEnabled());
    assert.equal(await editor.getByText('Old undo failed').count(), 0);
    assert.equal(await board.evaluate(el => el.style.aspectRatio), '960 / 480');
  });

  await t.test('asynchronous crops keep their page, current edits, and undo history', async (t) => {
    const cropTest = await newPage({ viewport: { width: 1400, height: 900 }, locale: 'en' });
    t.after(() => cropTest.close());
    cropTest.setDefaultTimeout(8000);
    await cropTest.addInitScript(mockBridge);
    const board = cropTest.locator('.artboard');
    const apply = cropTest.getByRole('button', { name: 'Apply Crop', exact: true });
    const button = (name) => cropTest.getByRole('button', { name, exact: true });
    const select = (id) => cropTest.locator('[data-page-id="' + id + '"] .gallery-thumb-btn').click();
    const crops = () => cropTest.evaluate(() => window.testMessages.filter(({ method, params }) =>
      method === 'image.updatePage' && !params.layoutPage).map(({ params }) => params.pageId));
    const dimensions = () => board.evaluate((el) => el.style.aspectRatio);
    const draw = async (x, y, dx, dy, release = true) => {
      const b = await board.boundingBox();
      const [startX, startY] = [b.x + b.width * x, b.y + b.height * y];
      await cropTest.mouse.move(startX, startY);
      await cropTest.mouse.down();
      await cropTest.mouse.move(startX + dx, startY + dy, { steps: 4 });
      if (release) await cropTest.mouse.up();
    };
    const openCrop = () => button('Crop').click();
    const commit = () => cropTest.evaluate(() => window.testCommitCrop());
    await cropTest.goto(url + '?explode-crop');
    await openCrop();
    await cropTest.evaluate(() => { window.testPauseBitmap = true; });
    await apply.click();
    await cropTest.waitForFunction(() => window.testResumeBitmap);
    await select('two');
    await cropTest.evaluate(() => window.testResumeBitmap());
    await openCrop();
    await apply.waitFor();
    await cropTest.waitForFunction(() => !document.querySelector('.dock-subbar button.primary').disabled);
    assert.deepEqual(await crops(), []);
    await button('Cancel').click();

    await select('one');
    await button('Brush').click();
    await draw(0.2, 0.3, 45, 20);
    await openCrop();
    await cropTest.evaluate(() => { window.testDelayCrop = true; });
    await apply.click();
    await cropTest.waitForFunction(() => window.testCommitCrop);
    await cropTest.keyboard.press('Enter');
    assert.deepEqual(await crops(), ['one']);
    await button('Brush').click();
    assert.equal(await button('Clear').isDisabled(), true);
    assert.equal(await button('Undo').isDisabled(), true);
    await cropTest.keyboard.press('r');
    await draw(0.4, 0.4, 65, 48);
    assert.equal(await board.locator('.box-annotation-rect').count(), 1);

    await select('two');
    await openCrop();
    const cropWindow = board.locator('.crop-window');
    const handle = await cropWindow.locator('.handle-se').boundingBox();
    await cropTest.mouse.move(handle.x + handle.width / 2, handle.y + handle.height / 2);
    await cropTest.mouse.down();
    await cropTest.mouse.move(handle.x - 35, handle.y - 20);
    const before = await cropWindow.getAttribute('style');
    await commit();
    assert.equal(await dimensions(), '960 / 480');
    await cropTest.mouse.move(handle.x - 55, handle.y - 35);
    await cropTest.mouse.up();
    assert.notEqual(await cropWindow.getAttribute('style'), before);
    await button('Cancel').click();
    await cropTest.keyboard.press('r');
    await draw(0.3, 0.3, 50, 35);
    await select('one');
    assert.equal(await dimensions(), '806 / 404');
    assert.equal(await board.locator('.box-annotation-rect').count(), 1);
    await button('Undo').click();
    assert.equal(await dimensions(), '806 / 404');
    await cropTest.evaluate(() => { window.testDelayUndo = true; });
    await button('Undo').click();
    await cropTest.waitForFunction(() => window.testFailUndo);
    assert.equal(await dimensions(), '806 / 404', 'wait for native restore before changing the canvas');
    assert.ok(await button('Undo').isDisabled());
    assert.ok(await button('Redo').isDisabled());
    await cropTest.keyboard.press('Control+z');
    await cropTest.evaluate(() => window.testDesktopEvent('workspace.requestSnapshot', { request: 'restoring' }));
    await cropTest.waitForFunction(() => window.testMessages.some(m => m.method === 'workspace.snapshot'));
    assert.ok(await cropTest.evaluate(() => window.testMessages.some(m =>
      m.method === 'workspace.snapshot' && m.params.request === 'restoring' && m.params.payload === undefined)));
    await cropTest.evaluate(() => window.testFailUndo());
    await cropTest.getByText('Old undo failed').waitFor();
    assert.equal(await dimensions(), '806 / 404');
    assert.ok(await button('Undo').isEnabled(), 'the same crop can be retried after failure');
    await cropTest.evaluate(() => { window.testCommitUndo = null; });
    await button('Undo').click();
    await cropTest.waitForFunction(() => window.testCommitUndo);
    await select('two');
    assert.equal(await board.locator('.box-annotation-rect').count(), 0);
    await cropTest.evaluate(() => { window.testDelayUndo = false; window.testCommitUndo(); });
    await select('one');
    assert.equal(await dimensions(), '960 / 480');
    await openCrop();
    await apply.click();
    await cropTest.waitForFunction(() => window.testMessages.filter(({ method, params }) =>
      method === 'image.updatePage' && !params.layoutPage).length === 2);
    await cropTest.evaluate(() => window.testNewWorkspace());
    await cropTest.waitForFunction(() => !document.querySelector('.crop-window'));
    const dirtyBefore = await cropTest.evaluate(() => window.testMessages.filter(({ method }) => method === 'workspace.changed').length);
    await commit();
    assert.equal(await dimensions(), '960 / 480');
    assert.equal(await cropTest.evaluate(() => window.testMessages.filter(({ method }) => method === 'workspace.changed').length), dirtyBefore);

    await cropTest.keyboard.press('p');
    await draw(0.57, 0.50, 0, 0);
    await cropTest.keyboard.press('Escape');
    const point = board.locator('.annotation-badge-anchor').first();
    const pointX = () => point.evaluate((el) => parseFloat(el.style.left));
    const originalPointX = await pointX();
    const zoom = button('Toggle actual pixel size');
    await zoom.click();
    await cropTest.waitForFunction(() =>
      Math.abs(document.querySelector('.artboard').getBoundingClientRect().width * devicePixelRatio - 960) < 1);
    const transform = () => board.evaluate((el) => el.style.transform);
    const actualTransform = await transform();

    await cropTest.keyboard.press('e');
    await openCrop();
    await apply.click();
    await cropTest.waitForFunction(() => window.testMessages.filter(({ method, params }) =>
      method === 'image.updatePage' && !params.layoutPage).length === 3);
    await cropTest.keyboard.press('e');
    assert.equal(await cropTest.locator('.explode-btn').getAttribute('aria-pressed'), 'false');
    await cropTest.keyboard.press('v');
    const position = await point.locator('button').boundingBox();
    await cropTest.mouse.move(position.x + position.width / 2, position.y + position.height / 2);
    await cropTest.mouse.down();
    await cropTest.mouse.move(position.x + 43, position.y + 28);
    assert.notEqual(await pointX(), originalPointX);
    await commit();
    await cropTest.waitForFunction(() => document.querySelector('.artboard').style.aspectRatio === '806 / 404');
    await cropTest.mouse.up();
    assert.ok(Math.abs(await pointX() - (originalPointX * 960 / 100 - 77) * 100 / 806) < 0.01);
    assert.match(await button('Select and Move').getAttribute('class'), /active/);
    assert.equal(await transform(), actualTransform);
    for (let i = 0; i < 2; i++) {
      await cropTest.evaluate(() => window.dispatchEvent(new Event('resize')));
      assert.equal(await transform(), actualTransform);
    }
    await cropTest.setViewportSize({ width: 1270, height: 810 });
    await cropTest.waitForFunction(() =>
      Math.abs(document.querySelector('.artboard').getBoundingClientRect().width * devicePixelRatio - 806) < 1);
    await button('Undo').click();
    assert.equal(await dimensions(), '960 / 480');
    assert.equal(await pointX(), originalPointX);

    await select('two');
    await openCrop();
    await apply.click();
    await cropTest.waitForFunction(() => window.testMessages.filter(({ method, params }) =>
      method === 'image.updatePage' && !params.layoutPage).length === 4);
    await cropTest.evaluate(() => {
      const deleted = window.testPages.findIndex(({ id }) => id === 'two');
      window.testPages.splice(deleted, 1);
      window.testPublishPages();
    });
    await cropTest.locator('[data-page-id="two"]').waitFor({ state: 'detached' });
    assert.deepEqual(await cropTest.evaluate(() => window.testMessages.filter(({ method }) => method === 'image.updatePage')
      .map(({ params }) => [params.generation, Boolean(params.layoutPage)])),
    [[1, false], [1, true], [1, true], [1, false], [2, false], [2, true], [2, false]]);
    const changesAfterDelete = await cropTest.evaluate(() =>
      window.testMessages.filter(({ method }) => method === 'workspace.changed').length);
    await commit();
    assert.equal(await dimensions(), '960 / 480');
    assert.equal(await cropTest.evaluate(() =>
      window.testMessages.filter(({ method }) => method === 'workspace.changed').length), changesAfterDelete);
  });

  assert.deepEqual(errors, []);
});

