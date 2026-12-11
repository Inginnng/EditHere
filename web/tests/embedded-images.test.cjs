const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const { pathToFileURL } = require('node:url');
const test = require('node:test');
const { chromium } = require(process.env.EDITHERE_PLAYWRIGHT_MODULE || '../../frontend/node_modules/playwright-core');
const F = require('../src/feedback.js');
const B = require('../src/bundle.js');
const html = pathToFileURL(path.resolve(__dirname, '../EditHere.html')).href;

test('rotated placement keeps an annotation rectangle at the canvas edge', async () => {
  const geometry = (await import('../../shared/embedded-images.mjs')).default;
  const image = {rect:{x1:-15+5e-9,y1:0,x2:5+5e-9,y2:10},rotation:90};
  const bounds = {width:160,height:120};
  assert.equal(geometry.visiblePlacement(image,bounds),true);
  assert.deepEqual(geometry.annotationRect(image,bounds),{x1:0,y1:0,x2:1,y2:15});
});

test('embedded image import keeps bitmap bytes, normalizes EXIF, and scales large or vector images', async (t) => {
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const page = await browser.newPage({ offline: true });
  await page.goto(html);
  const result = await page.evaluate(async () => {
    const E = EditHereEmbeddedImages;
    const I = EditHereImage;
    const makeImage = async (width, height, mime) => {
      const canvas = document.createElement('canvas');
      canvas.width = width; canvas.height = height;
      const ctx = canvas.getContext('2d');
      for (const [x, y, color] of [[0, 0, 'red'], [1, 0, 'blue'], [0, 1, 'lime'], [1, 1, 'yellow']]) {
        ctx.fillStyle = color;
        ctx.fillRect(x * width / 2, y * height / 2, width / 2, height / 2);
      }
      return new Promise(resolve => canvas.toBlob(resolve, mime));
    };
    const read = async (source, name, type = source.type) => (await E.readFiles([new File([source], name, { type })]))[0];
    const getPixels = async (image, points) => {
      const canvas = document.createElement('canvas');
      canvas.width = image.naturalWidth; canvas.height = image.naturalHeight;
      const ctx = canvas.getContext('2d');
      E.draw(ctx, {...image, rect:{x1:0,y1:0,x2:canvas.width,y2:canvas.height}}, await E.bitmap(image));
      return points.map(([x,y]) => [...ctx.getImageData(x,y,1,1).data]);
    };
    const jpg = await makeImage(120, 60, 'image/jpeg');
    const webp = await makeImage(120, 60, 'image/webp');
    const png = await makeImage(120, 60, 'image/png');
    const gif = new Blob([Uint8Array.from(atob('R0lGODlhDAAIAIEAAP8AAAAAAAAAAAAAACH/C05FVFNDQVBFMi4wAwEAAAAh+QQACgAAACwAAAAADAAIAAAIEgABCBxIsKDBgwgTKlzIsGHBgAAh+QQBCgABACwAAAAADAAIAIEAAP8AAAAAAAAAAAAIEgABCBxIsKDBgwgTKlzIsGHBgAA7'), c => c.charCodeAt(0))], { type: 'image/gif' });
    // 1×1 24-bit BMP, with one padded BGR row.
    const bmp = new Blob([Uint8Array.from('424d3a0000000000000036000000280000000100000001000000010018000000000004000000000000000000000000000000000000000000ff00'.match(/../g), value => parseInt(value, 16))], { type: 'image/bmp' });
    const originals = [];
    for (const [blob, name] of [[jpg,'a.jpg'],[webp,'a.webp'],[png,'a.png'],[gif,'a.gif'],[bmp,'a.bmp']]) {
      const stored = await read(blob, name, '');
      const bytes = new Uint8Array(await blob.arrayBuffer());
      originals.push(stored.mimeType === blob.type && stored.dataUrl === 'data:' + blob.type + ';base64,' + btoa(String.fromCharCode(...bytes)));
    }
    const gifPixels = await getPixels(await read(gif, 'a.gif'), [[6,4]]);
    const jpegBytes = new Uint8Array(await jpg.arrayBuffer());
    const exif = Uint8Array.from('ffe100224578696600004d4d002a00000008000101120003000000010001000000000000'.match(/../g), value => parseInt(value, 16));
    const oriented = [];
    for (const orientation of [2, 3, 4, 6]) {
      exif[29] = orientation;
      const image = await read(new Blob([jpegBytes.subarray(0,2),exif,jpegBytes.subarray(2)],{type:'image/jpeg'}), 'orientation.jpg');
      const { bytes } = I.dataBytes(image.dataUrl);
      oriented.push({size:[image.naturalWidth,image.naturalHeight], mime:image.mimeType,
        orientation:I.headerDimensions(bytes,image.mimeType).orientation, pixel:(await getPixels(image,[[10,10]]))[0]});
    }
    const svgs = [];
    for (const attributes of ['viewBox="0 0 24 12"', 'width="24" height="12"', 'style="width:18pt;height:9pt"']) {
      const image = await read(`<svg xmlns="http://www.w3.org/2000/svg" ${attributes}><rect width="12" height="12" fill="#ff0000"/></svg>`, 'a.svg', 'image/svg+xml');
      svgs.push({size:[image.naturalWidth,image.naturalHeight],mime:image.mimeType,pixels:await getPixels(image,[[511,100],[512,100]])});
    }
    const large = await read(await makeImage(8002,4000,'image/png'), 'large.png');
    const resizedJpeg = await read(await makeImage(32768,2,'image/jpeg'), 'large.jpg');
    const errorCode = async (job) => {try {await job();return null;} catch(error) {return error.code;}};
    return { originals, gifPixels, oriented, svgs, large:[large.naturalWidth,large.naturalHeight],
      resizedJpeg:[resizedJpeg.naturalWidth,resizedJpeg.naturalHeight,resizedJpeg.mimeType], errors:[
        await errorCode(() => read('unsupported','photo.heic','image/heic')),
        await errorCode(() => read('broken','photo.png','image/png')),
        await errorCode(() => E.readFiles([{size:I.limits.bytes+1}])),
        await errorCode(() => E.readFiles(Array(33).fill(jpg))),
        await errorCode(() => E.readFiles([new File([jpg],'a.jpg')],[],I.limits.projectBytes)),
      ] };
  });
  assert.deepEqual(result.originals, [true,true,true,true,true]);
  assert.deepEqual(result.gifPixels, [[255,0,0,255]]);
  const expectedColors = [[0,0,255],[255,255,0],[0,255,0],[0,255,0]];
  result.oriented.forEach(({size,mime,orientation,pixel},index) => {
    assert.deepEqual(size,index===3?[60,120]:[120,60]);
    assert.equal(mime,'image/jpeg');
    assert.equal(orientation,1);
    assert.ok(expectedColors[index].every((channel,i) => Math.abs(channel-pixel[i])<5),pixel.join(','));
  });
  for (const svg of result.svgs) assert.deepEqual(svg,{size:[1024,512],mime:'image/png',pixels:[[255,0,0,255],[0,0,0,0]]});
  assert.ok(result.large[0]*result.large[1]<=32_000_000);
  assert.ok(Math.abs(result.large[0]/result.large[1]-8002/4000)<0.001);
  assert.deepEqual(result.resizedJpeg,[32767,2,'image/jpeg']);
  assert.deepEqual(result.errors,['unsupported_format','decode_failed','file_too_large','too_many_images','budget_exceeded']);
});

