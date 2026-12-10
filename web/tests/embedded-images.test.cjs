const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const { pathToFileURL } = require('node:url');
const test = require('node:test');
const { chromium } = require(process.env.EDITHERE_PLAYWRIGHT_MODULE || '../../frontend/node_modules/playwright-core');
const F = require('../src/feedback.js');
const B = require('../src/bundle.js');

test('offline image drop, resize, editable project and feedback bundle', async (t) => {
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const context = await browser.newContext({ offline: true, acceptDownloads: true, viewport: { width: 1360, height: 900 } });
  const html = pathToFileURL(path.resolve(__dirname, '../EditHere.html')).href;
  const page = await context.newPage();
  page.setDefaultTimeout(8000);
  const errors = [];
  context.on('page', current => current.on('pageerror', error => errors.push(error.message)));
  page.on('pageerror', error => errors.push(error.message));
  await page.goto(html);
  const original = await page.evaluate(() => {
    const canvas = document.createElement('canvas');
    canvas.width = 600; canvas.height = 400;
    const ctx = canvas.getContext('2d');
    ctx.fillStyle = '#f2f2f2'; ctx.fillRect(0, 0, 600, 400);
    return canvas.toDataURL('image/png').split(',')[1];
  });
  await page.locator('#file-input').setInputFiles({ name: 'Canvas.png', mimeType: 'image/png', buffer: Buffer.from(original, 'base64') });
  const stage = page.locator('#stage');
  await stage.waitFor();
  assert.equal(await stage.evaluate(element => {
    const dataTransfer = new DataTransfer();
    dataTransfer.setData('text/uri-list', 'https://example.invalid/');
    const event = new DragEvent('drop', { dataTransfer, bubbles: true, cancelable: true });
    element.dispatchEvent(event);
    return event.defaultPrevented;
  }), true);
  const box = await stage.boundingBox();
  const drop = (type, { x = box.x + box.width / 2, y = box.y + box.height / 2, alt = false, imports = false, count = 1 } = {}) =>
    page.evaluate(async ({ type, x, y, alt, imports, count }) => {
      const source = document.createElement('canvas');
      source.width = 120; source.height = 60;
      const ctx = source.getContext('2d');
      ctx.fillStyle = '#14ba68'; ctx.fillRect(0, 0, 120, 60);
      const blob = await new Promise(resolve => source.toBlob(resolve));
      const dataTransfer = new DataTransfer();
      for (let i = 0; i < count; ++i) dataTransfer.items.add(imports
        ? new File(['{}'], 'saved.edithere-web.json', { type: 'application/json' })
        : new File([blob], `Logo ${i + 1}.png`, { type: 'image/png' }));
      document.elementFromPoint(x, y).dispatchEvent(new DragEvent(type, {
        dataTransfer, clientX: x, clientY: y, altKey: alt, bubbles: true, cancelable: true,
      }));
    }, { type, x, y, alt, imports, count });

  await drop('dragenter', { imports: true });
  assert.equal(await page.locator('.image-drop-overlay').count(), 0);
  await drop('dragleave');
  await drop('dragenter');
  await page.locator('.image-drop-embed.is-active').waitFor();
  await page.locator('.image-drop-aim').waitFor();
  await page.keyboard.press('Escape');
  await page.locator('.image-drop-overlay').waitFor({ state: 'detached' });
  await drop('dragleave');
  await drop('dragenter', { x: 25, y: 25 });
  await page.locator('.image-drop-top.is-active').waitFor();
  await drop('dragover');
  await page.locator('.image-drop-embed.is-active').waitFor();
  await drop('drop', { count: 2 });
  const outline = page.locator('#embedded-outline');
  await outline.waitFor();
  assert.equal(await outline.locator('[data-embed-handle]').count(), 8);

  async function project(current) {
    const downloaded = current.waitForEvent('download');
    await current.keyboard.press('Control+Shift+s');
    return JSON.parse(await fs.readFile(await (await downloaded).path(), 'utf8'));
  }
  async function dragHandle(handle, dx, dy, shift) {
    const corner = await outline.locator(`[data-embed-handle="${handle}"]`).boundingBox();
    const x = corner.x + corner.width / 2, y = corner.y + corner.height / 2;
    if (shift) await page.keyboard.down('Shift');
    await page.mouse.move(x, y);
    await page.mouse.down();
    await page.mouse.move(x + dx, y + dy, { steps: 4 });
    await page.mouse.up();
    if (shift) await page.keyboard.up('Shift');
  }
  const firstSave = await project(page);
  const inserted = firstSave.document.embeddedImages;
  assert.deepEqual(inserted.map(({ name }) => name), ['Logo 1.png', 'Logo 2.png']);
  assert.equal(inserted[1].rect.x1 - inserted[0].rect.x1, 24);
  assert.equal(inserted[1].rect.y1 - inserted[0].rect.y1, 24);
  assert.equal(firstSave.document.image, 'data:image/png;base64,' + original);
  await dragHandle('e', 48, 0, false);
  const stretched = (await project(page)).document.embeddedImages[1].rect;
  assert.ok(stretched.x2 > inserted[1].rect.x2 + 20);
  assert.equal(stretched.y2, inserted[1].rect.y2);
  await dragHandle('se', 12, 42, true);
  const resized = await project(page);
  const placed = resized.document.embeddedImages[1].rect;
  assert.ok(Math.abs((placed.x2 - placed.x1) / (placed.y2 - placed.y1) - 2) < 1e-8);
  await page.keyboard.press('Backspace');
  assert.equal((await project(page)).document.embeddedImages.length, 1);
  await page.keyboard.press('Control+z');
  assert.deepEqual((await project(page)).document.embeddedImages[1].rect, placed);
  await page.keyboard.press('Meta+Shift+z');
  assert.equal((await project(page)).document.embeddedImages.length, 1);
  await page.keyboard.press('Meta+z');
  assert.deepEqual((await project(page)).document.embeddedImages[1].rect, placed);

  await page.locator('#toggle-annotations').click();
  const pixel = await page.locator('#canvas').evaluate(canvas => [...canvas.getContext('2d').getImageData(324, 224, 1, 1).data]);
  assert.deepEqual(pixel, [20, 186, 104, 255]);
  await page.locator('#export').click();
  const download = page.waitForEvent('download');
  await page.locator('#download-json').click();
  const entries = B.unzip(new Uint8Array(await fs.readFile(await (await download).path())));
  const json = [...entries].find(([name]) => name.endsWith('.json'))[1];
  const feedback = F.normalizeImage(JSON.parse(Buffer.from(json).toString('utf8')));
  assert.equal(feedback.objects.length, 0);
  assert.deepEqual(feedback.embeddedImages[1].rect, placed);
  assert.equal(feedback.embeddedImages[1].relativeRect.x1, placed.x1 / 600);
  const preview = Buffer.from(entries.get(feedback.image.preview)).toString('base64');
  const previewPixel = await page.evaluate(async data => {
    const image = new Image(); image.src = 'data:image/png;base64,' + data;
    await image.decode();
    const canvas = document.createElement('canvas'); canvas.width = image.width; canvas.height = image.height;
    const ctx = canvas.getContext('2d'); ctx.drawImage(image, 0, 0);
    return [...ctx.getImageData(324, 224, 1, 1).data];
  }, preview);
  assert.deepEqual(previewPixel, pixel);
  await page.keyboard.press('Escape');
  await drop('drop', { alt: true });
  await page.locator('#set-bar').waitFor();
  assert.equal(await page.locator('[data-page]').count(), 2);

  const reopened = await context.newPage();
  reopened.setDefaultTimeout(8000);
  await reopened.goto(html);
  resized.document.notes.push({
    id: 'covering-note', text: 'Review the logo',
    source: { x1: placed.x1 - 10, y1: placed.y1 - 10, x2: placed.x2 + 10, y2: placed.y2 + 10 },
  });
  await reopened.locator('#file-input').setInputFiles({
    name: 'Canvas.edithere-web.json', mimeType: 'application/json', buffer: Buffer.from(JSON.stringify(resized)),
  });
  await reopened.locator('#stage').waitFor();
  await reopened.keyboard.press('v');
  const reopenedBox = await reopened.locator('#stage').boundingBox();
  const x = reopenedBox.x + (placed.x1 + placed.x2) / 2 / 600 * reopenedBox.width;
  const y = reopenedBox.y + (placed.y1 + placed.y2) / 2 / 400 * reopenedBox.height;
  await reopened.mouse.move(x, y);
  await reopened.mouse.down();
  await reopened.mouse.move(x + 36, y + 24, { steps: 4 });
  await reopened.mouse.up();
  assert.ok((await project(reopened)).document.embeddedImages[1].rect.x1 > placed.x1);
  await reopened.keyboard.press('Delete');
  assert.equal((await project(reopened)).document.embeddedImages.length, 1);
  assert.deepEqual(errors, []);
});
