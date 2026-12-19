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
const {pngData}=require('./image-fixture.cjs');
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
    // A 1272 × 668 CSS viewport at 150% is 1908 × 1002 device pixels. The old
    // layout gave a 400 × 640 image 69% zoom under the inspector, far from center.
    const portrait=await context.newPage();
    portrait.on('pageerror',error=>errors.push(String(error)));
    await portrait.setViewportSize({width:1272,height:668});
    await portrait.goto(sessions.origin+'/EditHere.html');
    await portrait.evaluate(async image=>EditHereWeb.loadAgentSet({name:'Portrait review',
      pages:['one','two','three','four'].map(id=>({id,name:id,image}))}),pngData(400,640));
    async function checkCenter({zoomed=false}={}){
      const box=await portrait.evaluate(async()=>{
        await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
        const rect=selector=>document.querySelector(selector).getBoundingClientRect().toJSON();
        return {stage:rect('#stage'),strip:rect('#set-bar'),panel:rect('.sidebar'),tools:rect('.tools'),
          header:rect('.header'),zoom:rect('.view-controls'),width:innerWidth,height:innerHeight};
      });
      const {stage,strip,panel,tools,header,width,height}=box;
      const top=height<=430?strip.bottom:header.bottom,bottom=height<=430?tools.top:strip.top;
      for(const item of [box.zoom,tools,strip,stage]){
        assert(Math.abs(item.x+item.width/2-width/2)<1,'center controls, strip and portrait on the window: '+JSON.stringify(box));
      }
      assert(Math.abs(stage.y+stage.height/2-(top+bottom)/2)<1,
        'the visible editing area remains the zoom center: '+JSON.stringify(box));
      assert(strip.height<height/4&&(!panel.width||strip.bottom<=panel.top||strip.top>=panel.bottom),'the page strip clears both the canvas and inspector');
      if(!zoomed)assert(stage.top>top&&stage.bottom<bottom&&stage.height>(bottom-top)*.8,'the page fills the available height');
    }
    await checkCenter();
    await portrait.locator('#zoom-in').click();await checkCenter({zoomed:true});
    await portrait.keyboard.press('0');await checkCenter();
    await portrait.locator('#page-next').click();await checkCenter();
    await portrait.locator('#panel-close').click();await checkCenter();
    await portrait.locator('#inspect-toggle').click();await checkCenter();
    for(const [width,height] of [[920,400],[720,360],[1000,560],[1272,668]]){
      await portrait.setViewportSize({width,height});await checkCenter();
    }
    await portrait.close();
    const pasted=await context.newPage();pasted.on('pageerror',error=>errors.push(String(error)));
    pasted.on('dialog',dialog=>dialog.accept());
    await pasted.goto(sessions.origin+'/EditHere.html');
    async function pastePages(count){
      await pasted.evaluate(({count,image})=>{
        const data=new DataTransfer(),blob=new Blob([Uint8Array.from(atob(image.split(',')[1]),c=>c.charCodeAt(0))],{type:'image/png'});
        for(let index=0;index<count;index++)data.items.add(new File([blob],'page-'+index+'.png',{type:blob.type}));
        document.body.dispatchEvent(new ClipboardEvent('paste',{clipboardData:data,bubbles:true,cancelable:true}));
      },{count,image:pngData(24,32)});
      await pasted.waitForFunction(()=>document.body.dataset.busy!=='true');
    }
    await pastePages(2);
    assert.equal(await pasted.locator('[data-page]').count(),2);
    await pastePages(62);
    const fullSet=JSON.parse(await downloadText(pasted,'#save-project'));
    assert.equal(fullSet.pages.length,64);
    assert(fullSet.pages.every(page=>page.capture.source==='clipboard'));
    assert.equal(fullSet.activeId,fullSet.pages.at(-1).id);
    await pastePages(1);
    assert.match(await pasted.locator('#toast').textContent(),/64/);
    assert.equal(await pasted.evaluate(()=>EditHereWeb.feedback().pageIndex.length),64);
    await pasted.reload();
    await pasted.locator('#file-input').setInputFiles({name:'set.json',mimeType:'application/json',buffer:Buffer.from(JSON.stringify(fullSet))});
    await pasted.locator('.page-chip.active').waitFor();
    assert.equal(await pasted.locator('.page-chip.active').getAttribute('data-page'),fullSet.activeId);
    assert(await pasted.locator('.page-chip.active').evaluate(chip=>{
      const box=chip.getBoundingClientRect(),strip=document.querySelector('#page-list').getBoundingClientRect();
      return box.left>=strip.left-1&&box.right<=strip.right+1;
    }),'the restored page must be visible in a long strip');
    await pasted.close();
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
      // A live inbox may start empty and receive screenshots while the user is typing.
      const send=async(route,payload)=>{
        const response=await fetch(api+'/__edithere_dsh/sessions'+route,{method:'POST',
          headers:{'Content-Type':'application/json',Authorization:'Bearer '+dsh.store.key},body:JSON.stringify(payload)});
        assert.equal(response.status,201);return response.json();
      };
      const empty=await send('',{...body,name:'Live inbox',output:path.join(output,'live.json'),images:[]});
      await dshPage.goto(empty.url);
      await dshPage.waitForFunction(()=>document.body.dataset.dshConnection==='live');
      dshPage.on('dialog',dialog=>dialog.accept());
      const add=id=>send('/'+empty.sessionId+'/pages',{image:{id,name:id,dataUrl:pngData(400,640)}});
      await add('first');await dshPage.locator('[data-page="first"]').waitFor();
      await dshPage.locator('#global').click();await dshPage.locator('#note-text').fill('Belongs on first');
      await add('second');await dshPage.locator('[data-page="second"]').waitFor();
      await dshPage.locator('#note-form [type="submit"]').click();
      const live=await dshPage.evaluate(()=>EditHereWeb.project());
      assert.equal(live.name,'Live inbox');assert.equal(live.activeId,'first');
      assert.equal(live.pages[0].notes[0].text,'Belongs on first');assert.deepEqual(live.pages[1].notes,[]);
      await dshPage.waitForFunction(()=>document.body.dataset.draftState==='saved');
      await dshPage.locator('[data-page="second"]').click();
      assert.equal(await dshPage.locator('body').getAttribute('data-draft-state'),'unsaved','page switches must schedule a draft');
      await dshPage.waitForFunction(()=>document.body.dataset.draftState==='saved');
      await dshPage.reload();await dshPage.waitForFunction(()=>document.body.dataset.dshState==='pending');
      assert.equal(await dshPage.evaluate(()=>EditHereWeb.project().activeId),'second','restore the last page even if it has no edits');
      await dshPage.evaluate(()=>{window.selections=[];EditHereWeb.onProjectChange(()=>window.selections.push(EditHereWeb.project().activeId));});
      await dshPage.locator('[data-page-remove="second"]').click();
      assert.deepEqual(await dshPage.evaluate(()=>window.selections),['first'],'deletion publishes only the final active page');
      await dshPage.waitForFunction(()=>document.body.dataset.draftState==='saved');
      await dshPage.reload();await dshPage.waitForFunction(()=>document.body.dataset.dshState==='pending');
      assert.equal(await dshPage.locator('[data-page]').count(),1,'deleted inbox pages must not return after reloading a draft');
      await dshPage.locator('#export').click();await dshPage.waitForFunction(()=>document.body.dataset.dshState==='completed');
      const cancelled=await send('',{...body,output:path.join(output,'cancelled.json')});
      await dshPage.goto(cancelled.url);await dshPage.waitForFunction(()=>document.body.dataset.dshState==='pending');
      await dshPage.locator('#open').click();await dshPage.waitForFunction(()=>document.body.dataset.dshState==='cancelled');
      assert(await dshPage.locator('#export').isEnabled(),'cancelling must restore local export');
      await dshPage.locator('#export').click();await dshPage.locator('#export-dialog').waitFor();
      assert(!fs.existsSync(path.join(output,'cancelled.json')));
    }finally{await dshPage.close();await new Promise(resolve=>dsh.server.close(resolve));}
    assert.deepEqual(errors,[]);
    fs.writeFileSync(path.join(output,'acceptance.json'),JSON.stringify({ok:true,root,manifest,firstFeedback:'feedback-round1.json',secondFeedback:'feedback-round2.json',offlineExport:downloadPath},null,2));
    console.log(JSON.stringify({ok:true,root,output,checks:['centered portrait and short landscape','multi-paste and page limits','restore active page','annotated page only','no image payload in receipt','stable page replacement','empty second review','offline round trip','live DSH inbox and drafts','local export after cancellation','no browser errors']}));
  }finally{await context.close();await browser.close();await new Promise(resolve=>server.close(resolve));}
}
main().catch(error=>{console.error(error);process.exitCode=1;});
