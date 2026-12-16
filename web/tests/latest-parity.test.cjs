'use strict';
// Browser regressions derived from tests/ui_test.cpp REG-110 and app/model.cpp.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { pathToFileURL } = require('node:url');
const L = require('../src/layout.js');
const { downloadText, readExportJson } = require('./export-test-utils.cjs');
const root = path.resolve(__dirname, '../..');
const output = path.join(__dirname, 'output/latest-parity');
const first = values => values.filter(Boolean).find(value => fs.existsSync(value));
const modulePath = first([process.env.EDITHERE_PLAYWRIGHT_MODULE, path.resolve(root, '../EditHere宣传/动画/node_modules/playwright-core'), path.join(root, 'node_modules/playwright-core')]);
const executablePath = first([process.env.EDITHERE_BROWSER_PATH, 'C:/Users/InGing/AppData/Local/ms-playwright/chromium-1228/chrome-win64/chrome.exe', 'C:/Program Files/Google/Chrome/Application/chrome.exe']);
assert(modulePath && executablePath, 'Set EDITHERE_PLAYWRIGHT_MODULE and EDITHERE_BROWSER_PATH.');
const { chromium } = require(modulePath);
const rect = (x1, y1, x2, y2) => ({ x1, y1, x2, y2 });

async function main() {
  fs.mkdirSync(output, { recursive: true });
  const browser = await chromium.launch({ executablePath, headless: true });
  const context = await browser.newContext({ offline: true, acceptDownloads: true, viewport: { width: 1280, height: 900 } });
  const page = await context.newPage(), errors = [], requests = [], results = [];
  page.on('pageerror', error => errors.push(String(error)));
  page.on('dialog', dialog => dialog.accept());
  context.on('request', request => { if (/^https?:/.test(request.url())) requests.push(request.url()); });
  async function checkpoint(name, action) { await action(); results.push(name); console.log('PASS ' + name); }
  async function importProject(project) {
    await page.locator('#file-input').setInputFiles({ name: 'native-order.edithere-web.json', mimeType: 'application/json', buffer: Buffer.from(JSON.stringify(project)) });
    await page.waitForFunction(() => document.body.dataset.busy !== 'true');
    await page.locator('#workspace').waitFor({ state: 'visible' });
  }
  async function savedProject() { return JSON.parse(await downloadText(page, '#save-project')); }
  async function ensurePanel() { if (await page.locator('body').getAttribute('data-inspector-open') !== 'true') await page.locator('#inspect-toggle').click(); }
  async function note(text) {
    await page.locator('#note-dialog').waitFor({ state: 'visible' }); await page.locator('#note-text').fill(text);
    await page.locator('#note-form [type="submit"]').click(); await page.locator('#note-dialog').waitFor({ state: 'hidden' });
  }
  async function globalNote(text) { await ensurePanel(); await page.locator('#global').click(); await note(text); }
  async function select(x, y) {
    const p = await page.locator('#stage').evaluate((stage, point) => { const b = stage.getBoundingClientRect(), c = document.querySelector('#canvas'); return { x: b.x + point.x * b.width / c.width, y: b.y + point.y * b.height / c.height }; }, { x, y });
    await page.locator('[data-mode="select"]').click(); await page.mouse.click(p.x, p.y); await ensurePanel();
    if (await page.locator('#geometry').isHidden()) await page.locator('#geometry-toggle').click();
    await page.locator('#geometry').waitFor({ state: 'visible' });
    if (!await page.locator('#geometry-details').evaluate(details => details.open)) await page.locator('#geometry-details summary').click();
  }
  async function move(x, y) { await page.locator('#gx').fill(String(x)); await page.locator('#gy').fill(String(y)); await page.locator('#apply-geometry').click(); }
  async function exported() { await page.locator('#export').click(); const value = await readExportJson(page); await page.locator('[data-close="export-dialog"]').click(); return value; }
  async function cards() { return page.locator('.note-card').evaluateAll(elements => elements.map(element => ({ id: element.dataset.note, number: element.querySelector('.note-number').textContent, text: element.querySelector('p').textContent, empty: element.classList.contains('movement-empty') }))); }
  let current = 'load';
  try {
    await page.goto(pathToFileURL(path.join(root, 'web/EditHere.html')).href); await page.evaluate(()=>{const el=document.querySelector('#embed-image');el.checked=true;});
    const image = await page.evaluate(() => { const c = document.createElement('canvas'); c.width = 400; c.height = 220; const p = c.getContext('2d'); p.fillStyle = '#edf1f8'; p.fillRect(0, 0, 400, 220); p.fillStyle = '#e74c3c'; p.fillRect(20, 30, 50, 40); p.fillStyle = '#34ad89'; p.fillRect(70, 30, 50, 40); return c.toDataURL('image/png'); });
    const layout = L.create(400, 220), left = rect(20, 30, 70, 70), right = rect(70, 30, 120, 70);
    L.addRegion(layout, left); L.addRegion(layout, right);
    const fixture = { schemaVersion: 'edithere-web-project-1', kind: 'image', name: 'native-order.png', width: 400, height: 220, document: { id: 'native-order', timestampUs: null, image, layout, notes: [] } };
    let emptyProject, textProject, movementId;
    const at = async (x,y) => page.locator('#stage').evaluate((stage, point) => {
      const box=stage.getBoundingClientRect();
      return {x:box.x+point.x*box.width/400,y:box.y+point.y*box.height/220};
    },{x,y});
    async function drag(x1,y1,x2,y2){
      const a=await at(x1,y1),b=await at(x2,y2);
      await page.mouse.move(a.x,a.y);await page.mouse.down();await page.mouse.move(b.x,b.y,{steps:5});await page.mouse.up();
    }
    current = 'smart split inside detection';
    await checkpoint('Smart Select drags cut movable slices only in Explode while clicks still annotate the detected region', async () => {
      const parent=rect(10,15,250,160), detected=L.create(400,220,[{bounds:parent}]);
      await importProject({...fixture,document:{...fixture.document,layout:detected}});
      assert.equal(await page.locator('#explode').getAttribute('aria-pressed'),'true');
      await page.locator('[data-mode="select"]').click();
      await page.keyboard.press('b');
      await drag(20,30,70,70);
      assert(await page.locator('#note-dialog').isHidden(),'a Smart Select drag should cut instead of opening the note editor');
      assert.equal(await page.locator('#overlay [data-handle]').count(),8);
      assert.equal((await cards()).length,0);
      await drag(45,50,145,100);
      const moved=(await savedProject()).document.layout;
      const child=moved.groups.find(g=>g.id!==detected.groups[0].id);
      assert.deepEqual(L.bounds(moved,child.id),rect(120,80,170,120));
      assert.deepEqual(L.bounds(moved,detected.groups[0].id),parent);
      await page.locator('#dismiss-detection').click();
      await page.keyboard.press('b');
      await drag(45,50,47,52);
      await note('智能点选');
      await page.locator('#explode').click();
      await drag(20,30,70,70);
      await note('普通框选');
      const saved=(await savedProject()).document;
      assert.deepEqual(saved.notes.map(n=>n.source),[parent,left]);
      assert.deepEqual(saved.layout.groups.map(g=>g.id),[detected.groups[0].id]);
    });
    current = 'manual split inside detection';
    await checkpoint('rectangle in Explode cuts through an automatic parent, then moves only the hand-drawn region', async () => {
      const detected = L.create(400, 220, [{bounds:rect(10, 15, 250, 160)}]);
      await importProject({...fixture,document:{...fixture.document,layout:detected}});
      const pixels=()=>page.locator('#canvas').evaluate(c=>c.toDataURL());
      const before=await pixels();
      await page.locator('[data-mode="select"]').click();
      const spot=await at(170,90);
      await page.mouse.move(spot.x,spot.y);
      const hoverBox=page.locator('#overlay rect').first();
      assert.equal(await hoverBox.getAttribute('width'),'240');
      const original=await hoverBox.elementHandle();
      await page.locator('#canvas').evaluate(c=>{
        const context=c.getContext('2d'),draw=context.drawImage;
        window.bitmapDraws=0;
        context.drawImage=function(...args){window.bitmapDraws++;return draw.apply(this,args);};
      });
      await page.mouse.move(spot.x+15,spot.y+10,{steps:8});
      assert(await original.evaluate(el=>el.isConnected),'hovering in the same region should keep its outline');
      assert.equal(await page.evaluate(()=>window.bitmapDraws),0,'hover must leave the bitmap untouched');
      await page.locator('#canvas').evaluate(c=>{delete c.getContext('2d').drawImage;delete window.bitmapDraws;});
      await page.mouse.click(spot.x,spot.y);
      await page.locator('#dismiss-detection').waitFor({state:'visible'});
      await page.screenshot({path:path.join(output,'dismiss-detection.png')});
      await page.locator('#dismiss-detection').click();
      assert.equal((await savedProject()).document.layout.groups.length,0);
      assert.equal(await pixels(),before);
      await page.locator('#undo').click();
      await page.mouse.click(spot.x,spot.y);
      await page.locator('#geometry-toggle').click();
      await page.locator('#component-note').click();await note('保留文字批注');
      await page.locator('#dismiss-detection').click();
      const preserved=await savedProject();
      assert.equal(preserved.document.notes[0].text,'保留文字批注');
      assert.equal(preserved.document.notes[0].groupId,undefined);
      assert.deepEqual(preserved.document.notes[0].source,rect(10,15,250,160));
      await importProject(preserved);
      assert.equal((await exported()).objects[0].annotations[0].text,'保留文字批注');
      await importProject({...fixture,document:{...fixture.document,layout:detected}});
      await page.locator('[data-mode="select"]').click();
      await page.mouse.click(spot.x,spot.y);
      await page.keyboard.press('Delete');
      assert.equal((await savedProject()).document.layout.groups.length,0);
      await page.locator('#undo').click();
      await page.mouse.click(spot.x,spot.y);
      await page.locator('[data-mode="rect"]').click();
      await drag(20,30,70,70);
      assert(await page.locator('#note-dialog').isHidden());
      const dismiss=page.locator('#dismiss-detection');
      await dismiss.waitFor({state:'visible'});
      const position=async (x,y)=>{
        const button=await dismiss.boundingBox(),top=await at(x,y);
        assert.ok(Math.abs(button.x+button.width/2-top.x)<1.5,'button tracks the center of the outline');
        assert.ok(Math.abs(button.y+button.height+8-top.y)<1.5,'button sits above the outline');
      };
      await position(45,30);
      assert.equal((await cards()).length,0);
      assert.equal(await pixels(),before);
      await drag(45,50,145,100);
      assert.notEqual(await pixels(),before);
      const moved=await savedProject();
      const child=moved.document.layout.groups.find(g=>g.id!==detected.groups[0].id);
      assert.deepEqual(L.bounds(moved.document.layout,child.id),rect(120,80,170,120));
      assert.deepEqual(L.bounds(moved.document.layout,detected.groups[0].id),rect(10,15,250,160));
      assert.deepEqual((await exported()).objects[0].source,left);
      await position(145,80);
      await page.locator('#zoom-in').click();
      await position(145,80);
      await dismiss.click();
      const withoutChild=await savedProject();
      assert.deepEqual(withoutChild.document.layout.groups.map(g=>g.id),[detected.groups[0].id]);
      assert.deepEqual(withoutChild.document.notes,[]);
      assert.equal(await pixels(),before);
      await page.locator('#undo').click();assert.deepEqual((await savedProject()).document,moved.document);
      await page.locator('#redo').click();assert.equal(await pixels(),before);
      await page.locator('#undo').click();
      await page.locator('#undo').click();assert.equal(await pixels(),before);
      await page.locator('#undo').click();assert.deepEqual((await savedProject()).document.layout,detected);
    });
    current='outline near the viewport edge';
    await checkpoint('an outline near the top falls below its selection, stays clickable and leaves ordinary notes alone',async()=>{
      const ordinary={id:'ordinary',text:'独立框批注',source:rect(280,100,340,140)};
      await importProject({...fixture,document:{...fixture.document,notes:[ordinary]}});
      await page.locator('[data-mode="select"]').click();
      const board=page.locator('#stage'),button=page.locator('#dismiss-detection'),start=await board.boundingBox();
      await page.mouse.click(start.x+45,start.y+50);
      await button.waitFor({state:'visible'});
      const header=await page.locator('.header').boundingBox();
      await page.mouse.move(start.x+45,start.y+50);
      await page.mouse.down({button:'middle'});
      await page.mouse.move(25,header.y+header.height+30,{steps:6});
      await page.mouse.up({button:'middle'});
      const box=await board.boundingBox(),action=await button.boundingBox();
      assert.ok(action.x>=7.5,'button stays inside the left edge');
      assert.ok(Math.abs(action.y-(box.y+70+8))<1.5,'button falls below the outline when the header blocks it');
      assert.ok(await button.evaluate(el=>{const b=el.getBoundingClientRect();return el.contains(document.elementFromPoint(b.x+b.width/2,b.y+b.height/2));}));
      await page.keyboard.press('Delete');
      const edited=(await savedProject()).document;
      assert.deepEqual(edited.notes,[ordinary]);
      assert.deepEqual(edited.layout.groups.map(g=>g.id),[layout.groups[1].id]);
      await page.locator('#undo').click();
      assert.deepEqual((await savedProject()).document.layout,layout);
      await page.locator('#fit').click();
      const restored=await board.boundingBox();
      await page.mouse.click(restored.x+300,restored.y+120);
      assert(await button.isHidden(),'selecting an ordinary annotation must not offer to remove a component');
    });
    current = 'chronology';
    await checkpoint('REG-110 global → empty movement → global preserves creation order and a numbered canvas pin', async () => {
      await importProject(fixture); await globalNote('移动前的批注'); await select(45, 50); await move(200, 100);
      const initial = await cards(); assert.equal(initial.length, 2); movementId = initial[1].id;
      assert.equal(initial[1].number, '2'); assert.equal(initial[1].empty, true); assert.equal(initial[1].text, '位置变化，点击可写下想法...');
      assert.equal(await page.locator(`.pin[data-note="${movementId}"]`).textContent(), '2');
      assert.equal(await page.locator('.movement-draft').count(), 0, 'new movements must be durable notes, rather than appended pseudo entries');
      await globalNote('移动后的批注'); const ordered = await cards();
      assert.deepEqual(ordered.map(card => card.number), ['1', '2', '3']); assert.equal(ordered[1].id, movementId); assert.equal(ordered[2].text, '移动后的批注');
      emptyProject = await savedProject(); assert.equal(emptyProject.document.notes[1].text, ''); assert.deepEqual(emptyProject.document.notes[1].movementSource, left);
      fs.writeFileSync(path.join(output, 'empty-movement-project.json'), JSON.stringify(emptyProject, null, 2));
      await page.screenshot({ path: path.join(output, 'chronological-empty-movement.png') });
    });
    current = 'edit/history';
    await checkpoint('adding or clearing movement text keeps the existing ID, number and undo/redo slot', async () => {
      await page.locator('#canvas').evaluate(canvas=>{
        const ctx=canvas.getContext('2d'),draw=ctx.drawImage;
        window.bitmapDraws=0;
        ctx.drawImage=function(...args){window.bitmapDraws++;return draw.apply(this,args);};
      });
      await page.locator(`[data-edit="${movementId}"]`).click(); await note('移动的说明');
      let ordered = await cards(); assert.equal(ordered[1].id, movementId); assert.equal(ordered[1].number, '2'); assert.equal(ordered[1].text, '移动的说明'); assert.equal(ordered.length, 3);
      textProject = await savedProject();
      await page.locator('#undo').click(); ordered = await cards(); assert.equal(ordered[1].id, movementId); assert.equal(ordered[1].empty, true);
      await page.locator('#redo').click(); assert.equal((await cards())[1].text, '移动的说明');
      await page.locator(`[data-edit="${movementId}"]`).click(); await note(''); assert.equal((await cards())[1].empty, true);
      await page.locator('#undo').click(); assert.equal((await cards())[1].text, '移动的说明');
      assert.equal(await page.evaluate(()=>window.bitmapDraws),0,'text edits and their undo/redo must not repaint image pieces');
      await page.locator('#canvas').evaluate(c=>{delete c.getContext('2d').drawImage;delete window.bitmapDraws;});
    });
    current = 'project reload';
    await checkpoint('saving and reopening an empty movement retains its real note, chronology and editable pin', async () => {
      await importProject(emptyProject); const ordered = await cards(); assert.equal(ordered.length, 3); assert.equal(ordered[1].id, movementId); assert.equal(ordered[1].number, '2'); assert.equal(ordered[1].empty, true);
      assert.equal(await page.locator(`.pin[data-note="${movementId}"]`).textContent(), '2');
      const saved = await savedProject(); assert.deepEqual(saved.document.notes, emptyProject.document.notes);
      const anchor = await page.locator(`.pin[data-note="${movementId}"]`).evaluate(pin => { const b = pin.getBoundingClientRect(); return { x: b.x + b.width / 2, y: b.y + b.height / 2 }; });
      await page.mouse.move(anchor.x, anchor.y);
      assert.equal(await page.evaluate(at => document.elementFromPoint(at.x, at.y)?.closest('.pin')?.dataset.note, anchor), movementId, 'the restored canvas pin must be reachable by an ordinary pointer');
      await page.mouse.click(anchor.x, anchor.y); assert.equal(await page.locator('#note-text').inputValue(), ''); await page.keyboard.press('Escape');
      const feedback = await exported(); const object = feedback.objects.find(object => object.source && Object.keys(left).every(key => object.source[key] === left[key])); assert.deepEqual(object.annotations, []); assert(object.movement);assert(!Object.hasOwn(object,'movements'));
    });
    current = 'empty reset';
    await checkpoint('returning an empty movement to its source removes its slot; undo/redo restores the same ID', async () => {
      const pixels=()=>page.locator('#canvas').evaluate(c=>c.toDataURL());
      const moved=await pixels();
      await select(240, 130); await page.locator('#reset-component').click();
      const reset=await pixels();assert.notEqual(reset,moved);
      assert.deepEqual((await cards()).map(card => card.text), ['移动前的批注', '移动后的批注']); assert.equal(await page.locator('path[data-movement]').count(), 0);
      assert.equal((await savedProject()).document.notes.some(note => note.id === movementId), false);
      await page.locator('#undo').click(); assert.equal((await cards())[1].id, movementId); assert.equal((await cards())[1].empty, true);
      assert.equal(await pixels(),moved,'reset must preserve the preceding layout in history');
      await page.locator('#redo').click(); assert.equal((await cards()).length, 2);
      assert.equal(await pixels(),reset);
    });
    current = 'text reset';
    await checkpoint('returning a commented movement preserves its ID and text as independent feedback', async () => {
      await importProject(textProject); await select(240, 130); await page.locator('#reset-component').click();
      const ordered = await cards(); assert.equal(ordered.length, 3); assert.equal(ordered[1].id, movementId); assert.equal(ordered[1].text, '移动的说明');
      assert.equal(await page.locator('path[data-movement]').count(), 0);
      const object = (await exported()).objects.find(object => object.annotations.some(annotation => annotation.text === '移动的说明')); assert.deepEqual(object, { id:'o2',kind:'region',source: left, annotations: [{number:2,text:'移动的说明'}] });
    });
    current = 'adjacent source export';
    await checkpoint('two adjacent equal-distance moves remain separate native source objects', async () => {
      await importProject(fixture); await select(45, 50); await move(200, 100); await select(95, 50); await move(250, 100);
      const feedback = await exported(); assert.equal(feedback.objects.length, 2, 'equal transforms must not merge neighboring sources into one object');
      assert.deepEqual(feedback.objects, [
        { id:'o1',kind:'region',source: left, movement:{rect:rect(200,100,250,140),dx:180,dy:70}, annotations: [] },
        { id:'o2',kind:'region',source: right, movement:{rect:rect(250,100,300,140),dx:180,dy:70}, annotations: [] }
      ]);
      assert.deepEqual((await cards()).map(card => card.number), ['1', '2']);
    });
    current = 'preview/download/copy';
    await checkpoint('readable preview folds image bytes while compact download and clipboard preserve the entire image', async () => {
      await page.locator('#export').click(); const preview = await page.locator('#json-preview').inputValue();
      assert(!preview.includes(image), 'the desktop-style preview must fold full image bytes'); assert(preview.includes('图片编码已折叠'));
      const downloaded = await downloadText(page), data = JSON.parse(downloaded); assert.equal(data.image.dataUrl, image);
      assert(downloaded.endsWith('\n')); assert.equal(downloaded.trim().split('\n').length, 1, 'download uses the native compact encoding');
      const stable = value => {
        if (Array.isArray(value)) return value.map(stable);
        if (!value || typeof value !== 'object') return value;
        const keys = Object.keys(value).sort();
        if (keys.includes('width') && keys.includes('height')) {
          keys.splice(keys.indexOf('height'), 1); keys.splice(keys.indexOf('width') + 1, 0, 'height');
        }
        if (keys.includes('children')) { keys.splice(keys.indexOf('children'), 1); keys.push('children'); }
        return Object.fromEntries(keys.map(key => [key, stable(value[key])]));
      };
      assert.equal(downloaded, JSON.stringify(stable(data)) + '\n', 'native feedback ordering keeps dimensions together and children last');
      // Stub only the OS clipboard sink, retaining the actual click handler and serializer.
      await page.evaluate(() => { globalThis.copiedFeedback = null; Object.defineProperty(navigator, 'clipboard', { configurable: true, value: { writeText: async text => { globalThis.copiedFeedback = text; } } }); });
      await page.locator('#copy-json-options-toggle').click();await page.locator('#copy-json-options [data-copy-image="embedded"]').click();
      await page.locator('#copy-json').click(); await page.waitForFunction(() => globalThis.copiedFeedback !== null);
      assert.equal(await page.evaluate(() => globalThis.copiedFeedback), downloaded, 'copy must never copy the folded preview');
      await page.locator('#copy-json-options-toggle').click();await page.locator('#copy-json-options [data-copy-image="none"]').click();await page.locator('#copy-json').click(); const noImage = JSON.parse(await page.evaluate(()=>globalThis.copiedFeedback)); assert.equal(noImage.image.mode, 'none'); assert(!Object.hasOwn(noImage.image,'dataUrl'));
      await page.locator('#embed-image').check(); await page.screenshot({ path: path.join(output, 'native-feedback-preview.png') }); await page.keyboard.press('Escape');
      fs.writeFileSync(path.join(output, 'adjacent-native-feedback.json'), downloaded);
    });
    current = 'fractional precision export';
    await checkpoint('fractional project geometry exports integer targets and omits debounced scale axes', async () => {
      const precise=L.create(400,220),source=rect(10.2,20.7,310.4,120.9);
      const id=L.addRegion(precise,source);
      L.transform(precise,id,rect(41.6,15.2,41.6+300.2*1.1263,15.2+100.2*1.003));
      await importProject({...fixture,document:{...fixture.document,id:'precision',layout:precise,notes:[]}});
      const feedback=await exported();
      assert.deepEqual(feedback.objects[0].source,rect(10,21,310,121));
      assert.deepEqual(feedback.objects[0].movement,{rect:rect(42,15,380,115),dx:32,dy:-6,scaleX:1.13});
      assert.deepEqual((await savedProject()).document.layout,precise,'feedback rounding does not alter editable geometry');
      fs.writeFileSync(path.join(output,'integer-feedback.json'),JSON.stringify(feedback));
    });
    current='ordinary then movement export and deletion';
    await checkpoint('ordinary notes and movement share export order; deleting an empty movement restores layout with undo and redo',async()=>{
      await importProject(fixture);await globalNote('先写的普通批注');await select(45,50);await move(200,100);await globalNote('后写的普通批注');
      const before=await cards(),id=before[1].id,value=await exported();
      assert.deepEqual(value.objects.map(o=>o.annotations.map(a=>a.number)),[[1],[],[3]]);
      assert.deepEqual(value.objects.map(o=>!!o.movement),[false,true,false]);
      assert(value.objects.every(o=>!Object.hasOwn(o,'movements')&&!Object.hasOwn(o,'result')));
      await page.locator(`[data-delete="${id}"]`).click();
      assert.deepEqual((await cards()).map(n=>n.text),['先写的普通批注','后写的普通批注']);
      assert.equal(await page.locator('path[data-movement]').count(),0);
      const saved=await savedProject();assert.deepEqual(L.bounds(saved.document.layout,layout.groups[0].id),left);
      assert((await exported()).objects.every(o=>!o.movement));
      await page.locator('#undo').click();assert.deepEqual(await cards(),before);
      assert.deepEqual((await exported()).objects,value.objects);
      await page.locator('#redo').click();assert.equal(await page.locator('path[data-movement]').count(),0);
    });
    current='written movement deletion';
    await checkpoint('deleting a written movement removes its transform and one undo restores its text and identity',async()=>{
      await page.locator('#undo').click();const before=await cards(),id=before[1].id;
      await page.locator(`[data-edit="${id}"]`).click();await note('写过文字的位移批注');
      await page.locator(`[data-delete="${id}"]`).click();
      assert.equal(await page.locator('path[data-movement]').count(),0);
      assert.equal((await cards()).length,2);
      await page.locator('#undo').click();const restored=await cards();
      assert.equal(restored[1].id,id);assert.equal(restored[1].text,'写过文字的位移批注');
      assert.equal(await page.locator('path[data-movement]').count(),1);
    });
    current='orphan movement deletion';
    await checkpoint('older movement-only projects expose a working delete button and preserve history',async()=>{
      const moved=L.create(400,220),id=L.addRegion(moved,left);L.transform(moved,id,rect(200,100,275,160));
      await importProject({...fixture,document:{...fixture.document,id:'orphan',layout:moved,notes:[]}});
      const before=await cards();assert.equal(before.length,1);
      await page.locator(`[data-delete="${before[0].id}"]`).click();
      assert.equal(await page.locator('path[data-movement]').count(),0);assert.deepEqual((await exported()).objects,[]);
      assert.deepEqual(L.bounds((await savedProject()).document.layout,id),left);
      await page.locator('#undo').click();assert.equal(await page.locator('path[data-movement]').count(),1);
      await page.locator('#redo').click();assert.equal(await page.locator('path[data-movement]').count(),0);
    });
    current='empty movement JSON roundtrip order';
    await checkpoint('reopening new JSON retains the empty movement between earlier and later ordinary notes',async()=>{
      await importProject(fixture);await globalNote('之前的普通批注');await select(45,50);await move(200,100);await globalNote('之后的普通批注');
      const value=await exported(),previousIds=(await cards()).map(card=>card.id);
      await page.locator('#file-input').setInputFiles({name:'ordered-feedback.json',mimeType:'application/json',buffer:Buffer.from(JSON.stringify(value))});
      await page.waitForFunction(()=>document.body.dataset.busy!=='true');
      const reopened=await cards();
      assert.notDeepEqual(reopened.map(card=>card.id),previousIds,'the JSON must actually replace the open document');
      assert.equal(reopened.length,3);assert.equal(reopened[0].text,'之前的普通批注');
      assert.equal(reopened[1].empty,true);assert.equal(reopened[2].text,'之后的普通批注');
      assert.deepEqual((await exported()).objects,value.objects);
    });
    current='mixed-size agent pages';
    await checkpoint('an AI-selected page uses its own canvas dimensions and pixels from the first paint',async()=>{
      const review=await context.newPage();
      await review.goto(pathToFileURL(path.join(root,'web/EditHere.html')).href);
      const dimensions=await review.evaluate(async image=>{
        const small=document.createElement('canvas');small.width=40;small.height=30;
        await EditHereWeb.loadAgentSet({activeId:'large',pages:[{id:'small',image:small.toDataURL()},{id:'large',image}]});
        const canvas=document.querySelector('#canvas');
        return [canvas.width,canvas.height,document.querySelector('#overlay').getAttribute('viewBox'),
          ...canvas.getContext('2d').getImageData(399,219,1,1).data];
      },image);
      assert.deepEqual(dimensions,[400,220,'0 0 400 220',237,241,248,255]);
      await review.close();
    });
    assert.deepEqual(errors, []); assert.deepEqual(requests, []);
    fs.writeFileSync(path.join(output, 'report.json'), JSON.stringify({ results, errors, requests, desktopReferences: ['REG-110', 'movementKeepsCreationOrderWithoutText', 'emptyMovementAnnotationFollowsItsBlock', 'app/model.cpp exportFeedback'] }, null, 2));
    console.log('Latest desktop parity: ' + results.length + ' checks passed.');
  } catch (error) {
    await page.screenshot({ path: path.join(output, 'failure.png') }).catch(() => {});
    fs.writeFileSync(path.join(output, 'report.json'), JSON.stringify({ failed: current, results, error: error.stack, errors, requests, cards: await cards().catch(() => []) }, null, 2)); throw error;
  } finally { await browser.close(); }
}
main().catch(error => { console.error(error); process.exitCode = 1; });
