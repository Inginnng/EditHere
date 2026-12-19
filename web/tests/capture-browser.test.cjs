'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),{pathToFileURL}=require('node:url');
const {chromium}=require(process.env.EDITHERE_PLAYWRIGHT_MODULE||'E:/Project/EditHere总包/EditHere宣传/动画/node_modules/playwright-core');
const F=require('../src/feedback.js'),{pngData}=require('./image-fixture.cjs');
const image=pngData(200,100),output=path.join(__dirname,'output/capture-browser');fs.mkdirSync(output,{recursive:true});
const capture={source:'screen',capturedAt:'2026-10-17T09:10:00+08:00',windowTitle:'Game preview',appName:'游戏编辑器',page:'游戏主页面 <img src=x onerror=alert(1)>',pageSource:'agent'};
async function main(){
  const browser=await chromium.launch({executablePath:process.env.EDITHERE_BROWSER_PATH||'C:/Users/InGing/AppData/Local/ms-playwright/chromium-1228/chrome-win64/chrome.exe',headless:true}),context=await browser.newContext({offline:true,viewport:{width:1100,height:800}}),errors=[],requests=[];
  context.on('page',page=>{page.on('pageerror',error=>errors.push(error.message));page.on('dialog',dialog=>dialog.accept());});context.on('request',request=>{if(/^https?:/.test(request.url()))requests.push(request.url());});
  const url=pathToFileURL(path.resolve(__dirname,'../EditHere.html')).href;
  async function fresh(){const page=await context.newPage();await page.goto(url);return page;}
  const file=(name,value,type='application/json')=>({name,mimeType:type,buffer:Buffer.from(typeof value==='string'?value:JSON.stringify(value))});
  async function load(page,value,name='feedback.json'){await page.locator('#file-input').setInputFiles(file(name,value));await page.waitForFunction(()=>document.body.dataset.busy!=='true');}
  async function note(page,text){if(await page.locator('body').getAttribute('data-inspector-open')!=='true')await page.locator('#inspect-toggle').click();await page.locator('#global').click();await page.locator('#note-text').fill(text);await page.locator('#note-form [type="submit"]').click();}
  try{
    const page=await fresh();await page.locator('#demo').click();const demo=await page.evaluate(()=>EditHereWeb.project());assert.equal(demo.document.capture.source,'demo');assert.equal(demo.document.capture.fileName,'示例仪表盘.png');assert(F.timestampWithZone(demo.document.capture.capturedAt));assert.equal(await page.locator('#page-context').isVisible(),false);
    const feedback=F.exportImage({image,movements:[],notes:[{source:null,text:'开始按钮加大'}],capture},'embedded');await load(page,feedback);assert.equal(await page.locator('#page-context').isVisible(),true);assert.equal(await page.locator('#page-description').textContent(),capture.page);assert.equal(await page.locator('#page-description img').count(),0);assert.deepEqual(await page.evaluate(()=>EditHereWeb.project().document.capture),capture);assert.deepEqual(await page.evaluate(()=>EditHereWeb.feedback().capture),capture);
    const project=await page.evaluate(()=>EditHereWeb.project());await load(page,project,'saved-project.json');assert.deepEqual(await page.evaluate(()=>EditHereWeb.project().document.capture),capture);assert.deepEqual(await page.evaluate(()=>EditHereWeb.feedback().capture),capture);await page.screenshot({path:path.join(output,'page-description.png')});
    const before=await page.evaluate(()=>EditHereWeb.project());for(const invalid of [{...capture,extra:true},{...capture,capturedAt:'2026-02-30T00:00:00Z'},{...capture,fileName:'../image.png'}]){await load(page,{...feedback,capture:invalid});assert.deepEqual(await page.evaluate(()=>EditHereWeb.project().document),before.document);}
    const old={annotationSpace:'result',image,objects:[{source:null,movements:[],annotations:['旧反馈']}]};await load(page,old);assert.equal(await page.locator('#page-context').isVisible(),false);assert.equal(await page.evaluate(()=>EditHereWeb.project().document.capture),undefined);
    await page.locator('#file-input').setInputFiles({name:'source.png',mimeType:'image/png',buffer:Buffer.from(image.split(',')[1],'base64')});await page.waitForFunction(()=>document.body.dataset.busy!=='true');const imported=await page.evaluate(()=>EditHereWeb.project().document.capture);assert.equal(imported.source,'file');assert.equal(imported.fileName,'source.png');assert(F.timestampWithZone(imported.capturedAt));
    const agent=await fresh();await agent.evaluate(value=>EditHereWeb.loadAgentImage(value),{image,name:'当前批注任务',capture,imageMode:'none'});assert.equal(await agent.locator('#page-description').textContent(),capture.page);await note(agent,'移动开始按钮');const agentProject=await agent.evaluate(()=>EditHereWeb.project()),submission=await agent.evaluate(()=>EditHereWeb.feedbackSubmission());assert.equal(agentProject.name,'当前批注任务');assert.deepEqual(agentProject.document.capture,capture);assert.deepEqual(submission.feedback.capture,capture);
    const resumed=await fresh();await resumed.evaluate(value=>EditHereWeb.loadAgentProject(value),{image,name:'当前批注任务',capture,project:agentProject,imageMode:'none'});assert.deepEqual(await resumed.evaluate(()=>EditHereWeb.feedback().capture),capture);assert.equal(await resumed.locator('#page-context').isVisible(),true);
    const completed=await fresh();await completed.evaluate(value=>EditHereWeb.loadAgentFeedback(value),{image,name:'当前批注任务',capture,feedback:submission.feedback,imageMode:'none'});assert.deepEqual(await completed.evaluate(()=>EditHereWeb.feedback().capture),capture);assert.deepEqual(await completed.evaluate(()=>EditHereWeb.project().document.capture),capture);
    const videoCapture={...capture,source:'video',fileName:'game.mp4',page:'游戏流程'},other={...capture,page:'游戏暂停页'},frames=[{...project.document,id:'frame-a',timestampUs:0},{...project.document,id:'frame-b',timestampUs:1000000,capture:other}],video={...project,kind:'video',name:'game.mp4',capture:videoCapture,video:{source:'game.mp4',durationMs:2000,width:200,height:100},signature:null,frames};delete video.document;
    await load(page,video);const vf=await page.evaluate(()=>EditHereWeb.feedback());assert.deepEqual(vf.capture,videoCapture);assert.deepEqual(vf.frames.map(frame=>frame.feedback.capture),[capture,other]);await page.locator('[data-frame="frame-b"]').click();assert.equal(await page.locator('#page-description').textContent(),other.page);await load(page,await page.evaluate(()=>EditHereWeb.project()),'video-project.json');assert.deepEqual((await page.evaluate(()=>EditHereWeb.project())).frames.map(frame=>frame.capture),[capture,other]);
    for(const [width,height] of [[640,360],[480,320],[320,280],[560,200]]){
      await page.setViewportSize({width,height});
      if(await page.locator('body').getAttribute('data-inspector-open')!=='true')await page.locator('#inspect-toggle').click();
      const area=await page.evaluate(async()=>{
        await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
        const box=selector=>document.querySelector(selector).getBoundingClientRect().toJSON();
        return {stage:box('#stage'),panel:box('.sidebar'),caption:box('#page-context'),timeline:box('#video-controls')};
      });
      assert(area.stage.height>10&&area.stage.top>=area.caption.bottom&&area.stage.right<=area.panel.left&&area.stage.bottom<=area.timeline.top,
        'a short video viewport must keep the active frame clear of all controls: '+JSON.stringify(area));
    }
    await page.setViewportSize({width:1100,height:800});
    // A project-level description is inherited by future frames after linking
    // a real video; existing frame descriptions remain independent.
    const videoPath=process.env.EDITHERE_TEST_VIDEO||'E:/Project/EditHere总包/EditHere宣传/短片-视频修改/out/EditHere-视频改一帧-zh-clean.mp4';
    const empty={schemaVersion:'video-feedback-1',tool:'EditHere',exportedAt:new Date().toISOString(),capture:videoCapture,video:{source:path.basename(videoPath),durationMs:0,width:0,height:0},frames:[],objects:[]};await load(page,empty);await page.locator('#video-input').setInputFiles(videoPath);await page.waitForFunction(()=>document.body.dataset.busy!=='true'&&!document.querySelector('#play').disabled&&document.querySelector('#video').readyState>=2);await page.locator('#play').click();await page.waitForFunction(()=>document.querySelector('#video').currentTime>.05);await page.locator('#play').click();await note(page,'新增帧保留页面说明');const future=await page.evaluate(()=>EditHereWeb.project());assert.equal(future.frames.length,1);const frameCapture=future.frames[0].capture;assert.deepEqual({...frameCapture,capturedAt:videoCapture.capturedAt},videoCapture);assert(F.timestampWithZone(frameCapture.capturedAt));assert(Date.parse(frameCapture.capturedAt)>=Date.parse(videoCapture.capturedAt));assert.deepEqual((await page.evaluate(()=>EditHereWeb.feedback())).frames[0].feedback.capture,frameCapture);assert.deepEqual(future.capture,videoCapture);
    assert.deepEqual(errors,[]);assert.deepEqual(requests,[]);console.log('PASS Capture import/export, visible escaped page names, drafts/completions, legacy files and future video frames work offline.');
  }finally{await browser.close();}
}
main().catch(error=>{console.error(error);process.exitCode=1;});