test('offline image drop, resize, editable project and feedback bundle', async (t) => {
  const browser = await chromium.launch({ executablePath: process.env.EDITHERE_BROWSER_PATH, headless: true });
  t.after(() => browser.close());
  const context = await browser.newContext({ offline: true, acceptDownloads: true, viewport: { width: 1360, height: 900 } });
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
      for (let i = 0; i < count; ++i) {
        const jpg = i === 1 ? await new Promise(resolve => source.toBlob(resolve, 'image/jpeg')) : null;
        dataTransfer.items.add(imports ? new File(['{}'], 'saved.edithere-web.json', { type: 'application/json' })
          : new File([jpg ?? blob], `Logo ${i + 1}.${jpg?'jpg':'png'}`, { type: jpg?'image/jpeg':'image/png' }));
      }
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
  assert.equal(await outline.locator('.embedded-image-handle').count(), 8);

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
  async function rotateBy(degrees, snap) {
    const r = await outline.boundingBox(), h = await outline.locator('[data-embed-handle="rotate"]').boundingBox();
    const cx = r.x+r.width/2, cy = r.y+r.height/2, x = h.x+h.width/2, y = h.y+h.height/2;
    const angle = degrees*Math.PI/180, dx = x-cx, dy = y-cy;
    if(snap) await page.keyboard.down('Shift');
    await page.mouse.move(x,y);
    await page.mouse.down();
    await page.mouse.move(cx+dx*Math.cos(angle)-dy*Math.sin(angle),cy+dx*Math.sin(angle)+dy*Math.cos(angle),{steps:5});
    const value = Number((await outline.locator('.embedded-image-angle').textContent()).slice(0,-1));
    await page.mouse.up();
    if(snap) await page.keyboard.up('Shift');
    return value;
  }
  const firstSave = await project(page);
  const inserted = firstSave.document.embeddedImages;
  assert.deepEqual(inserted.map(({ name, mimeType }) => [name, mimeType]), [['Logo 1.png','image/png'],['Logo 2.jpg','image/jpeg']]);
  assert.equal(inserted[1].rect.x1 - inserted[0].rect.x1, 24);
  assert.equal(inserted[1].rect.y1 - inserted[0].rect.y1, 24);
  assert.equal(firstSave.document.image, 'data:image/png;base64,' + original);
  assert.deepEqual(firstSave.document.notes.map(note => [note.embeddedImageId,note.text]), inserted.map(image => [image.id,'']));
  const cards = page.locator('#notes .note-card');
  const pins = page.locator('#pins .embedded-note-pin');
  assert.deepEqual(await cards.locator('.note-number').allTextContents(), ['1','2']);
  assert.deepEqual(await pins.allTextContents(), ['1','2']);
  await cards.first().click();
  assert.ok(await cards.first().evaluate(card => card.classList.contains('selected')));
  await cards.first().locator('[data-edit]').click();
  assert.equal(await page.locator('#note-text').getAttribute('required'), null);
  await page.locator('#note-text').fill('Temporary');
  await page.locator('#note-text').press('Control+Enter');
  await cards.first().locator('[data-edit]').click();
  await page.locator('#note-text').fill('');
  await page.locator('#note-text').press('Control+Enter');
  await cards.nth(1).locator('[data-edit]').click();
  await page.locator('#note-text').fill('  Keep the logo  ');
  await page.locator('#note-text').press('Control+Enter');
  await dragHandle('e', 48, 0, false);
  const stretched = (await project(page)).document.embeddedImages[1].rect;
  assert.ok(stretched.x2 > inserted[1].rect.x2 + 20);
  assert.equal(stretched.y2, inserted[1].rect.y2);
  await dragHandle('se', 12, 42, true);
  const rotated = await rotateBy(37,false);
  assert.ok(Math.abs(rotated-37)<3 && rotated%15!==0);
  assert.equal(await rotateBy(20,true),60);
  await page.keyboard.press('Control+z');
  assert.equal((await project(page)).document.embeddedImages[1].rotation,rotated);
  await page.keyboard.press('Control+y');
  const resized = await project(page);
  assert.equal(resized.document.embeddedImages[1].rotation,60);
  const placed = resized.document.embeddedImages[1].rect;
  const geometry = (await import('../../shared/embedded-images.mjs')).default;
  const expectedSource = geometry.annotationRect(resized.document.embeddedImages[1], {width:600,height:400});
  assert.deepEqual(resized.document.notes[1].source, expectedSource);
  assert.equal(resized.document.notes[1].text, 'Keep the logo');
  assert.ok(Math.abs((placed.x2 - placed.x1) / (placed.y2 - placed.y1) - 2) < 1e-8);
  await page.keyboard.press('Backspace');
  const deleted = (await project(page)).document;
  assert.equal(deleted.embeddedImages.length, 1);
  assert.equal(deleted.notes.length, 1);
  await page.keyboard.press('Control+z');
  const undone = (await project(page)).document;
  assert.deepEqual(undone.embeddedImages[1].rect, placed);
  assert.deepEqual(undone.notes, resized.document.notes);
  await page.keyboard.press('Meta+Shift+z');
  assert.equal((await project(page)).document.embeddedImages.length, 1);
  await page.keyboard.press('Meta+z');
  assert.deepEqual((await project(page)).document.embeddedImages[1].rect, placed);

  await cards.nth(1).click();
  await outline.waitFor();
  await page.locator('#toggle-annotations').click();
  assert.equal(await pins.count(), 0);
  assert.equal(await outline.isVisible(), false);
  const pixel = await page.locator('#canvas').evaluate(canvas => [...canvas.getContext('2d').getImageData(324, 224, 1, 1).data]);
  assert.ok([20, 186, 104, 255].every((channel,i) => Math.abs(pixel[i]-channel)<5));
  await page.locator('#export').click();
  const download = page.waitForEvent('download');
  await page.locator('#download-json').click();
  const entries = B.unzip(new Uint8Array(await fs.readFile(await (await download).path())));
  const json = [...entries].find(([name]) => name.endsWith('.json'))[1];
  const feedback = F.normalizeImage(JSON.parse(Buffer.from(json).toString('utf8')));
  assert.equal(feedback.objects.length, 2);
  assert.ok(!Object.hasOwn(feedback, 'embeddedImages'));
  assert.deepEqual(feedback.objects[0].annotations, []);
  assert.deepEqual(feedback.objects[1].annotations, [{number:2,text:'Keep the logo'}]);
  assert.deepEqual(feedback.objects[1].source, expectedSource);
  assert.equal(feedback.objects[1].embeddedImage.relativeRect.x1, placed.x1 / 600);
  assert.equal(feedback.objects[1].embeddedImage.rotation,60);
  const preview = Buffer.from(entries.get(feedback.image.preview)).toString('base64');
  const anchor = geometry.annotationAnchor(resized.document.embeddedImages[1], {width:600,height:400});
  const [previewPixel,badgePixel] = await page.evaluate(async ({data,anchor}) => {
    const image = new Image(); image.src = 'data:image/png;base64,' + data;
    await image.decode();
    const canvas = document.createElement('canvas'); canvas.width = image.width; canvas.height = image.height;
    const ctx = canvas.getContext('2d'); ctx.drawImage(image, 0, 0);
    return [[...ctx.getImageData(324, 224, 1, 1).data],
      [...ctx.getImageData(Math.round(anchor.x)+8,Math.round(anchor.y),1,1).data]];
  }, {data:preview,anchor});
  assert.deepEqual(previewPixel, pixel);
  assert.deepEqual(badgePixel, [52,109,241,255]);
  await page.keyboard.press('Escape');
  await drop('drop', { alt: true });
  await page.locator('#set-bar').waitFor();
  assert.equal(await page.locator('[data-page]').count(), 2);
  assert.equal(await page.locator('.page-count').textContent(), '2');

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
  assert.equal(await reopened.locator('#notes .note-card').nth(1).locator('p').textContent(), 'Keep the logo');
  await reopened.keyboard.press('v');
  const reopenedBox = await reopened.locator('#stage').boundingBox();
  const x = reopenedBox.x + (placed.x1 + placed.x2) / 2 / 600 * reopenedBox.width;
  const y = reopenedBox.y + (placed.y1 + placed.y2) / 2 / 400 * reopenedBox.height;
  await reopened.mouse.move(x, y);
  await reopened.mouse.down();
  await reopened.mouse.move(x + 36, y + 24, { steps: 4 });
  await reopened.mouse.up();
  assert.ok((await project(reopened)).document.embeddedImages[1].rect.x1 > placed.x1);
  assert.equal((await project(reopened)).document.embeddedImages[1].rotation,60);
  await reopened.keyboard.press('Delete');
  assert.equal((await project(reopened)).document.embeddedImages.length, 1);
  const restored = await context.newPage();
  await restored.goto(html);
  const legacy = structuredClone(resized);
  legacy.document.notes = legacy.document.notes.filter(note => !note.embeddedImageId);
  await restored.locator('#file-input').setInputFiles({
    name:'Legacy.edithere-web.json',mimeType:'application/json',buffer:Buffer.from(JSON.stringify(legacy)),
  });
  await restored.locator('#stage').waitFor();
  const migrated = await project(restored);
  assert.deepEqual(migrated.document.notes.slice(1).map(note => [note.embeddedImageId,note.text]),
    inserted.map(image => [image.id,'']));
  const cropBox = await restored.locator('#stage').boundingBox();
  await restored.locator('#crop-canvas').click();
  await restored.mouse.move(cropBox.x+cropBox.width*.05,cropBox.y+cropBox.height*.05);
  await restored.mouse.down();
  await restored.mouse.move(cropBox.x+cropBox.width*.2,cropBox.y+cropBox.height*.2,{steps:4});
  await restored.mouse.up();
  await restored.waitForFunction(() => document.querySelector('#canvas').width===90);
  const cropped = (await project(restored)).document;
  assert.equal(cropped.embeddedImages, undefined);
  assert.deepEqual(cropped.notes, []);
  await restored.keyboard.press('Control+z');
  assert.deepEqual((await project(restored)).document.notes, migrated.document.notes);
  await restored.locator('#stage').evaluate(async (stage) => {
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = 20;
    const blob = await new Promise(resolve => canvas.toBlob(resolve));
    const clipboardData = new DataTransfer();
    clipboardData.items.add(new File([blob],'clipboard.png',{type:'image/png'}));
    stage.dispatchEvent(new ClipboardEvent('paste',{clipboardData,bubbles:true,cancelable:true}));
  });
  await restored.locator('#notes .note-card').filter({hasText:'clipboard.png'}).waitFor();
  const pasted = (await project(restored)).document;
  assert.equal(pasted.notes.at(-1).embeddedImageId,pasted.embeddedImages.at(-1).id);

  const fullProject = await context.newPage();
  await fullProject.goto(html);
  legacy.document.notes = Array.from({length:1000}, (_,i) => ({id:'old-'+i, source:null, text:'Original note'}));
  await fullProject.locator('#file-input').setInputFiles({
    name:'Full.edithere-web.json',mimeType:'application/json',buffer:Buffer.from(JSON.stringify(legacy)),
  });
  await fullProject.locator('#stage').waitFor();
  const full = (await project(fullProject)).document;
  assert.equal(full.notes.length,1002);
  assert.deepEqual(full.notes.slice(1000).map(note=>note.embeddedImageId),legacy.document.embeddedImages.map(image=>image.id));
  await fullProject.locator('#notes .note-card').last().locator('[data-edit]').click();
  await fullProject.locator('#note-text').fill('Keep the last logo');
  await fullProject.locator('#note-form button[type="submit"]').click();
  const fullFeedback = await fullProject.evaluate(() => EditHereWeb.feedback());
  assert.deepEqual(fullFeedback.objects.at(-1).annotations,[{number:1002,text:'Keep the last logo'}]);
  assert.deepEqual(errors, []);
});
