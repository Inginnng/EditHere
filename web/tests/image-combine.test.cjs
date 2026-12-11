const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const { pathToFileURL } = require('node:url');
const { chromium } = require(process.env.EDITHERE_PLAYWRIGHT_MODULE || '../../frontend/node_modules/playwright-core');

test('offline image composition preserves pixels, original pages and new annotations', async (t) => {
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const page = await browser.newPage({ locale: 'en-US', offline: true, viewport: { width: 1200, height: 800 } });
  page.setDefaultTimeout(8000);
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.goto(pathToFileURL(path.resolve(__dirname, '../EditHere.html')).href);
  await page.locator('#combine-empty').click();
  const dialog = page.getByRole('dialog', { name: 'Combine images' });
  const dispatchImages = (target, type, fixtures) => target.evaluate(async (element, { type, fixtures }) => {
    const dataTransfer = new DataTransfer();
    for (const [name, color, width, height] of fixtures) {
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      const ctx = canvas.getContext('2d');
      ctx.fillStyle = color;
      ctx.fillRect(0, 0, width, height);
      const blob = await new Promise(resolve => canvas.toBlob(resolve, 'image/png'));
      dataTransfer.items.add(new File([blob], name, { type: 'image/png' }));
    }
    const options = { bubbles: true, cancelable: true };
    element.dispatchEvent(type === 'paste'
      ? new ClipboardEvent(type, { ...options, clipboardData: dataTransfer })
      : new DragEvent(type, { ...options, dataTransfer }));
  }, { type, fixtures });
  await dispatchImages(dialog, 'paste', [['settings.png', 'red', 100, 60]]);
  await dialog.getByText('settings.png', { exact: true }).waitFor();
  assert.equal(await dialog.getByRole('button', { name: 'Create image' }).isDisabled(), true);
  await dispatchImages(dialog, 'paste', [['other.png', 'green', 60, 80], ['result.png', 'blue', 50, 50]]);
  await dispatchImages(dialog, 'drop', [['drop.png', 'black', 30, 30]]);
  await dialog.getByText('drop.png', { exact: true }).waitFor();
  for (const name of ['other.png', 'drop.png']) await dialog.getByRole('button', { name: 'Remove · ' + name }).click();
  const rows = dialog.locator('li');
  await rows.nth(1).dragTo(rows.nth(0));
  assert.deepEqual(await rows.locator('span').allTextContents(), ['result.png', 'settings.png']);
  await dialog.getByLabel('Layout').selectOption('vertical');
  await dialog.getByLabel('Alignment').selectOption('center');
  await dialog.getByLabel('Spacing').selectOption('24');
  await dialog.getByLabel('Background').selectOption('');
  await dialog.getByText('100 × 134 px').waitFor();
  await dialog.getByRole('button', { name: 'Create image' }).click();
  await dialog.waitFor({ state: 'hidden' });
  await page.locator('#stage').waitFor();
  assert.equal(await page.evaluate(() => EditHereWeb.project().kind), 'image');
  const canvas = page.locator('#canvas');
  assert.deepEqual(await canvas.evaluate(element => {
    const ctx = element.getContext('2d');
    return [[50, 10], [5, 10], [50, 60], [50, 100]].map(([x, y]) => [...ctx.getImageData(x, y, 1, 1).data]);
  }), [[0, 0, 255, 255], [0, 0, 0, 0], [0, 0, 0, 0], [255, 0, 0, 255]]);

  await page.keyboard.press('p');
  await page.locator('#stage').click();
  await page.locator('#note-text').fill('This setting changes the result');
  await page.locator('#note-form button[type="submit"]').click();
  const original = await page.evaluate(() => EditHereWeb.project().document);
  assert.equal(original.notes[0].text, 'This setting changes the result');
  const feedback = await page.evaluate(() => EditHereWeb.feedback());
  assert.equal(feedback.objects[0].annotations[0].text, original.notes[0].text);

  await dispatchImages(page.locator('body'), 'drop', [['another.png', 'green', 60, 80]]);
  await page.locator('#page-list [data-page]').nth(1).waitFor();
  await page.locator('#combine-pages').click();
  await dialog.getByText('172 × 134 px').waitFor();
  await dialog.getByRole('button', { name: 'Create image' }).click();
  await dialog.waitFor({ state: 'hidden' });
  const result = await page.evaluate(() => EditHereWeb.project());
  assert.equal(result.kind, 'set');
  assert.equal(result.pages.length, 3);
  assert.equal(result.pages[0].id, original.id);
  assert.deepEqual(result.pages[0].notes, original.notes);
  assert.deepEqual(result.pages[2].notes, []);
  assert.deepEqual([result.pages[2].width, result.pages[2].height], [172, 134]);
  assert.deepEqual(errors, []);
});
