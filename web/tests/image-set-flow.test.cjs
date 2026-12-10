'use strict';
// Real browser acceptance: project screenshots -> per-page feedback -> replace
// one screen -> second review, plus the offline file/bundle path.
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {once}=require('node:events');
const {pathToFileURL}=require('node:url');
const root=path.resolve(process.env.EDITHERE_IMAGE_SET_ROOT||path.join(__dirname,'../..'));
const {snapshotManifest,writeManifest,upsertPage,bundledProject,VERSION}=require(path.join(root,'web/image-set.cjs'));
const {createPreviewServer}=require(path.join(root,'web/preview-server.cjs'));
const {downloadText,ensureUtility}=require('./export-test-utils.cjs');
const layout=require('../src/layout.js');
const {chromium}=require(process.env.EDITHERE_PLAYWRIGHT_MODULE||path.resolve(root,'../EditHere宣传/动画/node_modules/playwright-core'));
const executablePath=process.env.EDITHERE_BROWSER_PATH||'C:/Program Files/Google/Chrome/Application/chrome.exe';
const output=path.join(root,'web/tests/output/image-set-flow',Date.now().toString());
async function main(){
  fs.mkdirSync(output,{recursive:true});
  const browser=await chromium.launch({executablePath,headless:true});
  const context=await browser.newContext({viewport:{width:1280,height:850},acceptDownloads:true});
  const source=await context.newPage();
  const images=[];
  for(const [id,title,color]of [['home','Project overview','#426ce9'],['settings.preferences','Settings','#277b75']]){
    await source.setContent(`<style>body{margin:0;background:#f1f4fa;color:#263449;font:18px system-ui}aside{position:absolute;width:190px;height:100%;background:white;padding:24px;box-sizing:border-box}main{margin-left:220px;padding:36px}h1{font-size:32px}.card{background:white;border-radius:16px;padding:28px;margin:24px 0}button{background:${color};color:white;padding:14px 24px;border:0;border-radius:9px;font:inherit}</style><aside><b>Project Studio</b><p>Overview</p><p>Settings</p><p>Activity</p></aside><main><h1>${title}</h1><p>Review the working application</p><div class=card><h2>${title==='Settings'?'Workspace preferences':'Recent projects'}</h2><p>Shared results are ready for annotation.</p><button>${title==='Settings'?'Save preferences':'Open project'}</button></div></main>`);
    const file=path.join(output,id+'.png');await source.screenshot({path:file});images.push(file);
  }
  const manifest=path.join(output,'project.json');writeManifest(manifest,{schemaVersion:VERSION,name:'Project Studio review',pages:[]},{create:true});
  upsertPage(manifest,{id:'home',name:'Home',imagePath:images[0]});upsertPage(manifest,{id:'settings.preferences',name:'Settings',imagePath:images[1]});
  const {server,sessions}=createPreviewServer({port:0,directory:path.join(output,'sessions')});server.listen(0,'127.0.0.1');await once(server,'listening');sessions.origin='http://127.0.0.1:'+server.address().port;
  const errors=[];const page=await context.newPage();page.on('pageerror',error=>errors.push(String(error)));
  async function loadReview(filename){const created=sessions.create({...snapshotManifest(manifest),output:path.join(output,filename)});await page.goto(created.url);await page.waitForFunction(()=>document.body.dataset.agentState==='pending'&&document.querySelectorAll('[data-page]').length===2);return sessions.byId(created.sessionId);}
  async function editSettings(){await page.locator('[data-page="settings.preferences"]').click();if(await page.locator('body').getAttribute('data-inspector-open')!=='true')await page.locator('#inspect-toggle').click();await page.locator('#global').click();await page.locator('#note-text').fill('Move the save button closer to the title');await page.locator('#note-form [type="submit"]').click();await page.locator('#note-dialog').waitFor({state:'hidden'});}
  try{
    let session=await loadReview('feedback-round1.json');await editSettings();
    assert.equal(await page.locator('[data-page-rename],[data-page-remove],[data-page][draggable="true"]').count(),0,'Agent-managed pages must keep their existing ownership');
    await page.screenshot({path:path.join(output,'web-set-review.png')});
    await page.locator('#export').click();await page.waitForFunction(()=>document.body.dataset.agentState==='completed');
    const feedback=JSON.parse(fs.readFileSync(session.output,'utf8'));
    assert.equal(feedback.pages.length,1);assert.equal(feedback.pages[0].id,'settings.preferences');assert.equal(feedback.pageIndex[0].annotated,false);assert.equal(feedback.pageIndex[0].imageFile,undefined);
    assert.equal(JSON.stringify(sessions.status(sessions.byId(session.id))).includes('base64'),false);
    await source.setContent('<body style="background:#e8f3ef;font:28px system-ui;padding:60px"><h1>Settings updated</h1><button>Save preferences</button></body>');
    const nextImage=path.join(output,'settings-v2.png');await source.screenshot({path:nextImage});upsertPage(manifest,{id:'settings.preferences',imagePath:nextImage});
    const next=snapshotManifest(manifest);assert.equal(next.pages.length,2);assert.equal(next.pages[0].image,snapshotManifest(manifest).pages[0].image);
    session=await loadReview('feedback-round2.json');assert.equal(await page.locator('#count').textContent(),'0');
    await page.locator('#export').click();await page.waitForFunction(()=>document.body.dataset.agentState==='completed');
    assert.equal(JSON.parse(fs.readFileSync(session.output,'utf8')).pages.length,0,'completing a clean review does not invent feedback or attach untouched images');
    const offline=await context.newPage();offline.on('pageerror',error=>errors.push(String(error)));offline.on('dialog',dialog=>dialog.accept());
    const projectFile=path.join(output,'offline-project.json');fs.writeFileSync(projectFile,JSON.stringify(bundledProject(manifest)));
    await offline.goto(sessions.origin+'/EditHere.html');await offline.locator('#file-input').setInputFiles(projectFile);await offline.locator('[data-page="settings.preferences"]').click();
    if(await offline.locator('body').getAttribute('data-inspector-open')!=='true')await offline.locator('#inspect-toggle').click();
    await offline.locator('#global').click();await offline.locator('#note-text').fill('Keep the updated settings layout');await offline.locator('#note-form [type="submit"]').click();await offline.locator('#note-dialog').waitFor({state:'hidden'});
    await offline.locator('#export').click();const downloadPromise=offline.waitForEvent('download');await offline.locator('#download-json').click();const download=await downloadPromise,downloadPath=path.join(output,download.suggestedFilename());await download.saveAs(downloadPath);
    let value;
    if(downloadPath.endsWith('.zip')){const B=require(path.join(root,'web/src/bundle.js'));const entries=B.unzip(new Uint8Array(fs.readFileSync(downloadPath)));const json=[...entries].find(([name])=>name.endsWith('.json'));value=JSON.parse(new TextDecoder().decode(json[1]));assert.equal([...entries.keys()].filter(name=>/\.(png|jpe?g)$/.test(name)).length,1);}
    else value=JSON.parse(fs.readFileSync(downloadPath,'utf8'));
    assert.equal(value.pages.length,1);assert.equal(value.pages[0].id,'settings.preferences');
    await offline.screenshot({path:path.join(output,'offline-set-export.png')});
    await offline.locator('[data-close="export-dialog"]').click();
    const draft=bundledProject(manifest),issuePage=draft.pages[1];
    const sourceRect={x1:80,y1:80,x2:300,y2:260},destination={x1:370,y1:120,x2:590,y2:300};
    issuePage.layout=layout.create(issuePage.width,issuePage.height);
    const groupId=layout.addRegion(issuePage.layout,sourceRect);
    layout.transform(issuePage.layout,groupId,destination);
    issuePage.notes=[
      {id:'move-note',source:destination,movementSource:sourceRect,groupId,text:'Move the panel'},
      {id:'pending-owner',source:{x1:540,y1:180,x2:650,y2:250},parent:{source:sourceRect,state:'unknown',groupId},text:'Check ownership'}
    ];
    await offline.locator('#file-input').setInputFiles({name:'pending.edithere-web.json',mimeType:'application/json',buffer:Buffer.from(JSON.stringify(draft))});
    await offline.locator('[data-page="settings.preferences"] .page-warning').waitFor();
    await offline.locator('#export').click();
    await offline.locator('#validation-dialog').waitFor();
    assert.match(await offline.locator('#validation-message').textContent(),/Settings · 批注 2.*归属待确认/);
    assert(await offline.locator('#export-dialog').isHidden());
    await offline.locator('#locate-validation-note').click();
    await offline.waitForFunction(()=>document.activeElement.dataset.note==='pending-owner');
    assert(await offline.locator('[data-page="settings.preferences"]').evaluate(el=>el.classList.contains('active')));
    assert.equal(await offline.locator('#overlay rect[stroke="var(--annotation-error)"]').count(),1);
    const savedDraft=JSON.parse(await downloadText(offline,'#save-project'));
    assert.equal(savedDraft.pages[1].notes[1].parent.state,'unknown');
    assert.match(await offline.locator('#validation-title').textContent(),/项目草稿下载/);
    await offline.locator('#locate-validation-note').click();
    await offline.locator('[data-parent-alone="pending-owner"]').click();
    assert.equal(await offline.locator('.page-warning').count(),0);
    await offline.locator('#export').click();await offline.locator('#export-dialog').waitFor();
    await offline.locator('[data-close="export-dialog"]').click();

    const home=offline.locator('[data-page="home"]'),settings=offline.locator('[data-page="settings.preferences"]');
    await settings.dragTo(home,{sourcePosition:{x:40,y:30},targetPosition:{x:10,y:30}});
    assert.deepEqual(await offline.locator('[data-page]').evaluateAll(chips=>chips.map(chip=>chip.dataset.page)),['settings.preferences','home']);
    assert.equal(await settings.getAttribute('aria-pressed'),'true','reordering must preserve the active page');
    await home.locator('.page-title').dblclick();
    const rename=offline.locator('[data-page-row="home"] [data-page-name]');
    assert(await rename.evaluate(el=>el===document.activeElement));
    await rename.fill('Overview renamed');await offline.keyboard.press('Escape');
    assert.equal(await home.locator('.page-title').textContent(),'Overview renamed');
    await offline.locator('[data-page-rename="settings.preferences"]').click();
    assert(await offline.locator('[data-page-row="settings.preferences"] [data-page-name]').evaluate(el=>el===document.activeElement));
    await offline.keyboard.press('Escape');
    const reordered=JSON.parse(await downloadText(offline,'#save-project'));
    assert.deepEqual(reordered.pages.map(page=>[page.id,page.name]),[['settings.preferences','Settings'],['home','Overview renamed']]);
    const reorderedFeedback=await offline.evaluate(()=>EditHereWeb.feedback());
    assert.deepEqual(reorderedFeedback.pageIndex.map(item=>item.id),['settings.preferences','home']);
    for(const width of [320,480]){
      await offline.setViewportSize({width,height:720});
      if(width===320){await ensureUtility(offline);await offline.locator('#theme-toggle').click();}
      await offline.locator('#fit').click();
      const strip=await offline.locator('#set-bar').boundingBox();
      assert(strip.x>=0&&strip.x+strip.width<=width);
      const stage=await offline.locator('#stage').boundingBox();
      assert(stage.x>=0&&stage.x+stage.width<=width&&stage.y>=strip.y+strip.height,'fitted image must clear the top page strip');
      const firstCard=await settings.locator('..').evaluate(card=>{
        const box=card.getBoundingClientRect(),actions=card.querySelector('.page-card-actions').getBoundingClientRect();
        return {inside:actions.right<=box.right&&actions.left>=box.left&&actions.bottom<=box.bottom,clipped:document.documentElement.scrollWidth>innerWidth};
      });
      assert(firstCard.inside&&!firstCard.clipped);
      await offline.screenshot({path:path.join(output,`page-actions-${width}-dark.png`)});
    }
    await offline.setViewportSize({width:1280,height:850});
    await offline.locator('[data-page-remove="settings.preferences"]').click();
    assert.equal(await home.getAttribute('aria-pressed'),'true','deleting the active page selects its neighbor');
    assert(await offline.locator('[data-page-remove="home"]').isDisabled(),'the final page cannot be deleted');

    const rejected=sessions.create({...snapshotManifest(manifest),output:path.join(output,'feedback-validation.json')});
    sessions.saveDraft(sessions.byId(rejected.sessionId).token,draft);
    await page.goto(rejected.url);await page.locator('[data-page="settings.preferences"] .page-warning').waitFor();
    await page.locator('#export').click();await page.locator('#validation-dialog').waitFor();
    assert.equal(sessions.byId(rejected.sessionId).state,'pending');
    await page.locator('#locate-validation-note').click();
    await page.locator('[data-parent-child="pending-owner"]').click();
    await page.locator('#export').click();
    await page.waitForFunction(()=>document.body.dataset.agentState==='completed');
    const {startServer}=await import(pathToFileURL(path.join(root,'dsh/server.mjs')).href);
    const dsh=await startServer({port:0,directory:path.join(output,'dsh-sessions')});
    const dshPage=await context.newPage();dshPage.on('pageerror',error=>errors.push(String(error)));
    try{
      const api='http://127.0.0.1:'+dsh.port,body={name:'Project Studio DSH',output:path.join(output,'dsh-feedback.json'),timeoutSeconds:600,images:snapshotManifest(manifest).pages.map(page=>({id:page.id,name:page.name,dataUrl:page.image}))};
      const response=await fetch(api+'/__edithere_dsh/sessions',{method:'POST',headers:{'Content-Type':'application/json',Authorization:'Bearer '+dsh.store.key},body:JSON.stringify(body)});assert.equal(response.status,201);const created=await response.json();
      await dshPage.goto(created.url);await dshPage.waitForFunction(()=>document.body.dataset.dshState==='pending');await dshPage.locator('[data-page="settings.preferences"]').click();
      if(await dshPage.locator('body').getAttribute('data-inspector-open')!=='true')await dshPage.locator('#inspect-toggle').click();
      await dshPage.locator('#global').click();await dshPage.locator('#note-text').fill('Keep the settings title visible');await dshPage.locator('#note-form [type="submit"]').click();await dshPage.locator('#note-dialog').waitFor({state:'hidden'});
      await dshPage.locator('#export').click();await dshPage.waitForFunction(()=>document.body.dataset.dshState==='completed');
      const saved=JSON.parse(fs.readFileSync(body.output,'utf8'));assert.equal(saved.pages.length,1);assert.equal(saved.pages[0].id,'settings.preferences');assert.equal(saved.pageIndex[0].imageFile,undefined);
      assert(fs.existsSync(path.resolve(path.dirname(body.output),saved.pages[0].imageFile)));assert(fs.existsSync(path.resolve(path.dirname(body.output),saved.pages[0].annotatedImage)));assert.equal(JSON.stringify(saved).includes('base64'),false);
    }finally{await dshPage.close();await new Promise(resolve=>dsh.server.close(resolve));}
    assert.deepEqual(errors,[]);
    fs.writeFileSync(path.join(output,'acceptance.json'),JSON.stringify({ok:true,root,manifest,firstFeedback:'feedback-round1.json',secondFeedback:'feedback-round2.json',offlineExport:downloadPath},null,2));
    console.log(JSON.stringify({ok:true,root,output,checks:['annotated page only','no image payload in receipt','stable page replacement','empty second review','offline round trip','no browser errors']}));
  }finally{await context.close();await browser.close();await new Promise(resolve=>server.close(resolve));}
}
main().catch(error=>{console.error(error);process.exitCode=1;});
