/* EditHere Web. Offline editing with an optional local Agent session. */
(() => {
  'use strict';
  const $ = id => document.getElementById(id), L = globalThis.EditHereLayout, F = globalThis.EditHereFeedback,I=globalThis.EditHereImage,B=globalThis.EditHereBundle;
  const E = EditHereEmbeddedImages;
  const setProjectBytes = 512 * 1024 * 1024, videoProjectBytes = 160 * 1024 * 1024;
  const clone = value => JSON.parse(JSON.stringify(value));
  const uid = () => 'id-' + (globalThis.crypto?.randomUUID?.() || Date.now().toString(36) + Math.random().toString(36).slice(2));
  const esc = text => String(text).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
  const clamp = (v, low, high) => Math.max(low, Math.min(high, v));
  const boxDragThreshold = 6;
  const rect = (a,b) => ({x1:Math.min(a.x,b.x), y1:Math.min(a.y,b.y), x2:Math.max(a.x,b.x), y2:Math.max(a.y,b.y)});
  const same = (a,b) => a===b || JSON.stringify(a) === JSON.stringify(b);
  const contains = (r,p) => p.x >= r.x1 && p.x < r.x2 && p.y >= r.y1 && p.y < r.y2;
  const timeText = seconds => {const ms=Math.max(0,Math.round((seconds||0)*1000));return String(Math.floor(ms/60000)).padStart(2,'0')+':'+String(Math.floor(ms/1000)%60).padStart(2,'0')+'.'+String(ms%1000).padStart(3,'0');};
  let video = $('video'), linkedVideo = null;
  const canvas = $('canvas'), stage = $('stage'), ctx = canvas.getContext('2d');
  let session = null, doc = null, mode = 'smart', selected = null, selectedNote = null, zoom = 1, fitMode = true;
  let selectedEmbed = null;
  const embeddedOutline = $('embedded-outline');
  for (const handle of E.handles) {
    const element = document.createElement('span');
    element.className = 'embedded-image-handle';
    element.dataset.embedHandle = handle;
    embeddedOutline.append(element);
  }
  const rotateHandle = document.createElement('span'), rotationLabel = document.createElement('span');
  rotateHandle.className = 'embedded-image-rotate';
  rotateHandle.dataset.embedHandle = 'rotate';
  rotationLabel.className = 'embedded-image-angle';
  rotationLabel.hidden = true;
  rotateHandle.append(rotationLabel);
  embeddedOutline.append(rotateHandle);
  let agentBound = false, projectRevision = 0, emptyAgentSet = null;
  let agentOptions={imageMode:'file',preview:false},pendingImport=null;
  const projectListeners = new Set();
  const selectedGroups = new Set();
  let drag = null, hover = null, hoverIndex = 0, hoverCount = 0, draftNote = null, recognizedNoteId = null, busy = false, dirty = false, toastTimer;
  let explodeEnabled = false, explosionPreview = null;
  let panX = 0, panY = 0, pan = null, spaceDown = false, spaceUsed = false, annotationsVisible = true, hoveredMovement = null;
  let suppressPinClickUntil = 0, componentWheel = null, exportData = null, exportText = '', exportCache = null, feedbackStamp = null;
  let validationIssue = null;
  let detectionId = 0;
  const histories = new WeakMap(), detections = new WeakMap(), pendingDetections = new Map();
  let worker;
  try {
    const url = URL.createObjectURL(new Blob([$('detector-code').textContent + '\nself.onmessage=e=>{const d=e.data;try{self.postMessage({id:d.id,regions:EditHereDetector.detectRegions(new Uint8ClampedArray(d.buffer),d.w,d.h,d.ow,d.oh)})}catch(error){self.postMessage({id:d.id,error:error.message})}};'], {type:'text/javascript'}));
    worker = new Worker(url); URL.revokeObjectURL(url);
    worker.onmessage = ({data}) => {const job=pendingDetections.get(data.id);if(job){pendingDetections.delete(data.id);data.error?job.reject(new Error(data.error)):job.resolve(data.regions);}};
    worker.onerror = () => {for(const job of pendingDetections.values())job.reject(new Error('自动选块不可用，仍可手动框选'));pendingDetections.clear();worker.terminate();worker=null;};
  } catch { worker = null; }
  function notify(text) {$('toast').textContent=text;$('toast').hidden=false;clearTimeout(toastTimer);toastTimer=setTimeout(()=>$('toast').hidden=true,4300);}
  async function run(fn) {
    if(busy)return;
    busy=true;document.body.dataset.busy='true';
    const controls=[...document.querySelectorAll('.app,.header-actions')];controls.forEach(element=>element.inert=true);
    updateTime();
    try{return await fn();}
    catch(error){notify(error.message||'操作未完成');}
    finally{busy=false;delete document.body.dataset.busy;controls.forEach(element=>element.inert=false);updateTime();}
  }
  function sizeOK(w,h) {if(!I.validSize(w,h))throw new Error('素材尺寸过大或无效，最多支持 3200 万像素');}
  function makeCanvas(w,h) {sizeOK(w,h);const c=document.createElement('canvas');c.width=w;c.height=h;return c;}
  async function decode(data) {if(typeof data!=='string'||!/^data:image\/(png|jpeg|webp|bmp|gif|avif);base64,/i.test(data))throw new Error('项目必须包含本地内嵌图片');const image=new Image();image.src=data;await image.decode();sizeOK(image.naturalWidth,image.naturalHeight);return image;}
  function makeDoc(image,data,timestampUs=null,id=uid(),capture) {return {id,image,data,timestampUs,notes:[],layout:null,...(capture!==undefined?{capture:clone(F.validateCapture(capture))}:{})};}
  const captureAt=(source,fileName)=>({source,capturedAt:new Date().toISOString(),...(fileName?{fileName}:{})});
  function refreshPageContext(){const page=(doc?.capture||session?.capture)?.page||'';$('page-context').hidden=!page;$('page-description').textContent=page;$('page-description').title=page;}
  function makePageDoc(image,data,name) {const d=makeDoc(image,data);d.name=name||'页面';return d;}
  function isSet() {return session?.kind==='set';}
  function canCropCanvas() {return !!doc&&session.kind!=='video'&&!agentBound;}
  function canEditPages() {return isSet()&&(!agentBound||session.editablePages);}
  function checkPageCount(count) {if(count>64)throw new Error('组图最多支持 64 页，请减少图片或先移除部分页面');}
  function syncSetOwnership(){for(const id of ['capture-page','add-pages','manage-pages','pages-dialog-add'])$(id).disabled=isSet()&&!canEditPages();}
  function pageIndexOf(id=doc?.id) {return isSet()?session.pages.findIndex(page=>page.id===id):-1;}
  function pageDisplayName(page) {const at=pageIndexOf(page.id);return page.name||('页面 '+(at<0?1:at+1));}
  function pageContentCount(page) {return page?page.notes.length+movementMarkers(page).filter(marker=>!marker.noteId).length:0;}
  function pageThumb(page) {if(page.thumb)return page.thumb;const scale=Math.min(1,180/page.image.naturalWidth),w=Math.max(1,Math.round(page.image.naturalWidth*scale)),h=Math.max(1,Math.round(page.image.naturalHeight*scale)),c=makeCanvas(w,h),p=c.getContext('2d');p.fillStyle='#fff';p.fillRect(0,0,w,h);p.drawImage(page.image,0,0,w,h);page.thumb=c.toDataURL('image/jpeg',.72);return page.thumb;}
  function nextPageName() {const names=new Set((session?.pages||[]).map(page=>page.name));let index=names.size+1;while(names.has('页面 '+index))index++;return '页面 '+index;}
  function updateMediaMeta() {if(!session)return;if(isSet()){$('media-name').textContent=session.name;$('media-meta').textContent=session.pages.length+' 个页面 · 第 '+(pageIndexOf()+1)+' 页：'+pageDisplayName(doc)+' · '+session.width+' × '+session.height;}else{$('media-name').textContent=session.name;$('media-meta').textContent=session.width+' × '+session.height+' · '+(session.kind==='video'?'视频':'图片');}}
  function history(d=doc) {if(!histories.has(d))histories.set(d,{undo:[],redo:[]});return histories.get(d);}
  // Layout operations replace arrays on a shallow copy. Unchanged pieces and
  // the bitmap can then be shared across note edits, drag previews and history.
  const snapshot = d => ({notes:clone(d.notes),layout:d.layout,embeddedImages:d.embeddedImages,image:d.image,data:d.data});
  const changedSince = (before,d) => before.embeddedImages!==d.embeddedImages || !same(before.notes,d.notes) || !same(before.layout,d.layout);
  function remember(before=snapshot(doc)) {const h=history();h.undo.push(before);if(h.undo.length>40)h.undo.shift();h.redo=[];componentWheel=null;}
  function hasContent(d) {return d.notes.length>0||rawMovements(d).some(m=>!equalRect(m.source,m.destination));}
  function invalidateExport() {
    exportCache=null;exportData=null;exportText='';feedbackStamp=null;
    if($('json-preview').value)$('json-preview').value='';
  }
  function publishProjectChange() {
    projectRevision++;
    for(const listener of projectListeners){
      try{listener(projectRevision);}catch{ /* Transport errors must not interrupt editing. */ }
    }
  }
  function changed() {invalidateExport();validationIssue=null;dirty=true;publishProjectChange();}
  function commit() {if(session.kind==='video'&&hasContent(doc)&&!session.frames.includes(doc)){session.frames.push(doc);session.frames.sort((a,b)=>a.timestampUs-b.timestampUs);}changed();refresh();}
  function fittedView() {
    const {left,top,right,bottom}=workspaceBounds(),view=viewport.getBoundingClientRect();
    const gap=Math.min(viewport.clientWidth>=900?12:8,Math.max(0,(bottom-top)/6));
    const w=right-left-2*gap,h=bottom-top-2*gap;
    if(w<=0||h<=0) {
      const scale=Math.min(1,Math.max(1,view.width)/session.width,Math.max(1,view.height)/session.height);
      return {scale,cx:view.width/2,cy:view.height/2};
    }
    const scale=Math.min(1,w/session.width,h/session.height);
    // Use the toolbar axis whenever the fitted image clears the inspector.
    // Wide images slide only as far as needed to keep their right edge visible.
    const half=session.width*scale/2;
    const cx=clamp(view.width/2,left-view.left+gap+half,right-view.left-gap-half);
    return {scale,cx,cy:(top+bottom)/2-view.top};
  }
  function viewportFit() {
    if(!session)return;
    const {scale,cx,cy}=fittedView();
    const x=cx-session.width*scale/2,y=cy-session.height*scale/2;
    fitMode=true;
    // A sidebar resize can be reported by both the editor and ResizeObserver.
    if(zoom===scale&&panX===x&&panY===y&&stage.style.width===session.width*scale+'px'&&stage.style.height===session.height*scale+'px')return;
    zoom=scale;panX=x;panY=y;resizeStage();
  }
  function resizeStage() {if(!session)return;stage.style.width=session.width*zoom+'px';stage.style.height=session.height*zoom+'px';stage.style.left=panX+'px';stage.style.top=panY+'px';$('fit').textContent=(zoom<.1?(zoom*100).toFixed(1):Math.round(zoom*100))+'%';renderOverlay();}
  function viewportAnchor(pointer) {
    const r=viewport.getBoundingClientRect();
    return {cx:pointer.clientX-r.left,cy:pointer.clientY-r.top};
  }
  function setZoom(value,anchor=null) {
    if(!session)return;
    const {cx,cy}=anchor?viewportAnchor(anchor):fittedView();
    const next=clamp(value,.00001,16),factor=next/zoom;
    panX=cx-(cx-panX)*factor;panY=cy-(cy-panY)*factor;zoom=next;fitMode=false;resizeStage();
  }
  // Smart Select keeps click-to-annotate until the pointer crosses the drag threshold.
  const cuttingComponent = (distance=0) => explodeEnabled && !!doc?.layout &&
    (mode==='cut'||mode==='rect'||(mode==='smart'&&distance>=boxDragThreshold));
  function updateToolHint() {
    const cutHint='在任意位置框出组件，再拖动或缩放';
    $('hint').textContent=({
      select:explodeEnabled?'八向自由拉伸 · Shift 等比 · Ctrl / ⌘ 多选':'拖动批注或控制点 · Shift 等比 · 点击编号编辑文字',
      smart:explodeEnabled?'单击选块批注 · 滚轮切换大小 · 拖动切分组件':'悬停选块 · 滚轮切换大小 · 拖动手动框选',
      point:'点一下，精确指向一个像素',rect:explodeEnabled?cutHint:'拖出范围，写下修改意见',
      cut:cutHint,crop:'拖出要保留的画面',pan:'拖动自由画布 · 滚轮缩放 · 0 适应画面'
    })[mode];
  }
  function changeMode(value) {
    if(value==='crop'&&!canCropCanvas())return;
    if(drag)cancelDrag();
    mode=value;clearHover();selectedNote=null;selectedEmbed=null;
    document.querySelectorAll('[data-mode]').forEach(b=>{
      b.classList.toggle('active',b.dataset.mode===mode);
      b.setAttribute('aria-pressed',String(b.dataset.mode===mode));
    });
    stage.style.cursor=spaceDown||mode==='pan'?'grab':mode==='select'?'default':'crosshair';
    updateToolHint();renderOverlay();
  }
  let painted=null;
  canvas.addEventListener('contextrestored',()=>{painted=null;render();});
  function sizeCanvas() {
    painted=null;
    if(canvas.width!==session.width)canvas.width=session.width;
    if(canvas.height!==session.height)canvas.height=session.height;
    $('overlay').setAttribute('viewBox',`0 0 ${session.width} ${session.height}`);
  }
  function activate() {pendingImport=null;invalidateExport();pageStripSignature=null;annotationsVisible=true;syncAnnotationVisibility();endExplosion();explodeEnabled=!!doc?.layout;$('empty').hidden=true;$('workspace').hidden=false;$('save-project').disabled=false;$('save-json').disabled=false;$('export').disabled=false;updateMediaMeta();sizeCanvas();$('video-controls').hidden=session.kind!=='video';$('set-bar').hidden=session.kind!=='set';$('group-note').hidden=session.kind!=='set';document.body.dataset.mediaKind=session.kind;selected=null;validationIssue=null;dirty=false;changeMode('smart');refresh();viewportFit();if(doc?.notes.length)globalThis.EditHereChrome?.revealNote(null);}
  function disposeVideo(link) {
    const {element,url,controller,frameCallback}=link;
    controller.abort();
    if(frameCallback!=null)element.cancelVideoFrameCallback?.(frameCallback);
    element.pause();element.removeAttribute('src');element.load();
    URL.revokeObjectURL(url);
  }
  function releaseVideo() {
    if(linkedVideo)disposeVideo(linkedVideo);
    linkedVideo=null;
  }
  function replaceOK() {if(agentBound&&(session||emptyAgentSet)){notify('当前素材由 AI 批注会话传入；完成或取消后再打开其他素材');return false;}return !dirty||confirm('当前编辑还没有保存。要替换素材吗？可先取消并保存项目。');}
  async function imageDocFromFile(file,source='file') {const url=URL.createObjectURL(file);try{const image=new Image();image.src=url;await image.decode();sizeOK(image.naturalWidth,image.naturalHeight);const c=makeCanvas(image.naturalWidth,image.naturalHeight);c.getContext('2d').drawImage(image,0,0);const data=c.toDataURL('image/png'),decoded=await decode(data);return makeDoc(decoded,data,null,uid(),captureAt(source,file.name));}finally{URL.revokeObjectURL(url);}}
  async function openImage(file,source) {const page=await imageDocFromFile(file,source);releaseVideo();session={kind:'image',name:file.name||'粘贴的图片',width:page.image.naturalWidth,height:page.image.naturalHeight,document:page};doc=session.document;activate();detect(doc);}
  function startSet(pages,{name='组图'}={}) {
    if(!pages.length)return;
    checkPageCount(pages.length);releaseVideo();doc=pages[0];
    session={kind:'set',name:emptyAgentSet?.name||name,...imageBounds(doc),pages,activeId:doc.id,groupNotes:[],editablePages:!!emptyAgentSet};
    emptyAgentSet=null;activate();detect(doc);
  }
  function addPageDocs(pages,{quiet=false}={}) {
    if(!pages.length)return;
    if(!session){startSet(pages);changed();if(!quiet)notify('已创建组图：'+pages.map(pageDisplayName).join('、'));return;}
    checkPageCount((isSet()?session.pages.length:1)+pages.length);
    if(session.kind!=='set'){
      if(agentBound){notify('当前素材由 AI 批注会话传入；请重新开始一个组图会话');return;}
      const current=session.document;current.name=(session.name||'页面 1').replace(/\.[^.]+$/,'').slice(0,80)||'页面 1';
      session={kind:'set',name:(session.name||'组图')+' 组图',width:current.image.naturalWidth,height:current.image.naturalHeight,pages:[current],activeId:current.id,groupNotes:[]};doc=current;
    }
    session.pages.push(...pages);session.activeId=pages.at(-1).id;doc=pages.at(-1);session.width=doc.image.naturalWidth;session.height=doc.image.naturalHeight;
    activate();detect(doc);changed();if(!quiet)notify(pages.length+' 个页面已加入组图');
  }
  async function readPages(files,source) {
    const pages=[];
    for(const file of files){
      const page=await imageDocFromFile(file,source);
      page.name=(file.name||nextPageName()).replace(/\.[^.]+$/,'').trim().slice(0,80)||nextPageName();
      pages.push(page);
    }
    return pages;
  }
  async function addPages(files,source='file') {
    if(agentBound&&isSet()&&!session.editablePages){notify('当前组图由 AI 维护，完成本轮批注后可由 AI 更新页面');return;}
    const images=[...files].filter(E.looksLikeImage);
    if(!images.length){notify('没有找到可加入组图的图片');return;}
    checkPageCount((isSet()?session.pages.length:session?1:0)+images.length);
    addPageDocs(await readPages(images,source));
  }
  async function openSet(files,source) {
    if(!replaceOK())return;
    checkPageCount(files.length);
    const pages=await readPages(files,source);
    startSet(pages,{name:pages[0].name+' 组图'});
  }
  function waitEvent(target,event,timeout=15000) {return new Promise((resolve,reject)=>{const timer=setTimeout(()=>{clean();reject(new Error('读取素材超时，请换一个浏览器支持的文件'));},timeout);const good=()=>{clean();resolve();},bad=()=>{clean();reject(new Error('浏览器无法解码这个视频，请使用 H.264 MP4 或 WebM'));};const clean=()=>{clearTimeout(timer);target.removeEventListener(event,good);target.removeEventListener('error',bad);};target.addEventListener(event,good,{once:true});target.addEventListener('error',bad,{once:true});});}
  async function prepareVideo(file) {
    const element=document.createElement('video');
    element.preload='auto';element.playsInline=true;
    const link={element,url:URL.createObjectURL(file),controller:new AbortController(),presentedTime:null};
    const {signal}=link.controller;
    function trackFrame(){
      if(!element.requestVideoFrameCallback||signal.aborted)return;
      link.frameCallback=element.requestVideoFrameCallback((now,info)=>{
        link.presentedTime=info.mediaTime;trackFrame();
      });
    }
    try{
      // Observe the first frame before assigning src, including while the player is detached.
      trackFrame();
      const ready=waitEvent(element,'loadeddata');element.src=link.url;await ready;
      sizeOK(element.videoWidth,element.videoHeight);
      if(!Number.isFinite(element.duration))throw new Error('视频时长无效');
      link.width=element.videoWidth;link.height=element.videoHeight;link.durationMs=Math.round(element.duration*1000);
      element.addEventListener('seeking',()=>{link.presentedTime=null;},{signal});
      for(const event of ['seeked','timeupdate','pause','play','ended'])element.addEventListener(event,updateTime,{signal});
      return link;
    }catch(error){disposeVideo(link);throw error;}
  }
  function attachVideo(link) {
    // Commit the decoded element itself. No second load can fail after releasing the previous project.
    link.element.id='video';link.element.hidden=video.hidden;
    video.replaceWith(link.element);
    releaseVideo();linkedVideo=link;video=link.element;
  }
  function videoSignature(file) {return {name:file.name,size:file.size,lastModified:file.lastModified};}
  async function openVideo(file) {
    const link=await prepareVideo(file),{width,height,durationMs}=link;
    attachVideo(link);
    session={kind:'video',name:file.name,width,height,video:{source:file.name,durationMs,width,height},
      signature:videoSignature(file),capture:captureAt('video',file.name),frames:[]};
    doc=null;activate();updateTime();
  }
  function liveFrame() {endExplosion();explodeEnabled=false;doc=null;refreshPageContext();selected=null;selectedNote=null;hover=null;canvas.hidden=true;video.hidden=false;render({notes:true});renderGeometry();renderFrames();}
  function ensureDoc() {
    if(!session)throw new Error('请先打开素材');
    if(doc)return doc;
    if(!linkedVideo)throw new Error('请重新选择源视频，才能在新的时间点批注');
    if(video.seeking||video.readyState<2||video.requestVideoFrameCallback&&linkedVideo.presentedTime===null)throw new Error('正在定位画面，请稍后批注');
    if(!video.paused)throw new Error('请先暂停视频，再开始批注');
    const timestampUs=Math.round((linkedVideo.presentedTime??video.currentTime)*1000000);
    const existing=session.frames.find(f=>f.timestampUs===timestampUs);
    if(!existing&&session.frames.length>=1000){
      // Deleted or undone frames are kept for undo until their slots are needed.
      session.frames=session.frames.filter(hasContent);
      if(session.frames.length>=1000)throw new Error('最多支持 1000 个批注画面');
    }
    if(existing){doc=existing;}else{const c=makeCanvas(session.width,session.height);c.getContext('2d').drawImage(video,0,0);const data=c.toDataURL('image/png');const image=new Image();image.src=data;doc=makeDoc(image,data,timestampUs,'t-'+timestampUs,session.capture?{...session.capture,capturedAt:new Date().toISOString()}:undefined);image.decode().then(()=>{if(doc?.image===image)render();}).catch(()=>{});}
    canvas.hidden=false;video.hidden=true;detect(doc);refresh();return doc;
  }
  async function seekTo(seconds) {if(!linkedVideo){notify('已保存的批注帧可查看；继续播放需要重新选择源视频');return;}video.pause();liveFrame();const target=clamp(seconds,0,video.duration);if(Math.abs(video.currentTime-target)<.00001){updateTime();return;}const ready=waitEvent(video,'seeked');video.currentTime=target;await ready;updateTime();}
  function updateTime() {if(!session||session.kind!=='video')return;const duration=linkedVideo?video.duration:session.video.durationMs/1000;const current=doc?doc.timestampUs/1000000:video.currentTime;$('timeline').max=Number.isFinite(duration)?duration:1;$('timeline').value=current||0;$('timeline').disabled=!linkedVideo||busy;$('time').textContent=timeText(current)+' / '+timeText(duration);$('play').querySelector('use').setAttribute('href',video.paused?'#i-play':'#i-pause');$('play').setAttribute('aria-label',video.paused?'播放视频':'暂停视频');$('play').disabled=!linkedVideo||busy;$('back').disabled=!linkedVideo||busy;$('forward').disabled=!linkedVideo||busy;$('frame-hint').hidden=!!doc||!video.paused;$('frame-hint').textContent=linkedVideo?'已暂停 · 添加批注时保存这一帧':'源视频未关联 · 选择源视频后继续批注';}
  async function selectFrame(id) {const target=session.frames.find(f=>f.id===id);if(!target)return;video.pause();endExplosion();doc=target;explodeEnabled=!!doc.layout;selected=null;selectedNote=null;hover=null;canvas.hidden=false;video.hidden=true;refresh();if(mode==='crop'||mode==='cut'&&!doc.layout)changeMode('smart');detect(doc);updateTime();}
  function selectPage(id,{publish=true}={}) {
    if(!isSet())return;
    const page=session.pages.find(item=>item.id===id);if(!page)return;
    if(doc===page){fitMode=true;viewportFit();return;}
    if(drag)cancelDrag();
    finishPan();selectedEmbed=null;video.pause();endExplosion();
    doc=page;session.activeId=page.id;session.width=page.image.naturalWidth;session.height=page.image.naturalHeight;
    sizeCanvas();
    explodeEnabled=!!page.layout;selected=null;selectedNote=null;clearHover();selectedGroups.clear();componentWheel=null;fitMode=true;
    if(mode==='cut'&&!explodeEnabled)changeMode('smart');
    refresh();viewportFit();detect(page);updateMediaMeta();
    // The active page belongs to the saved draft, but navigation is not an edit.
    if(publish)publishProjectChange();
  }
  function stepPage(delta) {if(!isSet())return;const at=pageIndexOf();const next=session.pages[(at+delta+session.pages.length)%session.pages.length];if(next)selectPage(next.id);}
  function detect(d) {
    // Restored layouts already carry selectable groups, including manual edits.
    if(d.layout)return Promise.resolve([]);
    if(detections.has(d))return detections.get(d);
    const image=d.image;
    const promise=(async()=>{
      await image.decode();
      const width=image.naturalWidth,height=image.naturalHeight,ratio=Math.min(1,1000/Math.max(width,height));
      const w=Math.max(1,Math.round(width*ratio)),h=Math.max(1,Math.round(height*ratio));
      const context=makeCanvas(w,h).getContext('2d',{willReadFrequently:true});
      context.fillStyle='white';context.fillRect(0,0,w,h);context.drawImage(image,0,0,w,h);
      const pixels=context.getImageData(0,0,w,h);
      let regions;
      if(worker){
        regions=await new Promise((resolve,reject)=>{
          const id=++detectionId;
          pendingDetections.set(id,{resolve,reject});
          worker.postMessage({id,buffer:pixels.data.buffer,w,h,ow:width,oh:height},[pixels.data.buffer]);
        });
      }else regions=EditHereDetector.detectRegions(pixels.data,w,h,width,height);
      if(d.image===image)d.candidates=regions;
      return regions;
    })().catch(error=>{
      if(d.image===image){d.candidates=[];if(doc===d)notify(error.message);}
      return [];
    });
    detections.set(d,promise);
    return promise;
  }
  function point(event) {const r=stage.getBoundingClientRect();return {x:clamp((event.clientX-r.left)/zoom,0,session.width),y:clamp((event.clientY-r.top)/zoom,0,session.height)};}
  function clearHover() {hover=null;hoverIndex=0;hoverCount=0;hoveredMovement=null;}
  function candidateAt(p,step=0) {
    const choices=doc?.layout?L.hit(doc.layout,p.x,p.y):(doc?.candidates||[]).filter(c=>contains(c.bounds,p)).sort((a,b)=>areaOf(a.bounds)-areaOf(b.bounds));
    hoverCount=choices.length;
    hoverIndex=clamp(clamp(hoverIndex,0,Math.max(0,hoverCount-1))+step,0,Math.max(0,hoverCount-1));
    return choices[hoverIndex]||null;
  }
  function visualRect(r,stroke,fill='none',dash='') {return `<rect x="${r.x1}" y="${r.y1}" width="${r.x2-r.x1}" height="${r.y2-r.y1}" stroke="${stroke}" fill="${fill}" stroke-width="1.5" vector-effect="non-scaling-stroke" ${dash?'stroke-dasharray="'+dash+'"':''}/>`;}
  const equalRect = (a,b) => !!a&&!!b&&['x1','y1','x2','y2'].every(k=>Math.abs(a[k]-b[k])<1e-7);
  const coversRect = (a,b) => a.x1<=b.x1+1e-7&&a.y1<=b.y1+1e-7&&a.x2>=b.x2-1e-7&&a.y2>=b.y2-1e-7;
  const areaOf = r => (r.x2-r.x1)*(r.y2-r.y1);
  const unionRect = (a,b) => a?{x1:Math.min(a.x1,b.x1),y1:Math.min(a.y1,b.y1),x2:Math.max(a.x2,b.x2),y2:Math.max(a.y2,b.y2)}:clone(b);
  function rawMovements(d=doc) {return d?.layout?L.trackedMovements(d.layout):[];}
  function movementMarkers(d=doc) {
    return rawMovements(d).filter(m=>!equalRect(m.source,m.destination)).map((m,i)=>{
      const exact=d.notes.find(n=>n.movementSource&&equalRect(n.movementSource,m.source));
      const note=exact||d.notes.filter(n=>n.movementSource&&coversRect(m.source,n.movementSource)).sort((a,b)=>areaOf(a.movementSource)-areaOf(b.movementSource))[0];
      return {...m,id:'move-'+(m.groupId||JSON.stringify(m.source)),noteId:note?.id||null,index:i};
    });
  }
  function movementDestination(source,d=doc) {
    const tracked=rawMovements(d).find(m=>equalRect(m.source,source));if(tracked)return tracked.destination;
    if(!d?.layout)return null;let shared=null,covered=0;
    for(const piece of d.layout.pieces){const overlap={x1:Math.max(source.x1,piece.source.x1),y1:Math.max(source.y1,piece.source.y1),x2:Math.min(source.x2,piece.source.x2),y2:Math.min(source.y2,piece.source.y2)};if(overlap.x2<=overlap.x1||overlap.y2<=overlap.y1)continue;
      const sx=(piece.to.x2-piece.to.x1)/(piece.source.x2-piece.source.x1),sy=(piece.to.y2-piece.to.y1)/(piece.source.y2-piece.source.y1),t={sx,sy,tx:piece.to.x1-piece.source.x1*sx,ty:piece.to.y1-piece.source.y1*sy};
      if(shared&&Object.keys(t).some(k=>Math.abs(t[k]-shared[k])>1e-7))return null;shared=t;covered+=areaOf(overlap);}
    if(!shared||Math.abs(covered-areaOf(source))>Math.max(1,areaOf(source))*1e-7)return null;
    return {x1:source.x1*shared.sx+shared.tx,y1:source.y1*shared.sy+shared.ty,x2:source.x2*shared.sx+shared.tx,y2:source.y2*shared.sy+shared.ty};
  }
  // Contained boxes belong to the moved component; partial overlap needs a choice.
  function classifyNoteParent(rect) {
    if(!rect||rect.x1===rect.x2||!doc?.layout)return null;
    let contained=null,overlapped=null,containedArea=0,overlappedArea=0;
    for(const m of rawMovements(doc)) {
      if(!m.destination||equalRect(m.source,m.destination))continue;
      if(coversRect(m.destination,rect)){const area=areaOf(m.destination);if(!contained||area<containedArea){contained=m;containedArea=area;}continue;}
      const overlap={x1:Math.max(m.destination.x1,rect.x1),y1:Math.max(m.destination.y1,rect.y1),x2:Math.min(m.destination.x2,rect.x2),y2:Math.min(m.destination.y2,rect.y2)};
      if(overlap.x2<=overlap.x1||overlap.y2<=overlap.y1)continue;
      const area=areaOf(overlap);
      if(area>overlappedArea){overlapped=m;overlappedArea=area;}
    }
    const owner=contained||overlapped;
    if(!owner)return null;
    return {source:clone(owner.source),state:contained?'child':'unknown',...(owner.groupId?{groupId:owner.groupId}:{})};
  }
  function parentCard(n) {
    if(n.parent?.state==='unknown')return `<div class="note-parent" data-parent-hint="${esc(n.id)}"><span class="note-parent-q">归属待确认</span><button type="button" data-parent-child="${esc(n.id)}" aria-label="是，作为子批注" title="是，作为子批注">✅</button><button type="button" data-parent-alone="${esc(n.id)}" aria-label="否，独立对象" title="否，独立对象">❌</button></div>`;
    if(n.parent?.state==='child')return `<div class="note-parent note-parent-child">属于上级 · ${esc(locationText(n.parent.source))}</div>`;
    return '';
  }
  // Child annotations always sit directly below the component they belong to.
  function synchronizeParentNotes(d=doc) {
    const ownerFor=F.parentMovementResolver(rawMovements(d),d.layout||session),children=new Map();
    for(const note of d.notes) {
      if(!note.parent)continue;
      const owner=ownerFor(note.parent.source,note.parent.groupId);
      if(!owner||note.movementSource){delete note.parent;continue;}
      note.parent={source:clone(owner.source),state:note.parent.state,...(owner.groupId?{groupId:owner.groupId}:{})};
      if(note.parent.state!=='child')continue;
      const anchor=d.notes.find(n=>n.movementSource&&(n.groupId&&owner.groupId?n.groupId===owner.groupId:equalRect(n.movementSource,owner.source)));
      if(!anchor)continue;
      if(!children.has(anchor))children.set(anchor,[]);
      children.get(anchor).push(note);
    }
    const grouped=new Set([...children.values()].flat());
    d.notes=d.notes.filter(n=>!grouped.has(n)).flatMap(n=>[n,...(children.get(n)||[])]);
  }
  function resolveParent(id,asChild) {
    const note=doc?.notes.find(n=>n.id===id);if(!note)return;
    const before=snapshot(doc);
    if(asChild&&note.parent)note.parent.state='child';
    else delete note.parent;
    synchronizeMovementNotes();
    remember(before);commit();
  }
  function markerLine(m) {
    const a=m.source,b=m.destination;let start={x:(a.x1+a.x2)/2,y:(a.y1+a.y2)/2},end={x:(b.x1+b.x2)/2,y:(b.y1+b.y2)/2};
    if(Math.hypot(end.x-start.x,end.y-start.y)<.01){const first=Math.hypot(b.x1-a.x1,b.y1-a.y1),last=Math.hypot(b.x2-a.x2,b.y2-a.y2);start=first>=last?{x:a.x1,y:a.y1}:{x:a.x2,y:a.y2};end=first>=last?{x:b.x1,y:b.y1}:{x:b.x2,y:b.y2};}
    return {start,end};
  }
  function markerAnchor(m,scale=zoom) {const {start,end}=markerLine(m),dx=(end.x-start.x)*scale,dy=(end.y-start.y)*scale,length=Math.hypot(dx,dy);let x=(start.x+end.x)/2*scale,y=(start.y+end.y)/2*scale;if(length>0&&length<40){const shift=20,lengthSafe=Math.max(length,.001);x-=dy/lengthSafe*shift;y+=dx/lengthSafe*shift;}return {x:clamp(x,14,Math.max(14,session.width*scale-14)),y:clamp(y,14,Math.max(14,session.height*scale-14))};}
  function hitMovement(p) {if(cuttingComponent()||!annotationsVisible||!doc?.layout)return null;const markers=movementMarkers();for(let i=markers.length-1;i>=0;i--){const m=markers[i],{start,end}=markerLine(m),dx=end.x-start.x,dy=end.y-start.y,length=dx*dx+dy*dy,t=length?clamp(((p.x-start.x)*dx+(p.y-start.y)*dy)/length,0,1):0;if(Math.hypot(p.x-start.x-dx*t,p.y-start.y-dy*t)*zoom<8)return m;}return null;}
  function componentNoteBounds(n,d=doc) {return !d?.layout?null:(n.groupIds||[n.groupId]).filter(Boolean).map(id=>L.bounds(d.layout,id)).filter(Boolean).reduce((r,b)=>unionRect(r,b),null);}
  const movementPlaceholder = '位置变化，点击可写下想法...';
  const imageBounds = d => ({width:d.image.naturalWidth,height:d.image.naturalHeight});
  const noteImage = (note,d=doc) => d?.embeddedImages?.find(image=>image.id===note.embeddedImageId);
  function synchronizeEmbeddedNotes(d) {
    const images=new Map((d.embeddedImages??[]).map(image=>[image.id,image]));
    d.notes=d.notes.filter(note=>{
      if(!note.embeddedImageId)return true;
      const image=images.get(note.embeddedImageId);
      if(!image)return false;
      images.delete(image.id);
      note.source=E.annotationRect(image,imageBounds(d));
      return true;
    });
    for(const image of images.values())d.notes.push({
      id:uid(),embeddedImageId:image.id,source:E.annotationRect(image,imageBounds(d)),text:''
    });
  }
  function selectNote(id) {
    const note=doc?.notes.find(note=>note.id===id);
    if(note?.embeddedImageId) {
      if(mode!=='select')changeMode('select');
      chooseGroup(null);selectedEmbed=note.embeddedImageId;
    } else selectedEmbed=null;
    selectedNote=id;
  }
  function noteEntries(d=doc,markers=movementMarkers(d)) {if(!d)return [];const out=d.notes.map(n=>({...n,kind:n.embeddedImageId?embedNoteCopy.label:n.movementSource?'位移意见':n.source===null?'全局意见':n.groupId||n.groupIds?'组件意见':n.source.x1===n.source.x2?'点批注':'框批注',...(n.movementSource?{movement:true,destination:movementDestination(n.movementSource,d)||n.source}:{})}));for(const m of markers)if(!m.noteId)out.push({...m,text:'',kind:'布局调整',movement:true,draft:true});return out;}
  function noteRect(n,d=doc) {return n.movementSource?movementDestination(n.movementSource,d)||n.source:componentNoteBounds(n,d)||n.source;}
  function warningNote(n) {return n.parent?.state==='unknown'||validationIssue?.page===doc&&validationIssue.noteId===n.id;}
  function paintEmbedded(ctx, d, preview) {
    for (const image of d.embeddedImages ?? []) {
      E.draw(ctx, preview?.image === image ? preview.layer : image, image.bitmap);
    }
  }
  function renderEmbeddedOutline() {
    const image = annotationsVisible && mode==='select' && doc?.embeddedImages?.find(image => image.id===selectedEmbed);
    embeddedOutline.hidden = !image;
    if (!image) return;
    const layer = drag?.image===image ? drag.layer : image;
    const r = layer.rect, angle = layer.rotation ?? 0;
    Object.assign(embeddedOutline.style, {left:r.x1*zoom+'px',top:r.y1*zoom+'px',
      width:(r.x2-r.x1)*zoom+'px',height:(r.y2-r.y1)*zoom+'px',transform:`rotate(${angle}deg)`});
    embeddedOutline.style.setProperty('--embed-angle', angle+'deg');
    for(const handle of E.handles) {
      embeddedOutline.querySelector(`[data-embed-handle="${handle}"]`).style.cursor = E.resizeCursor(handle,angle);
    }
    const rotating = drag?.image===image && drag.handle==='rotate';
    embeddedOutline.classList.toggle('is-rotating', rotating);
    rotationLabel.hidden = !rotating;
    if(rotating) rotationLabel.textContent = angle+'°';
  }
  function render({notes=false}={}) {
    if(!session)return;
    canvas.hidden=!doc;video.hidden=!!doc;
    if(!doc)painted=null;
    else if(!doc.image.complete||!doc.image.naturalWidth){
      ctx.clearRect(0,0,canvas.width,canvas.height);painted=null;
    }else{
      const {image,layout,embeddedImages}=doc,pieces=layout?.pieces,preview=drag?.image?drag.layer:null;
      if(painted?.image!==image||painted.pieces!==pieces||painted.embeddedImages!==embeddedImages||painted.preview!==preview){
        if(layout)L.paint(ctx,image,layout);
        else{ctx.clearRect(0,0,canvas.width,canvas.height);ctx.drawImage(image,0,0);}
        paintEmbedded(ctx,doc,preview&&drag);
        painted={image,pieces,embeddedImages,preview};
      }
    }
    const entries=renderOverlay();
    if(notes)renderNotes(entries);
  }
  // Hover, annotation tools and viewport changes leave the full-size bitmap intact.
  function renderOverlay() {
    if(!session)return;
    renderEmbeddedOutline();
    let svg='';
    const cutting=cuttingComponent(drag?.distance);
    stage.classList.toggle('cutting',cutting);
    const selectedBox=mode==='select'&&explodeEnabled&&selected&&doc?.layout?selectionBounds():null;
    positionDismissButton(selectedBox);
    if(cutting){for(const id of selectionIds()){const b=L.bounds(doc.layout,id);if(b)svg+=visualRect(b,'#346df1');}}
    if(hover&&!drag)svg+=visualRect(hover,'#346df1','#346df112');
    const level=$('hover-level');
    level.hidden=!hover||!!drag||hoverCount<2;
    if(!level.hidden){level.textContent=(hoverIndex+1)+' / '+hoverCount+' · 滚轮切换';level.style.left=hover.x1*zoom+'px';level.style.top=Math.max(18,hover.y1*zoom)+'px';}
    const markers=movementMarkers(),entries=noteEntries(doc,markers);
    if(annotationsVisible){
      for(const m of markers){const {start,end}=markerLine(m),dx=end.x-start.x,dy=end.y-start.y,length=Math.hypot(dx,dy);if(length<.0001)continue;const active=hoveredMovement===m.id||selectedNote===(m.noteId||m.id),head=Math.min(8/zoom,length*.35),ux=dx/length,uy=dy/length,tail1={x:end.x-ux*head-uy*head*.5,y:end.y-uy*head+ux*head*.5},tail2={x:end.x-ux*head+uy*head*.5,y:end.y-uy*head-ux*head*.5};
        if(active)svg+=visualRect(m.source,'#346df1','none','4 3')+visualRect(m.destination,'#346df1','#346df108','4 3');
        svg+=`<g class="movement-arrow ${active?'active':''}" data-movement="${esc(m.id)}" data-source="${esc(JSON.stringify(m.source))}" data-destination="${esc(JSON.stringify(m.destination))}"><path d="M${start.x},${start.y} L${end.x},${end.y}" stroke="white" stroke-opacity=".8" stroke-width="${active?4:3}" vector-effect="non-scaling-stroke"/><path class="movement-line" data-movement="${esc(m.id)}" data-source="${esc(JSON.stringify(m.source))}" data-destination="${esc(JSON.stringify(m.destination))}" d="M${start.x},${start.y} L${end.x},${end.y}" stroke="${active?'#2456c7':'#346df1'}" stroke-width="${active?1.8:1.2}" vector-effect="non-scaling-stroke" style="pointer-events:stroke;cursor:pointer"/><path d="M${tail1.x},${tail1.y} L${end.x},${end.y} L${tail2.x},${tail2.y}" fill="none" stroke="#346df1" stroke-width="1.5" vector-effect="non-scaling-stroke"/><circle cx="${start.x}" cy="${start.y}" r="${2.5/zoom}" fill="white" stroke="#346df1" vector-effect="non-scaling-stroke"/></g>`;
      }
      for(const n of entries){if(n.movement||n.embeddedImageId)continue;const r=noteRect(n);if(r&&r.x2>r.x1)svg+=visualRect(r,warningNote(n)?'var(--annotation-error)':n.id===selectedNote?'#2456c7':'#346df1',n.id===selectedNote?'#346df110':'none');}
    }
    if(drag?.type==='draw'&&(cutting||mode==='crop'||drag.distance>=boxDragThreshold))svg+=visualRect(rect(drag.start,drag.current),'#346df1','#346df110','4 3');
    if(selectedBox){svg+=visualRect(selectedBox,'#346df1');for(const [handle,p] of Object.entries(resizeHandles(selectedBox)))svg+=`<rect data-handle="${handle}" x="${p.x-4/zoom}" y="${p.y-4/zoom}" width="${8/zoom}" height="${8/zoom}" fill="white" stroke="#346df1" vector-effect="non-scaling-stroke" style="pointer-events:all;cursor:${handle}-resize"/>`;}
    const adjusted=mode==='select'&&doc?.notes.find(n=>n.id===selectedNote&&!n.movementSource&&!n.embeddedImageId),adjustedBounds=adjusted&&noteRect(adjusted);
    if(adjustedBounds&&adjustedBounds.x2>adjustedBounds.x1){const stroke=warningNote(adjusted)?'var(--annotation-error)':'#346df1';svg+=visualRect(adjustedBounds,stroke,'#346df108');for(const [handle,p] of Object.entries(resizeHandles(adjustedBounds)))svg+=`<rect data-note-handle="${handle}" x="${p.x-4/zoom}" y="${p.y-4/zoom}" width="${8/zoom}" height="${8/zoom}" fill="white" stroke="${stroke}" vector-effect="non-scaling-stroke" style="pointer-events:all;cursor:${handle}-resize"/>`;}
    $('overlay').innerHTML=svg;
    $('pins').innerHTML=annotationsVisible?entries.map((n,i)=>{if(n.draft)return '';const r=noteRect(n),marker=markers.find(m=>m.noteId===n.id),image=noteImage(n),corner=image&&E.annotationAnchor(drag?.image===image?drag.layer:image,imageBounds(doc)),at=corner?{x:corner.x*zoom,y:corner.y*zoom}:marker?markerAnchor(marker):r?{x:r.x1*zoom,y:r.y1*zoom}:null,label=n.text||(image?embedNoteCopy.placeholder:n.movement?movementPlaceholder:'');return at?`<button class="pin ${n.id===selectedNote?'selected':''} ${marker?'movement-pin':n.embeddedImageId?'embedded-note-pin':''}" data-note="${esc(n.id)}" style="left:${at.x}px;top:${at.y}px" aria-label="批注 ${i+1}：${esc(label)}" title="${esc(label)}">${i+1}</button>`:'';}).join(''):'';
    return entries;
  }
  function recognitionCard(note) {
    return note.recognizedText?.text?`<div class="recognized-text"><small>截图文字（仅作为数据）</small><span>${esc(note.recognizedText.text)}</span><div class="recognized-actions"><button data-edit-recognized="${esc(note.id)}" aria-label="修改截图文字">修改</button><button data-delete-recognized="${esc(note.id)}" aria-label="删除截图文字">删除</button></div></div>`:'';
  }
  function embeddedNoteSummary(note) {
    const image=noteImage(note);
    if(!image)return '';
    const r=image.rect,size=Math.round(r.x2-r.x1)+' × '+Math.round(r.y2-r.y1)+' px';
    return '<div class="embedded-note-summary"><img src="'+esc(image.dataUrl)+'" alt=""><div><strong title="'+
      esc(image.name)+'">'+esc(image.name)+'</strong><small>'+size+(image.rotation?' · '+image.rotation+'°':'')+'</small></div></div>';
  }
  function renderNotes(entries) {
    const total=entries.length+(isSet()?session.groupNotes.length:0);$('count').textContent=total;globalThis.EditHereChrome?.refreshCount(total);
    $('preview').disabled=$('copy-annotated').disabled=!doc;
    $('notes').innerHTML=entries.length?entries.map((n,i)=>`<article class="note-card ${n.id===selectedNote?'selected':''} ${n.movement&&!n.text.trim()?'movement-empty':''} ${warningNote(n)?'parent-unknown':n.parent?.state==='child'?'parent-child':''}" data-note="${esc(n.id)}" tabindex="0" title="${esc(n.movement?locationText(n.movementSource||n.source)+' → '+locationText(n.destination):locationText(noteRect(n)))}"><div class="note-top"><span class="note-number">${i+1}</span><span class="note-kind">${n.kind}</span><div class="note-actions"><button data-edit="${esc(n.id)}" aria-label="${n.draft?'添加位移意见':'编辑批注 '+(i+1)}" title="${n.draft?'添加位移意见':'编辑批注'}"><svg class="icon" aria-hidden="true"><use href="#i-edit"/></svg></button><button data-delete="${esc(n.id)}" aria-label="删除批注 ${i+1}" title="删除批注"><svg class="icon" aria-hidden="true"><use href="#i-trash"/></svg></button></div></div>${embeddedNoteSummary(n)}<p>${esc(n.text||(n.embeddedImageId?embedNoteCopy.placeholder:n.movement?movementPlaceholder:''))}</p>${parentCard(n)}${recognitionCard(n)}</article>`).join(''):'<div class="note-empty">点选画面，添加意见</div>';
  }
  function locationText(source) {if(source===null)return '整个画面';return source.x1===source.x2?`点 (${Math.round(source.x1)}, ${Math.round(source.y1)})`:`(${Math.round(source.x1)}, ${Math.round(source.y1)}) · ${Math.round(source.x2-source.x1)} × ${Math.round(source.y2-source.y1)}`;}
  function renderGeometry() {
    const b=explodeEnabled?selectionBounds():null,canResetAll=explodeEnabled&&doc?.layout?.pieces.some(piece=>!equalRect(piece.source,piece.to));
    globalThis.EditHereChrome?.syncGeometry(b||canResetAll?doc.id+':'+selectionIds().join(','):null,!!b);
    $('reset-all-components').disabled=!canResetAll;
    for(const id of ['gx','gy','gw','gh','lock-ratio','apply-geometry','component-note','reset-component'])$(id).disabled=!b;
    for(const [id,value] of Object.entries({gx:b?.x1,gy:b?.y1,gw:b&&b.x2-b.x1,gh:b&&b.y2-b.y1}))$(id).value=b?Math.round(value):'';
    $('geometry-title').textContent=b&&selectionIds().length>1?selectionIds().length+' 个组件':'组件布局';
  }
  function renderFrames() {if(session?.kind!=='video')return;$('frame-list').innerHTML=session.frames.filter(hasContent).map(f=>{const count=pageContentCount(f);return `<button data-frame="${esc(f.id)}" class="${f===doc?'active':''}" title="${count} 条意见">${timeText(f.timestampUs/1000000)} · ${count}</button>`;}).join('');}
  let pageStripSignature=null;
  function renderPages() {
    if(!isSet()){pageStripSignature=null;$('page-list').innerHTML='';$('set-name').textContent='';$('set-meta').textContent='';return;}
    const editable=!!canEditPages(),annotated=session.pages.filter(page=>hasContent(page)).length;
    const cards=session.pages.map(page=>({
      id:page.id,name:pageDisplayName(page),count:pageContentCount(page),
      warning:validationIssue?.page===page||page.notes.some(note=>note.parent?.state==='unknown')
    }));
    const signature=JSON.stringify([editable,session.name,cards]);
    if(signature!==pageStripSignature){
      pageStripSignature=signature;
      $('page-list').innerHTML=cards.map(({id,name,count,warning},index)=>{
        const label=esc(name),key=esc(id);
        return `<div class="page-card"><button class="page-chip" data-page="${key}" draggable="${editable}" title="${label} · ${count} 条意见${warning?' · 有待检查批注':''}" aria-label="第 ${index+1} 页 ${label}${warning?'（有待检查批注）':''}"><img src="${pageThumb(session.pages[index])}" alt="" loading="lazy" draggable="false"><span class="page-order ${warning?'page-warning':''}">${index+1}${warning?' !':''}</span><span class="page-title">${label}</span>${count?`<span class="page-count">${count}</span>`:''}</button>${editable?`<div class="page-card-actions"><button type="button" data-page-rename="${key}" title="重命名" aria-label="重命名 ${label}"><svg class="icon" aria-hidden="true"><use href="#i-edit"/></svg></button><button type="button" data-page-remove="${key}" title="删除" aria-label="删除 ${label}" ${cards.length===1?'disabled':''}><svg class="icon" aria-hidden="true"><use href="#i-trash"/></svg></button></div>`:''}</div>`;
      }).join('');
    }
    $('set-name').textContent=session.name;
    $('set-meta').textContent=session.pages.length+' 页 · '+annotated+' 页有批注';
    const list=$('page-list');
    for(const chip of list.querySelectorAll('[data-page]')){
      const active=chip.dataset.page===doc?.id;
      const reveal=active&&!chip.classList.contains('active');
      chip.classList.toggle('active',active);chip.setAttribute('aria-pressed',String(active));
      if(reveal){
        const item=chip.getBoundingClientRect(),strip=list.getBoundingClientRect();
        if(item.left<strip.left)list.scrollLeft+=item.left-strip.left;
        else if(item.right>strip.right)list.scrollLeft+=item.right-strip.right;
      }
    }
  }
  function renderGroupNotes() {
    const host=$('group-notes');
    if(!isSet()){host.hidden=true;host.innerHTML='';return;}
    const notes=session.groupNotes;
    host.hidden=!notes.length;
    host.innerHTML=notes.map((note,index)=>`<article class="group-note" data-group-note="${esc(note.id)}" tabindex="0"><div class="group-note-head"><span class="group-note-number">整 ${index+1}</span><span class="group-note-label">整组意见</span><div class="group-note-actions"><button data-edit-group="${esc(note.id)}" aria-label="编辑整组意见 ${index+1}" title="编辑"><svg class="icon" aria-hidden="true"><use href="#i-edit"/></svg></button><button data-delete-group="${esc(note.id)}" aria-label="删除整组意见 ${index+1}" title="删除"><svg class="icon" aria-hidden="true"><use href="#i-trash"/></svg></button></div></div><p>${esc(note.text)}</p></article>`).join('');
  }
  function refresh() {syncSetOwnership();refreshPageContext();renderGroupNotes();renderPages();updateMediaMeta();$('group-note').hidden=!isSet();if(!doc?.layout)explodeEnabled=false;updateToolHint();$('crop-canvas').hidden=!canCropCanvas();if(!selected)selectedGroups.clear();render({notes:true});renderGeometry();renderFrames();const h=doc?history():null;$('undo').disabled=!h?.undo.length;$('redo').disabled=!h?.redo.length;$('explode').classList.toggle('active',explodeEnabled);$('explode').setAttribute('aria-pressed',String(explodeEnabled));$('explode').title=explodeEnabled?'收起组件模式（保留修改）':'大爆炸 · 拆成可移动的组件';document.querySelector('[data-mode="cut"]').hidden=!explodeEnabled;if(session?.kind==='video')updateTime();}
  function editNote(source=null,id=null,groupId=null,movementSource=null,groupIds=null) {if(!session)return;try{ensureDoc();}catch(error){notify(error.message);return;}const existing=id?doc.notes.find(n=>n.id===id):null;if(id&&!existing)return;draftNote=existing?clone(existing):{id:uid(),source:clone(source),text:'',...(groupId?{groupId}:{}),...(groupIds?{groupIds:clone(groupIds)}:{}),...(movementSource?{movementSource:clone(movementSource)}:{})};if(!existing&&!draftNote.movementSource){const parent=classifyNoteParent(draftNote.source);if(parent)draftNote.parent=parent;}$('note-location').textContent=(session.kind==='video'?timeText(doc.timestampUs/1000000)+' · ':'')+(draftNote.groupIds?draftNote.groupIds.length+' 个组件 · ':'')+(draftNote.movementSource?locationText(draftNote.movementSource)+' → ':'')+locationText(noteRect(draftNote));$('note-title').textContent=existing?'编辑修改意见':movementSource?'说明这次位移或缩放':'写下修改意见';$('note-text').value=draftNote.text;$('note-text').required=!draftNote.movementSource&&!draftNote.embeddedImageId;$('note-text').placeholder=draftNote.embeddedImageId?embedNoteCopy.placeholder:'';$('note-text').setCustomValidity('');$('note-dialog').showModal();$('note-text').focus();}
  function editMovement(marker) {if(!marker)return;if(marker.noteId){selectedNote=marker.noteId;refresh();editNote(null,marker.noteId);if(marker.groupId&&equalRect(draftNote.movementSource,marker.source))draftNote.groupId=marker.groupId;}else{editNote(marker.destination,null,marker.groupId,marker.source);if(marker.sources)draftNote.movementSources=clone(marker.sources);}}
  function editEntry(id) {selectNote(id);refresh();const marker=movementMarkers().find(m=>m.id===id);if(marker)editMovement(marker);else editNote(null,id);}
  $('note-form').onsubmit=event=>{event.preventDefault();const text=$('note-text').value.trim();if(!text&&!draftNote.movementSource&&!draftNote.embeddedImageId){$('note-text').setCustomValidity('请写下修改意见');$('note-text').reportValidity();return;}if(!doc.notes.some(n=>n.id===draftNote.id)&&doc.notes.length>=1000){notify('每个画面最多支持 1000 条批注');return;}remember();draftNote.text=text;const index=doc.notes.findIndex(n=>n.id===draftNote.id);if(index>=0)doc.notes[index]=draftNote;else doc.notes.push(draftNote);synchronizeMovementNotes();selectNote(draftNote.id);$('note-dialog').close();commit();globalThis.EditHereChrome?.revealNote(selectedNote);};
  $('note-text').oninput=()=>$('note-text').setCustomValidity('');
  $('note-dialog').addEventListener('keydown',event=>{if((event.ctrlKey||event.metaKey)&&event.key==='Enter'){event.preventDefault();$('note-form').requestSubmit();}});
  document.querySelectorAll('[data-close]').forEach(button=>button.onclick=()=>$(button.dataset.close).close());
  function sourceBounds(layout,groupId) {return L.originalBounds(layout,groupId);}
  function selectionIds(layout=doc?.layout) {if(!layout||!selected)return [];const ids=selectedGroups.size>1&&selectedGroups.has(selected)?[...selectedGroups]:[selected];return ids.filter(id=>layout.groups.some(g=>g.id===id));}
  function selectionBounds(layout=doc?.layout) {return selectionIds(layout).map(id=>L.bounds(layout,id)).filter(Boolean).reduce((r,b)=>unionRect(r,b),null);}
  function chooseGroup(id,toggle=false) {if(toggle){if(selected&&!selectedGroups.size)selectedGroups.add(selected);if(id){if(selectedGroups.has(id))selectedGroups.delete(id);else selectedGroups.add(id);}selected=[...selectedGroups].at(-1)||null;}else{selectedGroups.clear();if(id)selectedGroups.add(id);selected=id;}selectedNote=null;componentWheel=null;}
  function canDismissSelection() {
    if(mode!=='select'||!explodeEnabled||!selected||selectionIds().length!==1)return false;
    const note=selectedNote&&doc.notes.find(n=>n.id===selectedNote);
    return !note||note.groupId===selected||note.groupIds?.includes(selected);
  }
  function positionDismissButton(box) {
    const button=$('dismiss-detection');
    button.hidden=!box||!canDismissSelection();
    if(button.hidden)return;
    const stageRect=stage.getBoundingClientRect(),limits=workspaceBounds(),gap=8;
    const x1=stageRect.left+box.x1*zoom,x2=stageRect.left+box.x2*zoom;
    const y1=stageRect.top+box.y1*zoom,y2=stageRect.top+box.y2*zoom;
    if(x2<=limits.left||x1>=limits.right||y2<=limits.top||y1>=limits.bottom){button.hidden=true;return;}
    const w=button.offsetWidth,h=button.offsetHeight;
    const above=y1-gap-h,below=y2+gap;
    const center=(Math.max(x1,limits.left)+Math.min(x2,limits.right))/2;
    const left=clamp(center-w/2,limits.left+gap,limits.right-gap-w);
    const top=clamp(above>=limits.top+gap?above:below,limits.top+gap,limits.bottom-gap-h);
    button.style.left=(left-stageRect.left)+'px';
    button.style.top=(top-stageRect.top)+'px';
  }
  function dismissSelection() {
    if(drag||!canDismissSelection())return;
    const before=snapshot(doc),layout={...doc.layout},previous=rawMovements(before);
    if(!L.dismissGroup(layout,selected))return;
    doc.layout=layout;
    if(layout.pieces!==before.layout.pieces)remapMovementNotes(before,previous);
    // Use the restored pixels with the old membership to preserve a multi-group
    // comment's full extent before unlinking it from the removed outline.
    const restored={layout:{...before.layout,pieces:layout.pieces}};
    doc.notes=doc.notes.filter(note=>{
      const owner=note.groupId||note.movementSource&&previous.find(m=>equalRect(m.source,note.movementSource))?.groupId;
      if(owner!==selected&&!note.groupIds?.includes(selected))return true;
      if(note.movementSource&&!note.text.trim())return false;
      note.source=clone(note.movementSource?movementDestination(note.movementSource)||note.movementSource:componentNoteBounds(note,restored)||note.source);
      delete note.groupId;delete note.groupIds;
      delete note.movementSource;delete note.movementSources;
      const parent=classifyNoteParent(note.source);
      if(parent?.state==='child')note.parent=parent;
      return true;
    });
    synchronizeParentNotes();
    clearHover();chooseGroup(null);remember(before);commit();
  }
  $('dismiss-detection').onpointerdown=event=>event.stopPropagation();
  $('dismiss-detection').onclick=dismissSelection;
  function remapMovementNotes(before,previous) {
    doc.notes=L.remapNotes(before.notes,before.layout,doc.layout);
    for(const n of doc.notes){if(n.groupIds){const bounds=componentNoteBounds(n);if(bounds)n.source=clone(bounds);}if(n.movementSource){
      const old=previous.find(m=>m.groupId&&equalRect(m.source,n.movementSource)),groupId=n.groupId||old?.groupId;
      const movement=groupId&&doc.layout.movements.find(m=>m.groupId===groupId);
      if(movement){n.groupId=groupId;n.movementSource=clone(movement.source);n.source=clone(movement.destination);}
      else{const to=movementDestination(n.movementSource);if(to)n.source=clone(to);}
    }}
  }
  function synchronizeMovementNotes(pending=[]) {
    // Desktop REG-110: a move occupies its place in notes immediately, even
    // without text. Returning home removes only the empty movement note.
    const active=rawMovements().filter(m=>!equalRect(m.source,m.destination));
    doc.notes=doc.notes.filter(n=>!n.movementSource||n.text.trim()||active.some(m=>equalRect(m.source,n.movementSource)));
    for(const marker of movementMarkers())if(!marker.noteId){
      if(doc.notes.length>=1000)continue;
      // Pointer previews rebuild from the drag snapshot. Reuse the first
      // preview's identity so release, editing and undo keep the same note.
      const old=pending.find(n=>n.movementSource&&equalRect(n.movementSource,marker.source));
      doc.notes.push({id:old?.id||uid(),source:clone(marker.destination),text:'',movementSource:clone(marker.source),...(marker.groupId?{groupId:marker.groupId}:{}),...(marker.sources?{movementSources:clone(marker.sources)}:{})});
    }
    synchronizeParentNotes();
  }
  function applyTransform(destination,before=snapshot(doc)) {
    const ids=selectionIds(before.layout),original=selectionBounds(before.layout);if(!original)return;
    const pending=doc.notes;
    doc.layout={...before.layout};
    if(ids.length===1)L.transform(doc.layout,ids[0],destination);
    else {
      const width=clamp(destination.x2-destination.x1,1,doc.layout.width),height=clamp(destination.y2-destination.y1,1,doc.layout.height),x=clamp(destination.x1,0,doc.layout.width-width),y=clamp(destination.y1,0,doc.layout.height-height),sx=width/(original.x2-original.x1),sy=height/(original.y2-original.y1);
      for(const id of ids){const b=L.bounds(before.layout,id);L.transform(doc.layout,id,{x1:x+(b.x1-original.x1)*sx,y1:y+(b.y1-original.y1)*sy,x2:x+(b.x2-original.x1)*sx,y2:y+(b.y2-original.y1)*sy});}
    }
    const previous=rawMovements({layout:before.layout});
    remapMovementNotes(before,previous);synchronizeMovementNotes(pending);
  }
  function restoreMembers(members,previous) {
    // Restore each surviving source slice exactly. Fitting the remaining
    // bounds into the parent's former frame would stretch or move its pixels.
    const pieces=doc.layout.pieces.map(piece=>members.has(piece.id)?{...piece,to:{...piece.source}}:piece);
    doc.layout={...doc.layout,pieces,movements:clone(previous)};
    for(const movement of doc.layout.movements){const group=doc.layout.groups.find(g=>g.id===movement.groupId),included=group?group.pieces.every(id=>members.has(id)):doc.layout.pieces.filter(p=>Math.min(p.source.x2,movement.source.x2)>Math.max(p.source.x1,movement.source.x1)&&Math.min(p.source.y2,movement.source.y2)>Math.max(p.source.y1,movement.source.y1)).every(p=>members.has(p.id));if(included)movement.destination=clone(movement.source);}
  }
  function resetComponent(all=false) {
    if(!doc?.layout||!all&&!selected)return;
    const before=snapshot(doc),previous=rawMovements(before);
    const ids=selectionIds(doc.layout),members=new Set(all?doc.layout.pieces.map(p=>p.id):doc.layout.groups.filter(g=>ids.includes(g.id)).flatMap(g=>g.pieces));
    restoreMembers(members,previous);remapMovementNotes(before,previous);synchronizeMovementNotes();
    if(changedSince(before,doc)){remember(before);commit();}else refresh();
  }
  function deleteNote(id) {
    const marker=movementMarkers().find(m=>m.id===id);
    const note=doc?.notes.find(n=>n.id===id)||(marker?{id,text:'',movementSource:marker.source}:null);if(!note)return;
    const before=snapshot(doc);
    if(note.movementSource&&doc.layout) {
      const previous=rawMovements(),target=previous.find(m=>equalRect(m.source,note.movementSource))||
        previous.filter(m=>coversRect(m.source,note.movementSource)).sort((a,b)=>areaOf(a.source)-areaOf(b.source))[0];
      if(target) {
        const group=doc.layout.groups.find(g=>g.id===target.groupId);
        const members=new Set(group?group.pieces:doc.layout.pieces.filter(p=>coversRect(target.source,p.source)).map(p=>p.id));
        restoreMembers(members,previous);remapMovementNotes(before,previous);
        for(const n of doc.notes)if(n.movementSource&&n.text.trim()&&equalRect(n.movementSource,movementDestination(n.movementSource))) {
          delete n.movementSource;delete n.movementSources;
        }
        chooseGroup(null);
      }
    }
    if(note.embeddedImageId){
      doc.embeddedImages=doc.embeddedImages.filter(image=>image.id!==note.embeddedImageId);
      selectedEmbed=null;
    }
    doc.notes=doc.notes.filter(n=>n.id!==id);
    synchronizeMovementNotes();selectedNote=null;remember(before);commit();
  }
  function cancelDrag() {const d=drag;drag=null;if(d?.before){doc.layout=d.before.layout;doc.notes=d.before.notes;}if(d&&stage.hasPointerCapture(d.pointerId))stage.releasePointerCapture(d.pointerId);clearHover();render();renderGeometry();}
  function resizeHandles(b) {const x=(b.x1+b.x2)/2,y=(b.y1+b.y2)/2;return {nw:{x:b.x1,y:b.y1},n:{x,y:b.y1},ne:{x:b.x2,y:b.y1},e:{x:b.x2,y},se:{x:b.x2,y:b.y2},s:{x,y:b.y2},sw:{x:b.x1,y:b.y2},w:{x:b.x1,y}};}
  function resizeDestination(d,p,keepRatio) {
    const b=d.original,h=d.handle,w=b.x2-b.x1,height=b.y2-b.y1;
    const x=h.includes('w')?-1:h.includes('e')?1:0, y=h.includes('n')?-1:h.includes('s')?1:0;
    const anchorX=x<0?b.x2:x>0?b.x1:(b.x1+b.x2)/2,anchorY=y<0?b.y2:y>0?b.y1:(b.y1+b.y2)/2;
    const maxWidth=x<0?anchorX:x>0?session.width-anchorX:2*Math.min(anchorX,session.width-anchorX);
    const maxHeight=y<0?anchorY:y>0?session.height-anchorY:2*Math.min(anchorY,session.height-anchorY);
    let width=w+x*(p.x-d.start.x),nextHeight=height+y*(p.y-d.start.y);
    if(keepRatio){
      const sx=width/w,sy=nextHeight/height,maxScale=Math.min(maxWidth/w,maxHeight/height);
      const scale=clamp(Math.abs(sx-1)>=Math.abs(sy-1)?sx:sy,Math.min(maxScale,Math.max(1/w,1/height)),maxScale);
      width=w*scale;nextHeight=height*scale;
    }else{
      if(x)width=clamp(width,Math.min(1,maxWidth),maxWidth);
      if(y)nextHeight=clamp(nextHeight,Math.min(1,maxHeight),maxHeight);
    }
    return {
      x1:Math.max(0,anchorX-width*(1-x)/2),x2:Math.min(session.width,anchorX+width*(1+x)/2),
      y1:Math.max(0,anchorY-nextHeight*(1-y)/2),y2:Math.min(session.height,anchorY+nextHeight*(1+y)/2)
    };
  }
  function ordinaryNoteAt(p) {if(!annotationsVisible||!doc)return null;return [...doc.notes].reverse().find(n=>{if(n.source===null||n.movementSource||n.embeddedImageId)return false;const r=noteRect(n);return r.x1===r.x2?Math.hypot((p.x-r.x1)*zoom,(p.y-r.y1)*zoom)<10:contains(r,p);})||null;}
  function startNoteDrag(note,p,event,handle=null,fromPin=false) {selected=null;selectedGroups.clear();selectedNote=note.id;drag={type:handle?'note-resize':'note-move',noteId:note.id,handle,fromPin,start:p,current:p,original:clone(noteRect(note)),before:snapshot(doc),pointerId:event.pointerId};event.preventDefault();stage.setPointerCapture(event.pointerId);refresh();}
  function applyNoteDrag(d,p,keepRatio=false) {
    const index=d.before.notes.findIndex(n=>n.id===d.noteId);if(index<0)return;
    const note=clone(d.before.notes[index]),r=d.original;
    doc.notes[index]=note;
    if(d.type==='note-resize'){const to=resizeDestination(d,p,keepRatio),x1=clamp(Math.round(to.x1),0,session.width-1),y1=clamp(Math.round(to.y1),0,session.height-1);note.source={x1,y1,x2:clamp(Math.round(to.x2),x1+1,session.width),y2:clamp(Math.round(to.y2),y1+1,session.height)};}
    else if(r.x1===r.x2){const x=clamp(Math.round(r.x1+p.x-d.start.x),0,session.width-1),y=clamp(Math.round(r.y1+p.y-d.start.y),0,session.height-1);note.source={x1:x,y1:y,x2:x,y2:y};}
    else{const width=r.x2-r.x1,height=r.y2-r.y1,x=clamp(r.x1+Math.round(p.x-d.start.x),0,session.width-width),y=clamp(r.y1+Math.round(p.y-d.start.y),0,session.height-height);note.source={x1:x,y1:y,x2:x+width,y2:y+height};}
    if(!equalRect(note.source,r)){delete note.groupId;delete note.groupIds;if(note.recognizedText?.text)delete note.recognizedText;}
  }
  const viewport=$('viewport');
  function startPan(event) {if(pan||drag||!session||busy)return;event.preventDefault();if(spaceDown)spaceUsed=true;pan={pointerId:event.pointerId,x:event.clientX,y:event.clientY,panX,panY};clearHover();renderOverlay();fitMode=false;viewport.setPointerCapture(event.pointerId);stage.style.cursor='grabbing';viewport.style.cursor='grabbing';}
  viewport.addEventListener('pointerdown',event=>{if(event.button===1||event.button===0&&(spaceDown||mode==='pan'||event.target===viewport))startPan(event);});
  viewport.addEventListener('pointermove',event=>{if(!pan||pan.pointerId!==event.pointerId)return;panX=pan.panX+event.clientX-pan.x;panY=pan.panY+event.clientY-pan.y;resizeStage();});
  function finishPan(event) {if(!pan||event&&event.pointerId!==pan.pointerId)return;const pointerId=pan.pointerId;pan=null;if(viewport.hasPointerCapture(pointerId))viewport.releasePointerCapture(pointerId);viewport.style.cursor='';stage.style.cursor=spaceDown||mode==='pan'?'grab':mode==='select'?'default':'crosshair';}
  viewport.addEventListener('pointerup',finishPan);viewport.addEventListener('pointercancel',finishPan);viewport.addEventListener('lostpointercapture',finishPan);
  function zoomWithWheel(event) {
    const unit=event.deltaMode,delta=event.deltaY*(unit===1?16:unit===2?viewport.clientHeight:1);
    if(delta)setZoom(zoom*Math.exp(-delta*.002),event);
  }
  viewport.addEventListener('wheel',event=>{if(!session||event.target.closest('#stage'))return;event.preventDefault();if(!drag&&!pan)zoomWithWheel(event);},{passive:false});
  viewport.addEventListener('contextmenu',event=>{if(session){event.preventDefault();cancelDrag();finishPan();selectedNote=null;hover=null;hoveredMovement=null;refresh();}});
  function previewEmbeddedDrag(drag, event) {
    const dx = (event.clientX - drag.clientX) / zoom, dy = (event.clientY - drag.clientY) / zoom;
    let next;
    if (drag.handle === 'rotate') {
      next = {...drag.image,rotation:E.dragRotation(drag.image,drag.point,{x:drag.point.x+dx,y:drag.point.y+dy},event.shiftKey)};
    } else {
      const rect = drag.handle ? E.resize(drag.image, drag.handle, dx, dy, session, event.shiftKey) :
        E.move(drag.image.rect, dx, dy, session);
      next = {...drag.image,rect};
    }
    return E.visiblePlacement(next,session) ? next : drag.image;
  }
  function startEmbeddedDrag(image, handle, event) {
    selectNote(doc.notes.find(note=>note.embeddedImageId===image.id)?.id);clearHover();
    const bounds = stage.getBoundingClientRect();
    const point = {x:(event.clientX-bounds.left)/zoom,y:(event.clientY-bounds.top)/zoom};
    drag={image,handle,layer:image,point,clientX:event.clientX,clientY:event.clientY,pointerId:event.pointerId};
    stage.setPointerCapture(event.pointerId);
    refresh();
  }
  stage.addEventListener('pointerdown',event=>{
    if(!session||event.button!==0||busy)return;
    if(spaceDown||mode==='pan'){startPan(event);return;}
    if(session.kind==='video'&&!video.paused){video.pause();updateTime();notify('已暂停，再点一下或框选即可批注');return;}
    try{ensureDoc();}catch(error){notify(error.message);return;}
    stage.focus({preventScroll:true});const p=point(event);event.preventDefault();
    const embedHandle=event.target.dataset.embedHandle;
    if(mode==='select'&&embedHandle&&selectedEmbed){
      const image=doc.embeddedImages?.find(image=>image.id===selectedEmbed);
      if(image){startEmbeddedDrag(image,embedHandle,event);return;}
    }
    selectedEmbed=null;
    const badgeId=event.target.closest('[data-note]')?.dataset.note;
    if(badgeId){const n=doc.notes.find(n=>n.id===badgeId);if(mode==='select'&&n&&!n.movementSource&&n.source&&n.source.x1===n.source.x2)startNoteDrag(n,p,event,null,true);return;}
    const multi=event.ctrlKey||event.metaKey,adjusted=mode==='select'&&doc.notes.find(n=>n.id===selectedNote&&!n.movementSource&&!n.embeddedImageId&&n.source),noteBounds=adjusted&&noteRect(adjusted);
    const noteHandle=noteBounds&&noteBounds.x2>noteBounds.x1?(event.target.dataset.noteHandle||Object.entries(resizeHandles(noteBounds)).find(([,q])=>Math.hypot((p.x-q.x)*zoom,(p.y-q.y)*zoom)<10)?.[0]):null;
    if(noteHandle&&!multi){startNoteDrag(adjusted,p,event,noteHandle);return;}
    const b=selected&&doc.layout?selectionBounds():null,handle=b&&mode==='select'?(event.target.dataset.handle||Object.entries(resizeHandles(b)).find(([,q])=>Math.hypot((p.x-q.x)*zoom,(p.y-q.y)*zoom)<10)?.[0]):null;
    if(mode==='select'&&explodeEnabled&&multi&&doc.layout){chooseGroup(candidateAt(p)?.id||null,true);refresh();return;}
    const movement=!handle&&hitMovement(p);if(movement){editMovement(movement);return;}
    const insideSelection=explodeEnabled&&b&&contains(b,p);
    if(mode==='select'&&!handle&&!insideSelection){
      const note=ordinaryNoteAt(p), bounds=note&&noteRect(note);
      const hitsOutline=bounds&&Math.min(p.x-bounds.x1,bounds.x2-p.x,p.y-bounds.y1,bounds.y2-p.y)*zoom<=4;
      const image=!multi&&!hitsOutline&&doc.embeddedImages?.findLast(image=>E.contains(image,p));
      if(image){startEmbeddedDrag(image,null,event);return;}
      if(note){startNoteDrag(note,p,event);return;}
    }
    if(mode==='select'&&explodeEnabled&&doc.layout){
      const picked=candidateAt(p)?.id||null;
      if(!handle&&!insideSelection)chooseGroup(picked);
      const area=selectionBounds();drag=area?{type:handle?'resize':'move',handle,start:p,original:clone(area),before:snapshot(doc),current:p,clickSelection:picked}:null;selectedNote=null;renderGeometry();
    }else if(mode==='select'){selectedNote=null;drag=null;}
    else drag={type:'draw',start:p,current:p,clientX:event.clientX,clientY:event.clientY,distance:0,candidate:mode==='smart'?candidateAt(p)?.bounds:null};
    if(drag){drag.pointerId=event.pointerId;stage.setPointerCapture(event.pointerId);}renderOverlay();
  });
  stage.addEventListener('pointermove',event=>{
    if(!session||pan||drag&&drag.pointerId!==event.pointerId)return;
    const p=point(event);$('coords').textContent=`${Math.round(p.x)}, ${Math.round(p.y)} px`;
    if(drag?.image){drag.layer=previewEmbeddedDrag(drag,event);render();return;}
    if(!drag){
      const previous=hover,previousMovement=hoveredMovement,index=hoverIndex,count=hoverCount;
      hoveredMovement=hitMovement(p)?.id||null;
      stage.style.cursor=spaceDown||mode==='pan'?'grab':hoveredMovement?'pointer':mode==='select'&&ordinaryNoteAt(p)?'move':mode==='select'?'default':'crosshair';
      hover=!hoveredMovement&&(mode==='smart'||mode==='select'&&explodeEnabled&&doc?.layout)?candidateAt(p)?.bounds||null:null;
      if(previousMovement!==hoveredMovement||index!==hoverIndex||count!==hoverCount||
         (previous!==hover&&!equalRect(previous,hover)))renderOverlay();
      return;
    }
    drag.current=p;
    try{
      if(drag.type==='move'){
        const a=drag.original,dx=p.x-drag.start.x,dy=p.y-drag.start.y;
        applyTransform({x1:a.x1+dx,y1:a.y1+dy,x2:a.x2+dx,y2:a.y2+dy},drag.before);
      }else if(drag.type==='resize')applyTransform(resizeDestination(drag,p,$('lock-ratio').checked||event.shiftKey),drag.before);
      else if(drag.type==='draw')drag.distance=Math.hypot(event.clientX-drag.clientX,event.clientY-drag.clientY);
      else applyNoteDrag(drag,p,event.shiftKey);
    }catch(error){cancelDrag();notify(error.message);return;}
    if(drag.type==='move'||drag.type==='resize'){render();renderGeometry();}
    else renderOverlay();
  });
  stage.addEventListener('pointerup',event=>{
    if(drag?.pointerId!==event.pointerId)return;
    const d=drag;drag=null;
    if(stage.hasPointerCapture(event.pointerId))stage.releasePointerCapture(event.pointerId);
    if(d.image){
      const layer=previewEmbeddedDrag(d,event);
      if(!same(layer.rect,d.image.rect)||(layer.rotation??0)!==(d.image.rotation??0)){
        const before=snapshot(doc);
        doc.embeddedImages=doc.embeddedImages.map(image=>image===d.image?layer:image);
        synchronizeEmbeddedNotes(doc);
        remember(before);commit();
      }else refresh();
      return;
    }
    if(d.before){
      const distance=Math.hypot(d.current.x-d.start.x,d.current.y-d.start.y)*zoom;
      const click=d.type!=='resize'&&distance<3;
      if(d.fromPin)suppressPinClickUntil=Date.now()+100;
      if(click){
        doc.layout=d.before.layout;doc.notes=d.before.notes;
        if(d.type==='move')chooseGroup(d.clickSelection);
        refresh();if(d.fromPin)editNote(null,d.noteId);
      }else if(changedSince(d.before,doc)){remember(d.before);commit();}else refresh();
      return;
    }
    const area=Object.fromEntries(Object.entries(rect(d.start,point(event))).map(([k,v])=>[k,Math.round(v)]));
    const distance=Math.hypot(event.clientX-d.clientX,event.clientY-d.clientY);
    if(mode==='crop'){if(area.x2>area.x1&&area.y2>area.y1)run(()=>cropCanvas(area));else renderOverlay();return;}
    if(cuttingComponent(distance)){
      if(area.x2-area.x1<2||area.y2-area.y1<2){renderOverlay();return;}
      try{
        const before=snapshot(doc),layout={...doc.layout},groupId=L.addRegion(layout,area);
        if(!groupId){renderOverlay();notify('这个范围里没有可移动的像素');return;}
        doc.layout=layout;
        chooseGroup(groupId);remember(before);changed();changeMode('select');refresh();
      }catch(error){render();notify(error.message);}
      return;
    }
    if(mode==='point'){const x=clamp(Math.round(d.start.x),0,session.width-1),y=clamp(Math.round(d.start.y),0,session.height-1);editNote({x1:x,y1:y,x2:x,y2:y});}
    else if(mode==='smart'&&distance<boxDragThreshold){if(d.candidate)editNote(d.candidate);else notify('这里没有检测到选块，可以拖动框选或切换到点批注');}
    else if(distance>=boxDragThreshold&&area.x2>area.x1&&area.y2>area.y1)editNote(area);
    renderOverlay();
  });
  stage.addEventListener('pointercancel',event=>{if(drag?.pointerId===event.pointerId)cancelDrag();});
  stage.addEventListener('lostpointercapture',event=>{if(drag?.pointerId===event.pointerId)cancelDrag();});
  stage.addEventListener('pointerleave',()=>{if(!drag){clearHover();renderOverlay();}});
  stage.addEventListener('wheel',event=>{
    if(!session)return;event.preventDefault();if(drag||pan||!event.deltaY)return;
    const p=point(event),bounds=mode==='select'&&selectionBounds();
    if(bounds&&contains(bounds,p)&&!event.ctrlKey&&!event.metaKey&&!event.shiftKey&&!event.altKey){
      const before=snapshot(doc),factor=clamp(Math.exp(-event.deltaY*.0015),.2,5),width=bounds.x2-bounds.x1,height=bounds.y2-bounds.y1,scale=clamp(factor,Math.max(1/width,1/height),Math.min(session.width/width,session.height/height)),cx=(bounds.x1+bounds.x2)/2,cy=(bounds.y1+bounds.y2)/2,key=doc.id+':'+selectionIds().join(',');
      try{applyTransform({x1:cx-width*scale/2,y1:cy-height*scale/2,x2:cx+width*scale/2,y2:cy+height*scale/2},before);if(changedSince(before,doc)){const now=Date.now();if(!componentWheel||componentWheel.key!==key||now-componentWheel.at>250)remember(before);componentWheel={key,at:now};commit();}}
      catch(error){doc.layout=before.layout;doc.notes=before.notes;notify(error.message);refresh();}return;
    }
    if((mode==='smart'||mode==='select'&&explodeEnabled&&doc?.layout)&&!event.ctrlKey&&!event.metaKey&&!event.altKey){hover=candidateAt(p,-Math.sign(event.deltaY))?.bounds||null;renderOverlay();}
    else zoomWithWheel(event);
  },{passive:false});
  $('pins').onclick=event=>{if(Date.now()<suppressPinClickUntil)return;const id=event.target.closest('[data-note]')?.dataset.note;if(!id)return;selectedNote=id;refresh();editEntry(id);};
  function setRecognizedText(id,value) {
    const note=doc?.notes.find(note=>note.id===id);if(!note?.recognizedText||note.source===null)return;
    remember();const source=note.movementSource||note.source;
    for(const other of doc.notes)if(other.id===id||note.movementSource&&other.movementSource&&equalRect(other.movementSource,source))other.recognizedText=clone(value);
    commit();
  }
  function editRecognizedText(id) {
    const note=doc?.notes.find(note=>note.id===id);if(!note?.recognizedText?.text)return;
    recognizedNoteId=id;$('recognized-text').value=note.recognizedText.text;$('recognized-text').setCustomValidity('');$('recognized-dialog').showModal();$('recognized-text').focus();
  }
  $('recognized-save').onclick=()=>{
    const note=doc?.notes.find(note=>note.id===recognizedNoteId),text=$('recognized-text').value.trim();
    if(!text){$('recognized-text').setCustomValidity('请填写截图中的文字，或取消后删除识别结果');$('recognized-text').reportValidity();return;}
    if(!note?.recognizedText||text.length>500)return;
    const value={...note.recognizedText,text,edited:true};delete value.confidence;
    setRecognizedText(note.id,value);$('recognized-dialog').close();
  };
  $('recognized-text').oninput=()=>$('recognized-text').setCustomValidity('');
  $('recognized-dialog').addEventListener('keydown',event=>{if((event.ctrlKey||event.metaKey)&&event.key==='Enter'){event.preventDefault();$('recognized-save').click();}});
  $('notes').onclick=event=>{const parentChild=event.target.closest('[data-parent-child]')?.dataset.parentChild,parentAlone=event.target.closest('[data-parent-alone]')?.dataset.parentAlone;if(parentChild||parentAlone){resolveParent(parentChild||parentAlone,!!parentChild);return;}const deleteRecognized=event.target.closest('[data-delete-recognized]')?.dataset.deleteRecognized,editRecognized=event.target.closest('[data-edit-recognized]')?.dataset.editRecognized;if(deleteRecognized){setRecognizedText(deleteRecognized,{text:'',edited:true});return;}if(editRecognized){editRecognizedText(editRecognized);return;}const del=event.target.closest('[data-delete]')?.dataset.delete,edit=event.target.closest('[data-edit]')?.dataset.edit,id=event.target.closest('[data-note]')?.dataset.note;if(del)deleteNote(del);else if(edit)editEntry(edit);else if(id){selectNote(id);refresh();if(noteEntries().find(n=>n.id===id)?.movement)editEntry(id);}};
  $('notes').addEventListener('mouseover',event=>{const hint=event.target.closest('[data-parent-hint]'),text=hint?.querySelector('.note-parent-q');if(text)text.textContent='这个框是指大爆炸移动后的内容吗？';});
  $('notes').addEventListener('mouseout',event=>{const hint=event.target.closest('[data-parent-hint]');if(hint&&!hint.contains(event.relatedTarget)){const text=hint.querySelector('.note-parent-q');if(text)text.textContent='归属待确认';}});
  $('notes').addEventListener('keydown',event=>{if(event.key==='Enter'){const id=event.target.closest('[data-note]')?.dataset.note;if(id){event.preventDefault();editEntry(id);}}});
  document.querySelectorAll('[data-mode]').forEach(button=>button.onclick=()=>changeMode(button.dataset.mode));
  $('global').onclick=()=>editNote(null);
  function endExplosion() {
    if(explosionPreview){explosionPreview.getAnimations({subtree:true}).forEach(animation=>animation.cancel());explosionPreview.remove();explosionPreview=null;}
  }
  function animateExplosion() {
    endExplosion();
    if(matchMedia('(prefers-reduced-motion: reduce)').matches)return;
    // Match the desktop ExplosionWave: a reflection gathers at the upper-right
    // corner, then a soft diagonal ribbon crosses the viewport in 1.54 seconds.
    const layer=document.createElement('div');layer.className='explosion-preview';layer.setAttribute('aria-hidden','true');
    const reflection=document.createElement('div');reflection.className='explosion-reflection';
    const wave=document.createElement('div');wave.className='explosion-wave';
    const w=viewport.clientWidth,h=viewport.clientHeight,radius=clamp(Math.min(w,h)*.095,38,86),cosine=Math.cos(32*Math.PI/180),sine=Math.sin(32*Math.PI/180),travel=w*cosine+h*sine;
    wave.style.width=radius*6+'px';wave.style.height=Math.hypot(w,h)*2+radius*8+'px';
    const transform=position=>'translate('+(w-cosine*position)+'px,'+(sine*position)+'px) translate(-50%,-50%) rotate(-32deg)';
    layer.append(reflection,wave);viewport.appendChild(layer);explosionPreview=layer;
    wave.animate([{transform:transform(-radius*1.8)},{transform:transform(travel+radius*1.8)}],{duration:1540,easing:'cubic-bezier(.52,0,.22,1)',fill:'both'});
    wave.animate([{opacity:0},{opacity:1,offset:.16},{opacity:1,offset:.7},{opacity:0}],{duration:1540,fill:'both'});
    reflection.animate([{opacity:0},{opacity:.7,offset:.09},{opacity:0,offset:.37},{opacity:0}],{duration:1540,fill:'both'});
    setTimeout(()=>{if(explosionPreview===layer)endExplosion();else layer.remove();},1580);
  }
  $('explode').onclick=()=>run(async()=>{
    ensureDoc();
    if(explodeEnabled){endExplosion();explodeEnabled=false;chooseGroup(null);changeMode('smart');refresh();return;}
    if(!doc.layout){const d=doc,candidates=await detect(d);if(d!==doc)return;remember();doc.layout=L.create(session.width,session.height,candidates);changed();}
    explodeEnabled=true;chooseGroup(null);changeMode('select');refresh();animateExplosion();
  });
  $('component-note').onclick=()=>{if(selected&&doc?.layout){const ids=selectionIds();editNote(selectionBounds(),null,ids.length===1?ids[0]:null,null,ids.length>1?ids:null);}};
  $('reset-component').onclick=()=>resetComponent();
  $('reset-all-components').onclick=()=>resetComponent(true);
  function syncAnnotationVisibility() {
    const button=$('toggle-annotations'),label=annotationsVisible?'隐藏批注与位移箭头':'显示批注与位移箭头';
    button.classList.toggle('active',annotationsVisible);
    button.setAttribute('aria-pressed',String(annotationsVisible));
    button.setAttribute('aria-label',label);button.title=label;
    button.querySelector('use').setAttribute('href',annotationsVisible?'#i-eye':'#i-eye-off');
  }
  $('toggle-annotations').onclick=()=>{annotationsVisible=!annotationsVisible;syncAnnotationVisibility();hoveredMovement=null;renderOverlay();};
  syncAnnotationVisibility();
  $('apply-geometry').onclick=()=>{if(!selected||!doc?.layout)return;const inputs=['gx','gy','gw','gh'].map(id=>$(id).value),values=inputs.map(Number);if(inputs.some(value=>String(value).trim()==='')||values.some(v=>!Number.isFinite(v))||values[2]<=0||values[3]<=0){notify('请输入有效的位置和尺寸');return;}const before=snapshot(doc);try{applyTransform({x1:values[0],y1:values[1],x2:values[0]+values[2],y2:values[1]+values[3]},before);if(changedSince(before,doc)){remember(before);commit();return;}}catch(error){doc.layout=before.layout;doc.notes=before.notes;notify(error.message);}refresh();};
  for(const [id,other] of [['gw','gh'],['gh','gw']])$(id).onchange=()=>{
    const b=$('lock-ratio').checked&&selectionBounds(),value=$(id).valueAsNumber;
    if(!b||!Number.isFinite(value)||value<=0)return;
    const ratio=(b.x2-b.x1)/(b.y2-b.y1),linked=value*(id==='gw'?1/ratio:ratio);
    if(Number.isFinite(linked))$(other).value=Math.max(1,Math.round(linked));
  };
  function syncCanvasDimensions() {
    session.width=doc.image.naturalWidth;
    session.height=doc.image.naturalHeight;
    sizeCanvas();
    delete doc.thumb;delete doc.candidates;
    detections.delete(doc);pageStripSignature=null;
    viewportFit();detect(doc);
  }
  async function cropCanvas(area) {
    const target=doc,width=area.x2-area.x1,height=area.y2-area.y1;
    const cropped=makeCanvas(width,height),ctx=cropped.getContext('2d');
    let source=target.image;
    if(target.layout){
      source=makeCanvas(session.width,session.height);
      L.paint(source.getContext('2d'),target.image,target.layout);
    }
    ctx.drawImage(source,area.x1,area.y1,width,height,0,0,width,height);
    const data=cropped.toDataURL('image/png'),image=await decode(data);
    if(target!==doc)return;
    const layers=target.embeddedImages?.flatMap(layer=>E.cropImage(layer,area));
    if(layers?.length)E.checkBudget(layers,data.length);
    const notes=target.notes.flatMap(note=>{
      if(note.embeddedImageId||!note.source)return [note];
      if(note.movementSource&&!note.text.trim())return [];
      const box=noteRect(note,target),point=box.x1===box.x2;
      if(point&&(box.x1<area.x1||box.x1>=area.x2||box.y1<area.y1||box.y1>=area.y2))return [];
      const source={x1:Math.max(box.x1,area.x1)-area.x1,y1:Math.max(box.y1,area.y1)-area.y1,
        x2:Math.min(box.x2,area.x2)-area.x1,y2:Math.min(box.y2,area.y2)-area.y1};
      if(!point&&(source.x2<=source.x1||source.y2<=source.y1))return [];
      return [{id:note.id,source,text:note.text,...(note.recognizedText?{recognizedText:note.recognizedText}:{})}];
    });
    remember();
    Object.assign(target,{image,data,notes,layout:null,embeddedImages:layers});
    synchronizeEmbeddedNotes(target);
    chooseGroup(null);changeMode('select');syncCanvasDimensions();commit();
  }
  function travelHistory(which) {
    if(!doc)return;
    if(drag)cancelDrag();
    const hadLayout=!!doc.layout,h=history(),from=h[which],to=h[which==='undo'?'redo':'undo'];
    if(!from.length)return;
    to.push(snapshot(doc));
    const data=from.pop(),changedImage=doc.image!==data.image;
    Object.assign(doc,data);
    if(changedImage)syncCanvasDimensions();
    else if(hadLayout&&!doc.layout)detect(doc);
    if(!hadLayout&&doc.layout)explodeEnabled=true;
    selected=null;selectedNote=null;componentWheel=null;
    if(selectedEmbed&&!doc.embeddedImages?.some(image=>image.id===selectedEmbed))selectedEmbed=null;
    changed();refresh();
    // Restore the sidebar and the fitted canvas together, before the next pointer event.
    if(fitMode)viewportFit();
  }
  $('undo').onclick=()=>travelHistory('undo');$('redo').onclick=()=>travelHistory('redo');$('fit').onclick=viewportFit;$('zoom-in').onclick=()=>setZoom(zoom*1.2);$('zoom-out').onclick=()=>setZoom(zoom/1.2);
  const imageExtension=data=>({'image/png':'png','image/jpeg':'jpg','image/webp':'webp','image/gif':'gif','image/bmp':'bmp'}[I.dataBytes(data).mimeType]);
  function outputStem(agent=false){const filename=agent&&agentOptions.outputFileName?agentOptions.outputFileName:baseName()+'-feedback.json';return filename.replace(/\.[^.]+$/,'');}
  function feedbackDocument(d,mode='file',includePreview=false,agent=false) {
    let data=d.data;
    const stem=isSet()?'page-'+(pageIndexOf(d.id)+1)+'-'+d.id:session.kind==='video'?'frame-'+d.id:outputStem(agent);
    const width=d.image.naturalWidth,height=d.image.naturalHeight;
    return {id:d.id,timestampUs:d.timestampUs,...(d.capture?{capture:clone(d.capture)}:{}),width,height,image:data,imageFile:stem+'.'+imageExtension(data),previewFile:includePreview?stem+'.annotated.png':undefined,devicePixelRatio:d.devicePixelRatio??null,includeRecognizedText:$('include-recognized-text').checked,movements:rawMovements(d),notes:d.notes.map(n=>{
      const image=noteImage(n,d);
      if(image) {
        const {sourcePath,...metadata}=E.feedback(image,{width,height});
        return {source:E.annotationRect(image,{width,height}),text:n.text,embeddedImage:metadata};
      }
      return {source:clone(n.movementSource?n.source:componentNoteBounds(n,d)||n.source),text:n.text,...(n.movementSource?{movementSource:clone(n.movementSource)}:{}),...(n.parent?{parent:clone(n.parent)}:{}),...(Object.hasOwn(n,'recognizedText')?{recognizedText:clone(n.recognizedText)}:{})};
    })};
  }
  function fileImageMode() {return $('embed-image').checked?'embedded':'file';}
  function exportDoc(d,mode='embedded',exportedAt,agent=false,preview=false) {if(typeof mode==='boolean')mode=mode?'embedded':'none';return F.exportImage(feedbackDocument(d,mode,preview,agent),mode);}
  function exportSetFeedback(mode,exportedAt,agent=false,includePreview=false) {
    const annotated=session.pages.filter(page=>hasContent(page)),groupNotes=session.groupNotes.filter(note=>note.text.trim());
    return F.exportSet({
      name:session.name,
      pageIndex:session.pages.map(page=>({id:page.id,name:pageDisplayName(page),width:page.image.naturalWidth,height:page.image.naturalHeight})),
      pages:annotated.map(page=>({id:page.id,name:pageDisplayName(page),width:page.image.naturalWidth,height:page.image.naturalHeight,feedback:exportDoc(page,mode,exportedAt,agent,includePreview&&!!page.embeddedImages?.length)})),
      groupNotes
    },exportedAt);
  }
  function feedback(mode=fileImageMode(),includePreview=false,agent=false) {
    if(typeof mode==='boolean')mode=mode?'embedded':'none';
    if(!session)throw new Error('请先打开素材');
    requireValidFeedbackNotes();
    // Reuse the submitted snapshot until the document changes.
    if(!feedbackStamp||feedbackStamp.session!==session)feedbackStamp={session,exportedAt:new Date().toISOString()};
    if(isSet())return exportSetFeedback(mode,feedbackStamp.exportedAt,agent,includePreview);
    if(feedbackStamp.snapshot){const value=clone(feedbackStamp.snapshot),d=feedbackDocument(session.document,mode,includePreview,agent);value.image=I.descriptor(d.image,mode,d.imageFile,{devicePixelRatio:d.devicePixelRatio,preview:d.previewFile});if(!$('include-recognized-text').checked)for(const object of F.flattenObjects(value.objects)){delete object.recognizedText;delete object.ocrtext;}return value;}
    const value=session.kind==='image'?F.exportImage(feedbackDocument(session.document,mode,includePreview,agent),mode):F.exportVideo({source:session.video.source,durationMs:session.video.durationMs,capture:session.capture,frames:session.frames.map(d=>feedbackDocument(d,mode,includePreview,agent))},mode,feedbackStamp.exportedAt);
    return feedbackStamp.metadata?{...value,...feedbackStamp.metadata}:value;
  }
  function download(name,blob) {const url=URL.createObjectURL(blob),a=document.createElement('a');a.href=url;a.download=name;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),30000);}
  function jsonBlob(data) {return new Blob([JSON.stringify(data,null,2)],{type:'application/json'});}
  const baseName = () => (session?.name||'EditHere').replace(/\.[^.]+$/,'').replace(/[\\/:*?"<>|\u0000-\u001f]/g,'-');
  const saveModes={file:{label:'复制 JSON 与图片',icon:'#i-download'},content:{label:'复制 JSON 内容',icon:'#i-json-copy-text'},project:{label:'保存项目',icon:'#i-save'},view:{label:'查看 JSON 文件',icon:'#i-json'}};
  const preference=(key,fallback)=>{try{return localStorage.getItem('edithere.'+key)??fallback;}catch{return fallback;}};
  const rememberPreference=(key,value)=>{try{localStorage.setItem('edithere.'+key,value);}catch{/* This view still remembers its selection when host storage is unavailable. */}};
  let saveMode=preference('saveMode','file');if(!saveModes[saveMode])saveMode='file';
  // Migrate the old file-mode selection without reusing the old preview option.
  $('embed-image').checked=preference('embedImage',String(preference('imageMode','file')==='embedded'))==='true';
  let copyTextImage=preference('copyTextImage','none');if(!['embedded','none'].includes(copyTextImage))copyTextImage='none';
  $('include-recognized-text').checked=preference('includeRecognizedText','true')!=='false';
  function chooseSaveMode(mode) {
    saveMode=mode;rememberPreference('saveMode',mode);
    $('save-json').querySelector('use').setAttribute('href',saveModes[mode].icon);
    $('save-json').title=saveModes[mode].label+' (Ctrl / ⌘ + S)';$('save-json').setAttribute('aria-label',saveModes[mode].label);
    document.body.dataset.saveMode=mode;
    $('copy-content-options-toggle').hidden=mode!=='content';
    if(mode==='content')$('save-json').title=copyTextHint()+' (Ctrl / ⌘ + S)';
    for(const option of $('save-options').querySelectorAll('[data-save-mode]'))option.setAttribute('aria-checked',String(option.dataset.saveMode===mode));
    window.dispatchEvent(new Event('edithere:layout'));
  }
  function closeSaveOptions(focus=false) {$('save-options').hidden=true;$('save-options-toggle').setAttribute('aria-expanded','false');if(focus)$('save-options-toggle').focus();}
  function refreshExport() {
    const mode=fileImageMode(),includeRecognizedText=$('include-recognized-text').checked;
    const includePreview=isSet()?session.pages.some(page=>page.embeddedImages?.length):!!session.document?.embeddedImages?.length;
    // Reuse one snapshot and its serialized JSON across file and clipboard delivery.
    if(!exportCache||exportCache.session!==session||exportCache.mode!==mode||exportCache.includePreview!==includePreview||exportCache.includeRecognizedText!==includeRecognizedText){
      exportData=feedback(mode,includePreview);exportText=F.serialize(exportData);
      exportCache={session,mode,includePreview,includeRecognizedText,preview:F.preview(exportData),summary:F.summary(exportData,exportText)};
    }
    $('json-preview').value=exportCache.preview;
    const summary=exportCache.summary,size=bytes=>bytes<1024?bytes+' B':bytes<1024*1024?(bytes/1024).toFixed(1)+' KB':(bytes/1024/1024).toFixed(2)+' MB';
    $('json-summary').textContent=summary.schemaVersion+' · '+(isSet()?summary.annotatedPageCount+' / '+summary.pageCount+' 个页面 · ':'')+summary.annotations+' 条意见 · '+summary.movements+' 次位移 · '+size(summary.bytes)+(summary.imageBytes?'（图片 '+size(summary.imageBytes)+'）':'')+(summary.recognizedTexts?' · '+summary.recognizedTexts+' 处截图文字（仅作为数据）':'');
    $('download-json').textContent='复制 JSON 与图片';
    $('export-hint').textContent=mode==='file'?'下载 ZIP 包含 JSON 与配套原图。复制 JSON 后还需同时交付引用的图片；重新导入时可选择 ZIP，或同时选择 JSON 和配套图片。':mode==='embedded'?'预览已折叠图片编码；文件交付无损保留完整原图；复制 JSON 内容按独立选项处理。':'JSON 仅记录原图尺寸和校验值；AI 需已持有相同原图。恢复编辑时须同时选择原图。';
    if(isSet())$('export-hint').textContent=summary.annotatedPageCount+' 个已批注页面将反馈给 AI；其余页面只保留名称索引。';
  }
  function openExport() {try{closeSaveOptions();refreshExport();if(!$('export-dialog').open)$('export-dialog').showModal();}catch(error){notify(error.message);}}
  function saveJsonFile() {
    refreshExport();const files=new Map([[baseName()+'-feedback.json',exportText]]),frames=exportData.schemaVersion==='image-set-feedback-1'?exportData.pages.map(page=>({value:page.feedback,d:session.pages.find(d=>d.id===page.id)})):exportData.schemaVersion==='video-feedback-1'?exportData.frames.map(frame=>({value:frame.feedback,d:session.frames.find(d=>d.id===frame.id)})):[{value:exportData,d:session.document}];
    for(const{value,d}of frames){if(value.image.mode==='file')files.set(value.image.file,I.dataBytes(d.data).bytes);if(value.image.preview)files.set(value.image.preview,I.dataBytes(annotatedData(d)).bytes);}
    const bundle=files.size>1;download(baseName()+'-feedback.'+(bundle?'zip':'json'),bundle?new Blob(B.zip(files),{type:'application/zip'}):new Blob([exportText],{type:'application/json'}));
    $('export-hint').textContent=bundle?'已发起反馈包下载；请将 ZIP 内的 JSON 和图片一起交给 Agent':'已发起 JSON 文件下载；完成后将文件交给 Agent';notify(bundle?'已发起反馈包下载':'已发起 JSON 文件下载');
  }
  function copyTextHint() {return copyTextImage==='embedded'?'复制 JSON 文本（携带原图信息）':'复制 JSON 文本（默认不携带原图信息）';}
  function updateCopyOptions() {
    for(const id of ['copy-content-options','copy-json-options'])for(const option of $(id).querySelectorAll('[data-copy-image]'))option.setAttribute('aria-checked',String(option.dataset.copyImage===copyTextImage));
    $('copy-json').title=copyTextHint();
    if(saveMode==='content')$('save-json').title=copyTextHint()+' (Ctrl / ⌘ + S)';
  }
  function closeCopyOptions(focus=false) {
    for(const [menuId,toggleId]of [['copy-content-options','copy-content-options-toggle'],['copy-json-options','copy-json-options-toggle']]){
      const visible=!$(menuId).hidden;$(menuId).hidden=true;$(toggleId).setAttribute('aria-expanded','false');if(focus&&visible)$(toggleId).focus();
    }
  }
  function setupCopyOptions(toggleId,menuId) {
    const toggle=$(toggleId),menu=$(menuId);
    toggle.onclick=()=>{
      const open=menu.hidden;closeCopyOptions();closeSaveOptions();menu.hidden=!open;toggle.setAttribute('aria-expanded',String(open));
      if(open){const anchor=toggle.getBoundingClientRect(),box=menu.getBoundingClientRect();menu.style.left=Math.max(10,Math.min(anchor.right-box.width,innerWidth-box.width-10))+'px';menu.style.top=Math.max(10,Math.min(anchor.bottom+6,innerHeight-box.height-10))+'px';menu.querySelector('[data-copy-image="'+copyTextImage+'"]').focus();}
    };
    for(const option of menu.querySelectorAll('[data-copy-image]'))option.onclick=()=>{copyTextImage=option.dataset.copyImage;rememberPreference('copyTextImage',copyTextImage);updateCopyOptions();closeCopyOptions();toggle.focus();};
    menu.onkeydown=event=>{const options=[...menu.querySelectorAll('[data-copy-image]')],at=options.indexOf(document.activeElement);if(event.key==='Escape'){event.preventDefault();closeCopyOptions(true);}else if(['ArrowDown','ArrowUp','Home','End'].includes(event.key)){event.preventDefault();options[event.key==='Home'?0:event.key==='End'?options.length-1:(at+(event.key==='ArrowDown'?1:-1)+options.length)%options.length].focus();}else if(event.key==='Tab')closeCopyOptions();};
  }
  async function copyJson() {
    const complete=F.serialize(feedback(copyTextImage,false));
    try{await navigator.clipboard.writeText(complete);$('export-hint').textContent=copyTextImage==='embedded'?'JSON 文本已复制，包含完整原图':'JSON 文本已复制，默认不携带原图信息；请同时提供相同原图';notify(copyTextImage==='embedded'?'JSON 内容已复制，包含原图':'JSON 内容已复制，不携带原图信息');}
    catch{openExport();$('json-preview').value=complete;$('json-preview').focus();$('json-preview').select();$('export-hint').textContent='剪贴板不可用。请按 Ctrl+C / ⌘C 复制选中的完整 JSON';}
  }
  function copyJsonFiles() {
    // Browsers do not expose a portable file-list clipboard. Download the same
    // companion bundle and report the actual operation instead of claiming copy.
    saveJsonFile();$('export-hint').textContent=fileImageMode()==='file'?'浏览器不支持文件剪贴板，已发起 JSON 与原图反馈包下载':'浏览器不支持文件剪贴板，已发起内嵌原图的 JSON 下载';notify(fileImageMode()==='file'?'已发起 JSON 与图片反馈包下载':'已发起内嵌原图的 JSON 下载');
  }
  async function performSave() {if(!session)return;try{if(saveMode==='project')$('save-project').click();else if(saveMode==='content')await copyJson();else if(saveMode==='view')openExport();else copyJsonFiles();}catch(error){notify(error.message);}}
  chooseSaveMode(saveMode);updateCopyOptions();
  setupCopyOptions('copy-content-options-toggle','copy-content-options');setupCopyOptions('copy-json-options-toggle','copy-json-options');
  $('export-dialog').addEventListener('close',()=>closeCopyOptions());
  // Keep the popup outside the backdrop-filtered header, which otherwise
  // changes the containing block for fixed positioning in narrow panels.
  document.body.append($('save-options'));document.body.append($('copy-content-options'));
  function placeSaveOptions() {
    if($('save-options').hidden)return;
    const anchor=$('save-options-toggle').getBoundingClientRect(),menu=$('save-options').getBoundingClientRect();
    $('save-options').style.left=Math.max(10,Math.min(anchor.right-menu.width,innerWidth-menu.width-10))+'px';
    $('save-options').style.top=anchor.bottom+8+'px';
  }
  $('save-json').onclick=performSave;
  $('save-options-toggle').onclick=()=>{
    closeCopyOptions();const open=$('save-options').hidden;$('save-options').hidden=!open;$('save-options-toggle').setAttribute('aria-expanded',String(open));
    if(open){placeSaveOptions();$('save-options').querySelector('[data-save-mode="'+saveMode+'"]').focus();}
  };
  for(const option of $('save-options').querySelectorAll('[data-save-mode]'))option.onclick=()=>{chooseSaveMode(option.dataset.saveMode);closeSaveOptions();$('save-json').focus();};
  $('save-options').onkeydown=event=>{
    const options=[...$('save-options').querySelectorAll('[role^="menuitem"]')],at=options.indexOf(document.activeElement);
    if(event.key==='Escape'){event.preventDefault();closeSaveOptions(true);}
    else if(['ArrowDown','ArrowUp','Home','End'].includes(event.key)){event.preventDefault();options[event.key==='Home'?0:event.key==='End'?options.length-1:(at+(event.key==='ArrowDown'?1:-1)+options.length)%options.length].focus();}
    else if(event.key==='Tab')closeSaveOptions();
  };
  window.addEventListener('resize',placeSaveOptions);
  document.addEventListener('pointerdown',event=>{if(!event.target.closest('.save-control,#save-options'))closeSaveOptions();if(!event.target.closest('.copy-text-control,.copy-options,#copy-content-options-toggle'))closeCopyOptions();});
  document.addEventListener('keydown',event=>{if(event.key==='Escape'){closeSaveOptions();closeCopyOptions();}});
  $('export').onclick=openExport;
  $('embed-image').onchange=()=>{rememberPreference('embedImage',String($('embed-image').checked));refreshExport();};
  function annotatedPng() {
    const c=annotatedCanvas();
    return new Promise((resolve,reject)=>c.toBlob(blob=>blob?resolve(blob):reject(new Error('无法生成批注图片')),'image/png'));
  }
  function downloadAnnotated(blob) {download(baseName()+(session.kind==='video'?'-'+doc.timestampUs:'')+'-annotations.png',blob);}
  $('preview').onclick=()=>run(async()=>downloadAnnotated(await annotatedPng()));
  $('copy-annotated').onclick=()=>run(async()=>{
    const png=annotatedPng();
    try{
      await navigator.clipboard.write([new ClipboardItem({'image/png':png})]);
      notify('带批注图片已复制');
    }catch{
      downloadAnnotated(await png);
      notify('图片剪贴板不可用，已发起批注 PNG 下载');
    }
  });
  $('include-recognized-text').onchange=()=>{rememberPreference('includeRecognizedText',String($('include-recognized-text').checked));refreshExport();};
  $('download-json').onclick=()=>{chooseSaveMode('file');performSave();};
  $('copy-json').onclick=()=>{chooseSaveMode('content');performSave();};
  function serializedDoc(d) {return {id:d.id,timestampUs:d.timestampUs,image:d.data,notes:clone(d.notes),layout:clone(d.layout),...(d.capture?{capture:clone(d.capture)}:{}),...(d.name?{name:d.name}:{}),...(d.embeddedImages?.length?{embeddedImages:d.embeddedImages.map(({bitmap,rotation,...layer})=>({...layer,rotation:E.normalizeRotation(rotation)||undefined}))}:{})};}
  function project() {const base={schemaVersion:'edithere-web-project-1',tool:'EditHere Web',savedAt:new Date().toISOString(),kind:session.kind,name:session.name,width:session.width,height:session.height};if(session.kind==='set')return {...base,activeId:doc.id,pages:session.pages.map(page=>({...serializedDoc(page),width:page.image.naturalWidth,height:page.image.naturalHeight})),groupNotes:clone(session.groupNotes)};return {...base,...(session.kind==='image'?{document:serializedDoc(session.document)}:{video:clone(session.video),signature:clone(session.signature),...(session.capture?{capture:clone(session.capture)}:{}),frames:session.frames.filter(hasContent).map(serializedDoc)})};}
  function checkProjectBytes(size, limit) {
    if(size>limit)throw new Error(`项目过大，最多支持 ${limit/1024/1024} MiB`);
  }
  function projectLimit(kind) {
    return kind==='set'?setProjectBytes:kind==='video'?videoProjectBytes:I.limits.projectBytes;
  }
  $('save-project').onclick=()=>{try{
    const value=project(), blob=jsonBlob(value);
    for(const page of value.pages??[]) checkProjectBytes(jsonBlob(page).size,I.limits.projectBytes);
    checkProjectBytes(blob.size,projectLimit(value.kind));
    download(baseName()+'.edithere-web.json',blob);dirty=false;const issue=findFeedbackIssue();if(issue)showFeedbackIssue(issue,true);else notify(isSet()?'已发起项目下载，包含全部页面、整组意见和组件布局':session.kind==='video'?'已发起项目下载；重开后重新选择源视频即可继续播放':'已发起项目下载，包含原图、批注和组件布局');}catch(error){notify(error.message);}};
  function annotatedCanvas(d=doc) {
    if(!d)throw new Error('请先在当前画面添加批注');
    const width=d.image.naturalWidth,height=d.image.naturalHeight,c=makeCanvas(width,height),p=c.getContext('2d');
    if(d.layout)L.paint(p,d.image,d.layout);else p.drawImage(d.image,0,0);
    paintEmbedded(p,d);
    const line=Math.max(1,width/800),markers=movementMarkers(d);
    p.lineWidth=line*2;p.lineCap='round';p.lineJoin='round';
    for(const m of markers){const {start,end}=markerLine(m),dx=end.x-start.x,dy=end.y-start.y,length=Math.hypot(dx,dy);if(length<.0001)continue;const ux=dx/length,uy=dy/length,head=Math.min(9*line,length*.35);p.strokeStyle='white';p.lineWidth=4*line;p.beginPath();p.moveTo(start.x,start.y);p.lineTo(end.x,end.y);p.stroke();p.strokeStyle='#346df1';p.lineWidth=1.5*line;p.beginPath();p.moveTo(start.x,start.y);p.lineTo(end.x,end.y);p.moveTo(end.x-ux*head-uy*head*.5,end.y-uy*head+ux*head*.5);p.lineTo(end.x,end.y);p.lineTo(end.x-ux*head+uy*head*.5,end.y-uy*head-ux*head*.5);p.stroke();p.fillStyle='white';p.beginPath();p.arc(start.x,start.y,3*line,0,Math.PI*2);p.fill();p.stroke();}
    p.lineWidth=line*2;p.strokeStyle='#346df1';p.font=`bold ${Math.round(line*13)}px sans-serif`;for(const [i,n] of noteEntries(d,markers).entries()){if(n.draft)continue;const r=noteRect(n,d);if(!r)continue;if(!n.movement&&!n.embeddedImageId&&r.x2>r.x1)p.strokeRect(r.x1,r.y1,r.x2-r.x1,r.y2-r.y1);const marker=markers.find(m=>m.noteId===n.id),image=noteImage(n,d),at=image?E.annotationAnchor(image,imageBounds(d)):marker?markerAnchor(marker,1):{x:r.x1,y:r.y1},x=clamp(at.x,12*line,c.width-12*line),y=clamp(at.y,12*line,c.height-12*line);p.fillStyle='#346df1';p.beginPath();p.arc(x,y,line*12,0,Math.PI*2);p.fill();p.fillStyle='#fff';p.textAlign='center';p.textBaseline='middle';p.fillText(String(i+1),x,y);}return c;}
  function annotatedData(d) {return annotatedCanvas(d).toDataURL('image/png');}

  function annotatedPageExports() {
    if(!isSet())return [];
    return session.pages.map((page,index)=>({page,index})).filter(({page})=>hasContent(page)).map(({page,index})=>({id:page.id,index:index+1,name:pageDisplayName(page),dataUrl:annotatedCanvas(page).toDataURL('image/png')}));
  }
  function validateRect(r,w,h,pointAllowed=true) {if(r===null)return;if(!r||Object.keys(r).sort().join(',')!=='x1,x2,y1,y2'||Object.values(r).some(v=>!Number.isFinite(v))||r.x1<0||r.y1<0||r.x2>w||r.y2>h||r.x2<r.x1||r.y2<r.y1||((r.x1===r.x2)!==(r.y1===r.y2))||!pointAllowed&&(r.x1===r.x2))throw new Error('项目区域坐标无效');if(r.x1===r.x2&&(r.x1>=w||r.y1>=h))throw new Error('项目点坐标越界');}
  function validateSources(sources,source,w,h) {
    if(sources===undefined)return;
    if(!Array.isArray(sources)||!sources.length||sources.length>4096)throw new Error('位移原始切片数量无效');
    for(const region of sources){validateRect(region,w,h,false);if(!region||!coversRect(source,region))throw new Error('位移切片超出原始范围');}
    const sorted=sources.slice().sort((a,b)=>a.x1-b.x1);
    for(let i=0;i<sorted.length;i++)for(let j=i+1;j<sorted.length&&sorted[j].x1<sorted[i].x2-1e-7;j++){
      const a=sorted[i],b=sorted[j];if(Math.min(a.y2,b.y2)>Math.max(a.y1,b.y1)+1e-7)throw new Error('位移原始切片重复');
    }
  }
  function validateNote(n,w,h,layout,ids) {
    if(typeof n.id!=='string'||!n.id||ids.has(n.id)||typeof n.text!=='string'||(!n.text.trim()&&!n.movementSource&&!n.embeddedImageId)||n.text.length>10000)throw new Error('项目批注格式无效');
    ids.add(n.id);validateRect(n.source,w,h);
    if(Object.hasOwn(n,'recognizedText')){
      if(n.source===null)throw new Error('全局意见不能包含截图识别文字');
      F.validateRecognizedText(n.recognizedText,true);
    }
    if(n.groupId&&(!layout||!layout.groups.some(g=>g.id===n.groupId)))throw new Error('项目引用了不存在的组件');
    F.normalizeNoteParent(n);
    if(n.parent)validateRect(n.parent.source,w,h,false);
    if(n.groupIds!==undefined){
      if(!layout||n.source===null||n.groupId||n.movementSource||!Array.isArray(n.groupIds)||!n.groupIds.length||n.groupIds.length>512||new Set(n.groupIds).size!==n.groupIds.length||n.groupIds.some(id=>typeof id!=='string'||!layout.groups.some(g=>g.id===id)))throw new Error('项目多选组件引用无效');
      validateRect(n.source,w,h,false);
    }
    if(n.movementSource){
      if(!layout||n.source===null)throw new Error('位移意见缺少布局或目标区域');
      validateRect(n.movementSource,w,h,false);validateSources(n.movementSources,n.movementSource,w,h);
      if(n.groupId&&(!equalRect(n.movementSource,sourceBounds(layout,n.groupId))||!equalRect(n.source,rawMovements({layout}).find(m=>m.groupId===n.groupId)?.destination||L.bounds(layout,n.groupId))))throw new Error('位移意见与组件布局不一致');
    }else if(n.movementSources!==undefined)throw new Error('位移切片缺少原始范围');
  }
  function validateNotes(notes,w,h,layout) {
    if(!Array.isArray(notes)||notes.length>1000)throw new Error('项目批注数量无效');
    const ids=new Set();
    for(const n of notes)validateNote(n,w,h,layout,ids);
  }
  function findFeedbackIssue() {
    const documents=isSet()?session.pages:session.kind==='video'?session.frames:[session.document];
    for(const page of documents){
      const ids=new Set(),w=page.image.naturalWidth,h=page.image.naturalHeight;
      for(const [index,note] of page.notes.entries()){
        const issue={page,noteId:note.id,index};
        if(note.parent?.state==='unknown')return {...issue,message:'归属待确认。请选择「是，作为子批注」或「否，独立对象」。'};
        try{validateNote(note,w,h,page.layout,ids);}catch(error){return {...issue,message:error.message};}
      }
    }
    return null;
  }
  function showFeedbackIssue(issue,draftSaved=false) {
    validationIssue=issue;
    const location=isSet()?pageDisplayName(issue.page)+' · ':session.kind==='video'?timeText(issue.page.timestampUs/1000000)+' · ':'';
    $('validation-message').textContent=location+'批注 '+(issue.index+1)+'：'+issue.message;
    $('validation-title').textContent=draftSaved?'已发起项目草稿下载':'请先检查批注';
    renderPages();render({notes:true});
    if(!$('validation-dialog').open)$('validation-dialog').showModal();
  }
  function requireValidFeedbackNotes() {
    const issue=findFeedbackIssue();
    if(issue){showFeedbackIssue(issue);throw new Error(issue.message);}
  }
  $('locate-validation-note').onclick=async()=>{
    const issue=validationIssue;
    $('validation-dialog').close();
    if(!issue)return;
    if($('export-dialog').open)$('export-dialog').close();
    if(isSet())selectPage(issue.page.id);
    else if(session.kind==='video')await selectFrame(issue.page.id);
    chooseGroup(null);selectedNote=issue.noteId;
    annotationsVisible=true;syncAnnotationVisibility();refresh();
    globalThis.EditHereChrome?.revealNote(selectedNote,true);
  };
  function validateLayoutMovements(layout,w,h) {
    if(layout.movements===undefined)return;
    if(!Array.isArray(layout.movements)||layout.movements.length>8192)throw new Error('项目位移数量无效');
    const ids=new Set();
    for(const m of layout.movements){
      if(!m||!m.source||!m.destination)throw new Error('项目位移格式无效');
      validateRect(m.source,w,h,false);validateRect(m.destination,w,h,false);validateSources(m.sources,m.source,w,h);
      if(m.groupId!==null&&(typeof m.groupId!=='string'||ids.has(m.groupId)||!layout.groups.some(g=>g.id===m.groupId)))throw new Error('项目位移引用无效');
      if(m.groupId){
        ids.add(m.groupId);
        if(!equalRect(m.source,sourceBounds(layout,m.groupId))||!coversRect(m.destination,L.bounds(layout,m.groupId)))throw new Error('项目位移与组件布局不一致');
      }
    }
  }
  async function restoredDoc(value,w,h,isVideo) {
    const image=await decode(value.image);
    if(image.naturalWidth!==w||image.naturalHeight!==h)throw new Error('项目画面尺寸不匹配');
    if(typeof value.id!=='string'||!/^[^\\/:*?"<>|\u0000-\u001f]+$/.test(value.id)||value.id.length>256)throw new Error('项目画面编号无效');
    if(isVideo&&(!Number.isSafeInteger(value.timestampUs)||value.timestampUs<0))throw new Error('项目时间点无效');
    if(value.layout){L.validate(value.layout,w,h);validateLayoutMovements(value.layout,w,h);}
    value={...value,notes:value.notes.map(F.normalizeNoteParent)};
    const d=makeDoc(image,value.image,value.timestampUs,value.id,value.capture);
    if(typeof value.name==='string')d.name=value.name;
    d.notes=clone(value.notes);d.layout=clone(value.layout);
    if(Object.hasOwn(value,'embeddedImages')){
      if(isVideo)throw new Error('视频帧不支持嵌入图片');
      F.validateEmbeddedImages(value.embeddedImages,{width:w,height:h},true);
      E.checkBudget(value.embeddedImages,value.image.length);
      d.embeddedImages=[];
      for(const image of value.embeddedImages) d.embeddedImages.push({...image,
        rotation:E.normalizeRotation(image.rotation)||undefined,bitmap:await E.bitmap(image)});
    }
    F.validateEmbeddedNoteLinks(d.notes,d.embeddedImages);
    synchronizeEmbeddedNotes(d);
    validateNotes(d.notes,w,h,d.layout);
    synchronizeParentNotes(d);
    return d;
  }
  function companionDataUrl(bytes,mime) {
    let binary='';
    for(let offset=0;offset<bytes.length;offset+=32768)binary+=String.fromCharCode(...bytes.subarray(offset,offset+32768));
    return 'data:'+mime+';base64,'+btoa(binary);
  }
  async function feedbackImage(descriptor,companions) {
    if(descriptor&&typeof descriptor==='object'&&descriptor.preview){
      const file=companions.find(file=>file.name===descriptor.preview);
      if(!file)throw Object.assign(new Error('请同时选择预览图 '+descriptor.preview+'，或打开完整反馈 ZIP'),{missingCompanion:true});
      const bytes=new Uint8Array(await file.arrayBuffer()),mime=I.mimeOf(bytes);
      if(!mime||I.previewMimeType(file.name)!==mime)throw new Error('预览图必须是与文件名匹配的 PNG 或 JPEG');
      const dimensions=I.dimensions(bytes,mime),preview=await decode(companionDataUrl(bytes,mime));
      if(preview.naturalWidth!==dimensions.width||preview.naturalHeight!==dimensions.height)throw new Error('预览图尺寸无效');
    }
    const embedded=I.dataUrlOf(descriptor);
    if(embedded)return embedded;
    if(descriptor)I.validate(descriptor);
    const named=descriptor?.mode==='file';
    for(const file of companions){
      if(named?file.name!==descriptor.file:!E.looksLikeImage(file))continue;
      try{
        const bytes=new Uint8Array(await file.arrayBuffer()),mime=I.mimeOf(bytes);
        if(!mime)throw new Error('原图格式无效');
        const data=companionDataUrl(bytes,mime);
        if(descriptor)I.verify(descriptor,data);
        return data;
      }catch(error){
        // With no filename, each page may need a different candidate from the same selection.
        if(named)throw error;
      }
    }
    const message=named?'请同时选择 JSON 和配套图片 '+descriptor.file+'，或打开反馈 ZIP':'请同时选择 JSON 和相同原图以恢复编辑';
    throw Object.assign(new Error(message),{missingCompanion:true});
  }
  async function docFromFeedback(f,w,h,timestampUs=null,id=uid(),companions=[]) {
    f=F.normalizeImage(f);
    const originalObjects=F.flattenObjects(f.objects),converted=new Map(originalObjects.map(object=>[object,F.legacyObject(object)])),parents=new Map();
    const collectParents=(objects,parent=null)=>{for(const object of objects){
      const legacy=converted.get(object);
      if(parent&&!legacy.movements.length)parents.set(legacy,converted.get(parent));
      if(object.children)collectParents(object.children,legacy.movements.length?object:parent);
    }};
    collectParents(f.objects);
    const currentMovements=originalObjects.map(object=>Object.hasOwn(object,'movement'));
    f={...f,objects:originalObjects.map(object=>converted.get(object))};
    if(!f||f.annotationSpace!=='result'||!Array.isArray(f.objects)||f.objects.length>9704)throw new Error('反馈格式不支持，请导入 EditHere objects 格式');
    const data=await feedbackImage(f.image,companions);
    const image=await decode(data);w=w||image.naturalWidth;h=h||image.naturalHeight;if(w!==image.naturalWidth||h!==image.naturalHeight)throw new Error('反馈图片尺寸不匹配');
    const d=makeDoc(image,data,timestampUs,id,f.capture),groups=new Map();if(f.image&&typeof f.image!=='string')d.devicePixelRatio=f.image.devicePixelRatio;
    // Partition every source before moving any piece: destinations may cover later sources.
    for(const obj of f.objects){validateRect(obj.source,w,h);if(!Array.isArray(obj.movements)||!Array.isArray(obj.annotations))throw new Error('反馈对象格式无效');
      if(obj.movements.length){if(!obj.source)throw new Error('全局意见不能包含移动');validateRect(obj.source,w,h,false);for(const movement of obj.movements)validateRect(movement.to,w,h,false);if(!d.layout)d.layout=L.create(w,h);const groupId=L.addRegion(d.layout,obj.source);if(!groupId)throw new Error('无法还原反馈的移动区域');groups.set(obj,groupId);}}
    const importedMovements=[];for(const obj of f.objects){const groupId=groups.get(obj);if(groupId){for(const movement of obj.movements)L.transform(d.layout,groupId,movement.to);importedMovements.push({groupId,source:clone(obj.source),destination:clone(obj.movements.at(-1).to)});}}if(d.layout)d.layout.movements=importedMovements;
    const entries=F.annotationEntries(f.objects),usedNumbers=new Set(entries.map(e=>e.number));let nextNumber=1;
    for(const [index,obj] of f.objects.entries())if(!obj.annotations.length&&(obj.recognizedText||currentMovements[index]&&entries.length<1000)) {
      if(!groups.has(obj))throw new Error('截图文字缺少批注或布局目标');
      while(usedNumbers.has(nextNumber))nextNumber++;
      entries.push({object:obj,text:'',number:nextNumber});usedNumbers.add(nextNumber++);
    }
    for(const {object:obj,text} of entries.sort((a,b)=>a.number-b.number)){
      const groupId=groups.get(obj),parent=parents.get(obj),parentGroup=parent&&groups.get(parent);
      d.notes.push({id:uid(),source:clone(groupId?obj.movements.at(-1).to:obj.source),text,...(groupId?{groupId,movementSource:clone(obj.source)}:{}),
        ...(parentGroup?{parent:{source:clone(parent.source),state:'child',groupId:parentGroup}}:{}),...(obj.recognizedText?{recognizedText:clone(obj.recognizedText)}:{})});
    }
    synchronizeParentNotes(d);
    validateNotes(d.notes,w,h,d.layout);return {doc:d,width:w,height:h};
  }
  function validateVideoMetadata(value,w=value?.width,h=value?.height,empty=false) {
    if(!value||typeof value.source!=='string'||!value.source.trim()||value.source.length>32768||!Number.isSafeInteger(value.durationMs)||value.durationMs<0||value.durationMs>9007199254740)throw new Error('视频信息或时长无效');
    // Native empty video feedback has no frame dimensions until its source is linked.
    if(empty&&value.width===0&&value.height===0)return;
    sizeOK(value.width,value.height);
    if(value.width!==w||value.height!==h)throw new Error('视频尺寸与项目不匹配');
  }
  function validateFrameMetadata(frames,durationMs) {
    if(!Array.isArray(frames)||frames.length>1000)throw new Error('视频帧数量无效');
    const ids=new Set(),times=new Set();
    for(const f of frames){
      if(!f||typeof f.id!=='string'||!f.id||f.id.length>256||!/^[^\\/:*?"<>|\u0000-\u001f]+$/.test(f.id)||ids.has(f.id)||!Number.isSafeInteger(f.timestampUs)||f.timestampUs<0||durationMs>0&&Math.floor(f.timestampUs/1000)>durationMs||times.has(f.timestampUs))throw new Error('视频帧编号或时间无效');
      ids.add(f.id);times.add(f.timestampUs);
    }
  }
  function validateGroupNotes(value) {
    if(value===undefined)return [];
    if(!Array.isArray(value)||value.length>1000)throw new Error('整组意见数量无效');
    const ids=new Set();
    return value.map(note=>{if(!note||typeof note.id!=='string'||!note.id||note.id.length>256||ids.has(note.id)||typeof note.text!=='string'||!note.text.trim()||note.text.length>10000)throw new Error('整组意见格式无效');ids.add(note.id);return {id:note.id,text:note.text};});
  }
  async function importJSON(file,companions=[]) {
    checkProjectBytes(file.size,setProjectBytes);
    const data=JSON.parse(await file.text());let next,nextDoc;
    if(!data||typeof data!=='object'||Array.isArray(data))throw new Error('项目格式无效');
    if(data.schemaVersion==='edithere-web-project-1'){
      sizeOK(data.width,data.height);
      if(typeof data.name!=='string'||!['image','video','set'].includes(data.kind))throw new Error('项目类型无效');
      checkProjectBytes(file.size,projectLimit(data.kind));
      next={kind:data.kind,name:data.name,width:data.width,height:data.height,...(Object.hasOwn(data,'capture')?{capture:clone(F.validateCapture(data.capture))}:{})};
      if(data.kind==='image'){
        nextDoc=await restoredDoc(data.document,data.width,data.height,false);next.document=nextDoc;
      }else if(data.kind==='set'){
        if(!Array.isArray(data.pages)||data.pages.length<1||data.pages.length>64)throw new Error('组图项目页面数量无效');
        const pages=[],ids=new Set();
        for(const page of data.pages){
          if(!page||typeof page!=='object')throw new Error('组图项目页面无效');
          checkProjectBytes(jsonBlob(page).size,I.limits.projectBytes);
          sizeOK(page.width,page.height);
          if(typeof page.name!=='string'||!page.name.trim()||page.name.length>200)throw new Error('组图项目页面名称无效');
          const restored=await restoredDoc(page,page.width,page.height,false);
          if(ids.has(restored.id))throw new Error('组图项目页面编号重复');
          ids.add(restored.id);pages.push(restored);
        }
        const active=pages.find(page=>page.id===data.activeId)||pages[0];
        next={...next,width:active.image.naturalWidth,height:active.image.naturalHeight,pages,activeId:active.id,groupNotes:validateGroupNotes(data.groupNotes)};
        nextDoc=active;
      }else{
        validateVideoMetadata(data.video,data.width,data.height,Array.isArray(data.frames)&&data.frames.length===0);validateFrameMetadata(data.frames,data.video.durationMs);
        next.video=clone(data.video);next.signature=data.signature||null;
        next.frames=await Promise.all(data.frames.map(f=>restoredDoc(f,data.width,data.height,true)));
        nextDoc=next.frames[0]||null;
      }
    }else if(data.schemaVersion==='image-set-feedback-1'){
      const set=F.normalizeSet(data),pages=[];
      for(const page of set.pages){const result=await docFromFeedback(page.feedback,page.width,page.height,null,page.id,companions);result.doc.name=page.name;pages.push(result.doc);}
      if(!pages.length)throw new Error('组图反馈里没有带图片的页面，无法恢复画面');
      const active=pages[0];
      next={kind:'set',name:set.set.name,width:active.image.naturalWidth,height:active.image.naturalHeight,pages,activeId:active.id,groupNotes:set.groupNotes.map(note=>({id:uid(),text:note.text}))};
      nextDoc=active;
    }else if(data.schemaVersion==='video-feedback-1'){
      if(!Array.isArray(data.objects))throw new Error('视频反馈索引格式无效');
      validateVideoMetadata(data.video,data.video?.width,data.video?.height,Array.isArray(data.frames)&&data.frames.length===0);validateFrameMetadata(data.frames,data.video.durationMs);
      F.validateVideoRecognitionIndex(data);
      next={kind:'video',name:data.video.source,width:data.video.width||640,height:data.video.height||360,video:clone(data.video),signature:null,...(Object.hasOwn(data,'capture')?{capture:clone(F.validateCapture(data.capture))}:{}),frames:[]};
      for(const f of data.frames){
        if(f.timestampMs!==Math.floor(f.timestampUs/1000))throw new Error('视频反馈时间无效');
        const item=await docFromFeedback(f.feedback,next.width,next.height,f.timestampUs,f.id,companions);next.frames.push(item.doc);
      }
      nextDoc=next.frames[0]||null;
    }else if(Object.hasOwn(data,'schemaVersion')||data.objects||data.annotations&&data.changes){
      const result=await docFromFeedback(data,undefined,undefined,null,uid(),companions);nextDoc=result.doc;next={kind:'image',name:file.name,width:result.width,height:result.height,document:nextDoc};
    }else throw new Error('请选择网页项目或含内嵌图片的反馈 JSON；桌面 .edithere 项目暂不支持');
    releaseVideo();session=next;doc=nextDoc;activate();if(doc)detect(doc);if(session.kind==='video')notify('批注帧已恢复；继续播放请重新选择源视频');else if(session.kind==='set')notify('组图已恢复：'+session.pages.length+' 个页面');
  }
  async function importSelection(json,images,previous=null) {
    // Consent to replace a project only covers the revision the user saw.
    if((!previous||previous.session!==session||previous.revision!==projectRevision||agentBound)&&!replaceOK())return;
    const names=new Set(images.map(file=>file.name));
    const companions=previous?[...previous.companions.filter(file=>!names.has(file.name)),...images]:images;
    try{await importJSON(json,companions);}
    catch(error){
      if(error.missingCompanion){
        pendingImport={json,companions,session,revision:projectRevision};
        error.message+='（按 Esc 取消等待）';
      }
      throw error;
    }
  }
  async function openFiles(files,source='file') {
    files=[...files];if(!files.length)return;
    const previous=pendingImport;
    pendingImport=null;
    const zip=files.length===1&&/\.zip$/i.test(files[0].name);
    if(zip){
      const entries=B.unzip(new Uint8Array(await files[0].arrayBuffer()));
      files=[...entries].map(([name,data])=>new File([data],name,{type:/\.json$/i.test(name)?'application/json':I.mimeOf(data)||'application/octet-stream'}));
    }
    const json=files.find(file=>/\.(json|edithere-web)$/i.test(file.name)||file.type==='application/json');
    const images=files.filter(E.looksLikeImage);
    if(json)return importSelection(json,images);
    if(zip)throw new Error('反馈 ZIP 缺少 JSON 项目');
    if(images.length===files.length){
      if(previous)return importSelection(previous.json,images,previous);
      if(isSet()||emptyAgentSet)return addPages(images,source);
      if(images.length>1)return openSet(images,source);
    }
    const file=files[0];if(!replaceOK())return;
    if(file.type.startsWith('video/')||/\.(mp4|mov|m4v|webm|ogv)$/i.test(file.name))return openVideo(file);
    if(E.looksLikeImage(file))return openImage(file,source);
    throw new Error('请选择浏览器支持的图片、视频、反馈 ZIP 或 JSON 项目');
  }
  $('open').onclick=$('drop-card').onclick=()=>$('file-input').click();$('file-input').onchange=()=>{const files=[...$('file-input').files];$('file-input').value='';run(()=>openFiles(files));};
  $('relink').onclick=()=>$('video-input').click();$('video-input').onchange=()=>{const file=$('video-input').files[0];$('video-input').value='';if(!file||session?.kind!=='video')return;run(async()=>{
    const prepared=await prepareVideo(file),signature=session.signature;
    const emptyFeedback=!session.frames.length&&session.video.width===0&&session.video.height===0;
    try{
      if(!emptyFeedback&&(prepared.width!==session.width||prepared.height!==session.height)||session.video.durationMs>0&&Math.abs(prepared.durationMs-session.video.durationMs)>250)throw new Error('视频尺寸或时长与项目不匹配，请选择原视频');
      validateFrameMetadata(session.frames,prepared.durationMs);
      if(signature&&(signature.name!==file.name||signature.size!==file.size||signature.lastModified!==file.lastModified)&&!confirm('这个文件与原视频记录不同。请确认内容相同，否则旧时间点可能对应其他画面。仍要关联吗？'))return;
      attachVideo(prepared);
    }finally{if(linkedVideo!==prepared)disposeVideo(prepared);}
    if(emptyFeedback){session.width=prepared.width;session.height=prepared.height;session.video.width=prepared.width;session.video.height=prepared.height;session.signature=videoSignature(file);}
    if(!session.video.durationMs)session.video.durationMs=prepared.durationMs;
    if(emptyFeedback)activate();
    if(doc)refresh();else liveFrame();updateTime();notify('源视频已关联，可以继续播放和批注');
  });};
  async function capturePage() {
    if(isSet())checkPageCount(session.pages.length+1);
    if(!navigator.mediaDevices?.getDisplayMedia)throw new Error('当前浏览器不支持直接截屏；请拖入或粘贴截图');
    const stream=await navigator.mediaDevices.getDisplayMedia({video:{frameRate:1},audio:false});
    try{
      const view=document.createElement('video');view.muted=true;view.playsInline=true;view.srcObject=stream;
      await view.play();
      await new Promise(resolve=>{let done=false;const finish=()=>{if(done)return;done=true;resolve();};view.addEventListener('loadeddata',()=>setTimeout(finish,120),{once:true});setTimeout(finish,800);});
      sizeOK(view.videoWidth,view.videoHeight);
      const c=makeCanvas(view.videoWidth,view.videoHeight);c.getContext('2d').drawImage(view,0,0);
      const data=c.toDataURL('image/png'),image=await decode(data);
      addPageDocs([makePageDoc(image,data,'截屏 '+new Date().toLocaleTimeString('zh-CN',{hour12:false}))]);
    }finally{for(const track of stream.getTracks())track.stop();}
  }
  $('capture-page').onclick=()=>run(capturePage);
  $('add-pages').onclick=()=>$('file-input').click();
  let editingGroupNote=null;
  function openGroupNote(id=null) {
    if(!isSet())return;
    const note=id?session.groupNotes.find(item=>item.id===id):null;
    if(!note&&session.groupNotes.length>=1000){notify('整组意见最多支持 1000 条');return;}
    editingGroupNote=note?note.id:null;
    $('group-note-text').value=note?.text||'';
    $('group-note-title').textContent=note?'编辑整组意见':'整组意见';
    $('group-note-location').textContent='不绑定到某一页 · 适用于整个组图';
    $('group-note-dialog').showModal();$('group-note-text').focus();
  }
  $('group-note').onclick=()=>openGroupNote();
  $('group-note-form').onsubmit=event=>{
    event.preventDefault();if(!isSet())return;
    const text=$('group-note-text').value.trim();if(!text){notify('请先写下整组意见');return;}
    if(editingGroupNote){const note=session.groupNotes.find(item=>item.id===editingGroupNote);if(note)note.text=text;}
    else session.groupNotes.push({id:uid(),text});
    editingGroupNote=null;$('group-note-dialog').close();changed();refresh();notify('整组意见已保存');
  };
  $('group-note-dialog').addEventListener('keydown',event=>{if((event.ctrlKey||event.metaKey)&&event.key==='Enter'){event.preventDefault();$('group-note-form').requestSubmit();}});
  $('group-notes').addEventListener('click',event=>{
    const edit=event.target.closest('[data-edit-group]');if(edit){openGroupNote(edit.dataset.editGroup);return;}
    const remove=event.target.closest('[data-delete-group]');if(!remove)return;
    if(!confirm('删除这条整组意见？'))return;
    session.groupNotes=session.groupNotes.filter(note=>note.id!==remove.dataset.deleteGroup);changed();refresh();
  });
  $('group-notes').addEventListener('keydown',event=>{if(event.key!=='Enter')return;const card=event.target.closest('[data-group-note]');if(card)openGroupNote(card.dataset.groupNote);});
  const pageList=$('page-list');
  pageList.onclick=event=>{
    const remove=event.target.closest('[data-page-remove]'),rename=event.target.closest('[data-page-rename]');
    if(remove){removePage(remove.dataset.pageRemove);return;}
    if(rename){openPagesDialog(rename.dataset.pageRename);return;}
    const id=event.target.closest('[data-page]')?.dataset.page;if(id)run(()=>selectPage(id));
  };
  pageList.ondblclick=event=>{const title=event.target.closest('.page-title');if(title)openPagesDialog(title.closest('[data-page]').dataset.page);};
  let draggedPage=null,pageDropTarget=null;
  function clearPageDropTarget() {if(pageDropTarget)delete pageDropTarget.dataset.dropSide;pageDropTarget=null;}
  pageList.ondragstart=event=>{
    const chip=event.target.closest('[data-page]');
    if(!chip||!canEditPages())return;
    draggedPage=chip.dataset.page;event.dataTransfer.effectAllowed='move';event.dataTransfer.setData('text/plain',draggedPage);
  };
  pageList.ondragover=event=>{
    const card=event.target.closest('.page-card');
    if(!draggedPage||!card||!canEditPages())return;
    event.preventDefault();event.dataTransfer.dropEffect='move';clearPageDropTarget();
    if(card.querySelector('[data-page]').dataset.page===draggedPage)return;
    const bounds=card.getBoundingClientRect();
    card.dataset.dropSide=event.clientX<bounds.left+bounds.width/2?'before':'after';pageDropTarget=card;
  };
  pageList.ondragleave=event=>{if(pageDropTarget&&!pageDropTarget.contains(event.relatedTarget))clearPageDropTarget();};
  pageList.ondragend=()=>{draggedPage=null;clearPageDropTarget();};
  pageList.ondrop=event=>{
    if(!draggedPage||!pageDropTarget||!canEditPages())return;
    event.preventDefault();
    const target=pageIndexOf(pageDropTarget.querySelector('[data-page]').dataset.page),from=pageIndexOf(draggedPage);
    const insertAt=target+Number(pageDropTarget.dataset.dropSide==='after');
    clearPageDropTarget();draggedPage=null;
    if(target>=0&&from>=0)movePage(from,insertAt-Number(from<insertAt));
  };
  function renderPagesEditor() {
    if(!isSet())return;
    $('pages-editor').innerHTML=session.pages.map((page,index)=>`<div class="page-row ${page===doc?'active':''}" data-page-row="${esc(page.id)}"><img src="${pageThumb(page)}" alt=""><span class="page-order">${index+1}</span><input data-page-name value="${esc(pageDisplayName(page))}" maxlength="80" aria-label="页面名称"><div class="page-row-actions"><button data-page-up aria-label="上移页面" title="上移" ${index===0?'disabled':''}>↑</button><button data-page-down aria-label="下移页面" title="下移" ${index===session.pages.length-1?'disabled':''}>↓</button><button data-page-delete aria-label="删除页面" title="删除">删除</button></div></div>`).join('');
  }
  function openPagesDialog(renameId) {
    if(!canEditPages())return;
    renderPagesEditor();$('pages-dialog').showModal();
    if(renameId){
      const input=$('pages-editor').querySelector(`[data-page-row="${CSS.escape(renameId)}"] [data-page-name]`);
      input?.focus();input?.select();
    }
  }
  function movePage(from,to) {
    if(!canEditPages()||from===to||to<0||to>=session.pages.length)return;
    const [page]=session.pages.splice(from,1);session.pages.splice(to,0,page);
    changed();renderPages();updateMediaMeta();
    if($('pages-dialog').open)renderPagesEditor();
  }
  function removePage(id) {
    if(!canEditPages())return;
    const at=pageIndexOf(id);
    if(at<0)return;
    if(session.pages.length<=1){notify('组图至少保留一个页面');return;}
    if(!confirm('从组图中删除「'+pageDisplayName(session.pages[at])+'」？'))return;
    session.pages.splice(at,1);
    if(doc?.id===id)selectPage(session.pages[Math.min(at,session.pages.length-1)].id,{publish:false});
    else{renderPages();updateMediaMeta();}
    changed();
    if($('pages-dialog').open)renderPagesEditor();
  }
  $('manage-pages').onclick=()=>openPagesDialog();
  $('pages-editor').oninput=event=>{const input=event.target.closest('[data-page-name]');if(!input||!canEditPages())return;const page=session.pages[pageIndexOf(input.closest('[data-page-row]').dataset.pageRow)];if(!page)return;const name=input.value.trim();if(!name||name===page.name)return;page.name=name;changed();renderPages();updateMediaMeta();};
  $('pages-editor').onclick=event=>{
    const row=event.target.closest('[data-page-row]');if(!row)return;
    const id=row.dataset.pageRow,at=pageIndexOf(id);if(at<0)return;
    if(event.target.closest('[data-page-up]'))movePage(at,at-1);
    else if(event.target.closest('[data-page-down]'))movePage(at,at+1);
    else if(event.target.closest('[data-page-delete]'))removePage(id);
  };
  $('pages-dialog-add').onclick=()=>{$('pages-dialog').close();$('file-input').click();};
  $('page-prev').onclick=()=>stepPage(-1);$('page-next').onclick=()=>stepPage(1);
  function workspaceBounds() {
    const view=viewport.getBoundingClientRect(), header=document.querySelector('.header').getBoundingClientRect();
    const sidebar=document.querySelector('.sidebar').getBoundingClientRect(), bar=$('set-bar').getBoundingClientRect();
    const tools=document.querySelector('.tools').getBoundingClientRect();
    const context=$('page-context').getBoundingClientRect();
    let top=Math.max(view.top,header.bottom,context.bottom), right=view.right, bottom=Math.min(view.bottom,tools.top);
    if (sidebar.width) {
      // The bottom drawer has symmetric insets. The side panel can occupy more
      // than half the width on a short phone viewport.
      if (sidebar.left-view.left>view.right-sidebar.right+1) right=Math.min(right,sidebar.left);
      else bottom=Math.min(bottom,sidebar.top);
    }
    if (bar.height) {
      if (bar.top+bar.height/2<view.top+view.height/2) top=Math.max(top,bar.bottom);
      else bottom=Math.min(bottom,bar.top);
    }
    if(session?.kind==='video')bottom=Math.min(bottom,$('video-controls').getBoundingClientRect().top);
    return {left:view.left,top,right,bottom};
  }
  function embedDropZone() {
    if (!doc || session.kind==='video' || pendingImport || busy || document.body.dataset.agentLocked==='true' ||
        document.querySelector('dialog[open]')) return null;
    const {left,top,right,bottom}=workspaceBounds();
    return {area:viewport,canvas:stage,bounds:new DOMRect(left,top,right-left,bottom-top)};
  }
  const dropLanguage = /^zh-(?:TW|HK|MO|Hant)(?:-|$)/i.test(navigator.language) ? 'zh-TW' : /^zh/i.test(navigator.language) ? 'zh-CN' : 'en';
  const [dismissLabel,dismissHint]={
    'zh-CN':['取消选框','复位并取消选框，保留原图和文字批注 (Delete)'],
    'zh-TW':['取消選框','重設並取消選框，保留原圖與文字批註 (Delete)'],
    en:['Remove outline','Reset this component and remove its outline, keeping the image and comments (Delete)'],
  }[dropLanguage];
  $('dismiss-detection').querySelector('span').textContent=dismissLabel;
  $('dismiss-detection').title=dismissHint;
  const embedNoteCopy = {
    'zh-CN': {label:'贴图',placeholder:'贴图已放置，点击可补充说明…'},
    'zh-TW': {label:'貼圖',placeholder:'貼圖已放置，點選可補充說明…'},
    en: {label:'Embedded image',placeholder:'Image placed. Click to add an optional note…'},
  }[dropLanguage];
  const dropCopy = {
    'zh-CN':{embed:'松开以嵌入图片到当前画布',page:'拖到此处新增为页面'},
    'zh-TW':{embed:'放開以將圖片嵌入目前畫布',page:'拖到這裡新增為頁面'},
    en:{embed:'Release to embed the image in this canvas',page:'Drop here to add as a page'},
  }[dropLanguage];
  const embedErrors = {
    'zh-CN': { file_too_large: "嵌入图片不能超过 48 MiB。", unsupported_format: "浏览器不支持此图片格式。请转换为 PNG 或 JPEG 后重试。", too_many_images: "每页最多嵌入 32 张图片。", budget_exceeded: "嵌入后项目将超过 96 MiB。请减少图片或缩小文件后重试。", decode_failed: "无法解码这张图片。文件可能已损坏。" },
    'zh-TW': { file_too_large: "嵌入圖片不能超過 48 MiB。", unsupported_format: "瀏覽器不支援此圖片格式。請轉換為 PNG 或 JPEG 後重試。", too_many_images: "每頁最多嵌入 32 張圖片。", budget_exceeded: "嵌入後專案將超過 96 MiB。請減少圖片或縮小檔案後重試。", decode_failed: "無法解碼這張圖片。檔案可能已損毀。" },
    'en': { file_too_large: "An embedded image cannot exceed 48 MiB.", unsupported_format: "This image format is unsupported by the browser. Convert it to PNG or JPEG and try again.", too_many_images: "You can embed up to 32 images per page.", budget_exceeded: "Embedding these images would exceed the 96 MiB project limit. Remove images or use smaller files.", decode_failed: "Could not decode this image. The file may be damaged." },
  }[dropLanguage];
  document.addEventListener('drop', event => event.preventDefault());
  E.watchDrop({
    zone:embedDropZone,
    labels:()=>dropCopy,
    emptyOverlay:$('drop-overlay'),
    onOpen(files) {
      if(document.querySelector('dialog[open]')||document.body.dataset.agentLocked==='true')return;
      run(()=>!pendingImport&&doc&&session.kind!=='video'&&files.every(E.looksLikeImage)?addPages(files,'drop'):openFiles(files,'drop'));
    },
    onEmbed(files,event) {embedFiles(files,point(event));},
  });
  function embedFiles(files,p) {
    run(async()=>{
      const target=doc,bounds=imageBounds(target);
      let placed;
      try {
        const images=await E.readFiles(files,target.embeddedImages,target.data.length);
        const rects=E.placements(images,p,bounds);
        placed=await Promise.all(images.map(async (image,index)=>({
          ...image,rect:rects[index],bitmap:await E.bitmap(image),
        })));
        E.checkBudget([...(target.embeddedImages??[]),...placed],target.data.length);
      } catch(error) { throw new Error(embedErrors[error.code]??embedErrors.decode_failed); }
      if(doc!==target)return;
      if(target.notes.length+placed.length>1000)throw new Error('每个画面最多支持 1000 条批注');
      if(drag)cancelDrag();
      remember();
      target.embeddedImages=[...(target.embeddedImages??[]),...placed];
      synchronizeEmbeddedNotes(target);
      selectNote(target.notes.at(-1).id);
      commit();
      globalThis.EditHereChrome?.revealNote(selectedNote);
    });
  }
  document.addEventListener('paste',event=>{
    if(event.target.closest('textarea,input,[contenteditable],dialog')||$('workspace').inert||document.body.dataset.agentLocked==='true'||document.querySelector('dialog[open]'))return;
    const files=[...event.clipboardData?.items||[]].filter(item=>item.type.startsWith('image/'))
      .map(item=>item.getAsFile()).filter(Boolean);
    if(!files.length)return;
    event.preventDefault();
    if(embedDropZone()&&stage.contains(event.target))embedFiles(files,{x:session.width/2,y:session.height/2});
    else run(()=>openFiles(files,'clipboard'));
  });
  $('demo').onclick=()=>run(async()=>{if(!replaceOK())return;const brand=document.querySelector('.brand-lockup-light');await brand.decode();const c=makeCanvas(1100,700),p=c.getContext('2d');p.fillStyle='#f2f5fb';p.fillRect(0,0,1100,700);p.fillStyle='#fff';p.fillRect(0,0,190,700);p.fillRect(225,35,835,90);p.fillStyle='#346df1';p.fillRect(245,170,245,150);p.fillStyle='#36ae95';p.fillRect(520,170,245,150);p.fillStyle='#8a6add';p.fillRect(795,170,245,150);p.fillStyle='#fff';p.fillRect(245,355,795,270);p.fillStyle='#243149';p.font='bold 25px sans-serif';p.drawImage(brand,24,29,142,142*128/722);p.fillText('Overview',245,88);p.font='16px sans-serif';p.fillStyle='#7b879a';for(const [i,t] of ['Dashboard','Projects','Analytics','Settings'].entries())p.fillText(t,30,150+i*55);p.fillStyle='#fff';p.font='14px sans-serif';p.fillText('Visitors',266,205);p.fillText('Conversions',541,205);p.fillText('Revenue',816,205);p.font='bold 38px sans-serif';p.fillText('24,680',266,265);p.fillText('1,842',541,265);p.fillText('$38,420',816,265);p.fillStyle='#346df1';p.fillRect(910,60,110,38);p.fillStyle='#fff';p.font='14px sans-serif';p.fillText('Export',940,85);p.fillStyle='#243149';p.font='bold 18px sans-serif';p.fillText('Traffic over time',270,397);p.strokeStyle='#346df1';p.lineWidth=3;p.beginPath();p.moveTo(275,580);p.bezierCurveTo(420,420,480,630,620,470);p.bezierCurveTo(740,350,850,540,1000,430);p.stroke();const data=c.toDataURL('image/png'),image=await decode(data);releaseVideo();session={kind:'image',name:'示例仪表盘.png',width:1100,height:700,document:makeDoc(image,data,null,uid(),captureAt('demo','示例仪表盘.png'))};doc=session.document;activate();detect(doc);});
  $('play').onclick=()=>run(async()=>{if(!linkedVideo)throw new Error('请重新选择源视频');if(video.paused){const at=doc?doc.timestampUs/1000000:video.currentTime;await seekTo(at);await video.play();liveFrame();}else video.pause();updateTime();});
  $('back').onclick=()=>run(()=>seekTo((doc?doc.timestampUs/1000000:video.currentTime)-1));$('forward').onclick=()=>run(()=>seekTo((doc?doc.timestampUs/1000000:video.currentTime)+1));$('timeline').oninput=()=>{if(!linkedVideo)return;video.pause();liveFrame();video.currentTime=Number($('timeline').value);updateTime();};$('frame-list').onclick=event=>{const id=event.target.closest('[data-frame]')?.dataset.frame;if(id)run(()=>selectFrame(id));};
  document.addEventListener('keydown',event=>{
    if(event.target.closest('textarea,input,dialog'))return;
    const ctrl=event.ctrlKey||event.metaKey,key=event.key.toLowerCase();
    if(document.body.dataset.agentLocked==='true'){if(ctrl&&key==='s'){event.preventDefault();$(event.shiftKey?'save-project':'save-json').click();}else if(ctrl&&key==='e'){event.preventDefault();$('export').click();}return;}
    if(busy){if(ctrl&&['o','s','e','z','y'].includes(key)||['v','b','p','r','c','h','0','1','+','=','-','escape','delete','backspace','arrowleft','arrowright','arrowup','arrowdown',' '].includes(key))event.preventDefault();return;}
    if(key==='escape'&&pendingImport){event.preventDefault();pendingImport=null;notify('已取消等待配套图片');return;}
    if(ctrl&&key==='o'){event.preventDefault();$('open').click();return;}if(!session)return;
    if(isSet()&&(event.key==='['||event.key===']')&&!ctrl){event.preventDefault();stepPage(event.key===']'?1:-1);return;}
    if(ctrl&&key==='s'){event.preventDefault();$(event.shiftKey?'save-project':'save-json').click();return;}
    if(ctrl&&key==='e'){event.preventDefault();$('export').click();return;}
    if(ctrl&&(key==='z'||key==='y')){event.preventDefault();travelHistory(key==='y'||event.shiftKey?'redo':'undo');return;}
    if(key==='0'){event.preventDefault();viewportFit();return;}
    if(key==='1'&&!ctrl){event.preventDefault();if(!event.repeat){if(!fitMode&&zoom===1)viewportFit();else setZoom(1);}return;}
    if(event.key==='Escape'){event.preventDefault();cancelDrag();finishPan();selected=null;selectedNote=null;selectedEmbed=null;hover=null;hoveredMovement=null;refresh();return;}
    if(event.code==='Space'){event.preventDefault();if(!event.repeat){spaceDown=true;spaceUsed=false;stage.style.cursor='grab';}return;}
    if(event.key==='Delete'||event.key==='Backspace'){
      if(selectedEmbed&&doc?.embeddedImages?.some(image=>image.id===selectedEmbed)){
        event.preventDefault();
        if(drag)cancelDrag();
        const note=doc.notes.find(note=>note.embeddedImageId===selectedEmbed);
        if(note)deleteNote(note.id);
      }else if(canDismissSelection()){event.preventDefault();dismissSelection();}
      else if(selectedNote&&doc?.notes.some(n=>n.id===selectedNote)){event.preventDefault();deleteNote(selectedNote);}
      return;
    }
    if(ctrl)return;
    const tools={v:'select',b:'smart',p:'point',r:'rect',c:'cut',h:'pan'};
    if(tools[key]){if(key==='c'&&!explodeEnabled)return;event.preventDefault();changeMode(tools[key]);return;}
    if(key==='+'||key==='='){event.preventDefault();setZoom(zoom*1.2);return;}if(key==='-'){event.preventDefault();setZoom(zoom/1.2);return;}
    if(['ArrowLeft','ArrowRight','ArrowUp','ArrowDown'].includes(event.key)){
      const amount=event.shiftKey?10:1,dx=event.key==='ArrowLeft'?-amount:event.key==='ArrowRight'?amount:0,dy=event.key==='ArrowUp'?-amount:event.key==='ArrowDown'?amount:0;
      if(selectedNote&&doc?.notes.some(n=>n.id===selectedNote&&!n.movementSource&&!n.embeddedImageId&&n.source)){event.preventDefault();const before=snapshot(doc),n=doc.notes.find(n=>n.id===selectedNote),original=clone(noteRect(n));applyNoteDrag({type:'note-move',noteId:n.id,original,before,start:{x:0,y:0}},{x:dx,y:dy});if(changedSince(before,doc)){remember(before);commit();}return;}
      if(selected&&doc?.layout){event.preventDefault();const b=selectionBounds(),before=snapshot(doc);try{applyTransform({x1:b.x1+dx,y1:b.y1+dy,x2:b.x2+dx,y2:b.y2+dy},before);if(changedSince(before,doc)){remember(before);commit();}}catch(error){doc.layout=before.layout;doc.notes=before.notes;notify(error.message);refresh();}}
    }
  });
  document.addEventListener('keyup',event=>{if(event.code!=='Space')return;const tapped=spaceDown&&!spaceUsed;spaceDown=false;stage.style.cursor=mode==='pan'?'grab':mode==='select'?'default':'crosshair';if(tapped&&session?.kind==='video'&&document.activeElement===stage&&!event.target.closest('textarea,input,dialog'))$('play').click();});
  window.addEventListener('blur',()=>{spaceDown=false;finishPan();cancelDrag();});
  function layoutChanged() {
    if(!session)return;
    if(fitMode)viewportFit();
    if(canDismissSelection())positionDismissButton(selectionBounds());
  }
  window.addEventListener('edithere:layout',layoutChanged);
  const fitObserver=new ResizeObserver(layoutChanged);
  for(const selector of ['#viewport','.header','.page-context','.media-bar','.view-controls','.tools','.status-bar','#video-controls','.set-bar','.sidebar','.utility-dock']){const element=document.querySelector(selector);if(element)fitObserver.observe(element);}
  window.addEventListener('beforeunload',event=>{if(dirty){event.preventDefault();event.returnValue='';}});
  // Editing stays independent of HTTP and MCP transports. A draft is considered
  // saved only when the transport acknowledges this exact editing revision.
  globalThis.EditHereWeb = {
    bindAgent() {agentBound=true;},
    async loadAgentImage(value) {
      if(session)throw new Error('当前页面已有素材，请为批注会话打开新页面');
      const image=await decode(value.image);
      releaseVideo();agentBound=true;agentOptions={imageMode:value.imageMode??'file',preview:value.preview??false,outputFileName:value.outputFileName};
      session={kind:'image',name:value.name,width:image.naturalWidth,height:image.naturalHeight,document:makeDoc(image,value.image,null,uid(),value.capture)};
      doc=session.document;activate();detect(doc);
    },
    loadAgentEmptySet(value) {
      if(session)throw new Error('当前页面已有素材，请为批注会话打开新页面');
      releaseVideo();agentBound=true;
      session=null;doc=null;emptyAgentSet={name:value?.name||'组图'};
      $('empty').hidden=false;$('workspace').hidden=true;$('set-bar').hidden=true;$('group-note').hidden=true;
      $('media-name').textContent=value?.name||'';
      document.body.dataset.agentState='pending';document.body.dataset.mediaKind='set';
    },
    async loadAgentSet(value) {      if(session)throw new Error('当前页面已有素材，请为批注会话打开新页面');
      if(!value||!Array.isArray(value.pages)||!value.pages.length)throw new Error('组图会话没有页面');
      checkPageCount(value.pages.length);
      const pages=[],ids=new Set();
      for(const [index,item] of value.pages.entries()){
        const data=item.dataUrl||item.image;
        if(typeof data!=='string')throw new Error('组图页面缺少图片');
        const image=await decode(data);
        const page=makeDoc(image,data,null,item.id||uid());
        if(ids.has(page.id))throw new Error('组图项目页面编号重复');
        ids.add(page.id);
        page.name=item.name||('页面 '+(index+1));pages.push(page);
      }
      releaseVideo();agentBound=true;
      doc=pages.find(page=>page.id===value.activeId)||pages[0];
      session={kind:'set',name:value.name||'组图',...imageBounds(doc),pages,activeId:doc.id,
        editablePages:value.editablePages===true,groupNotes:(value.groupNotes||[]).map((note,index)=>({id:note.id||uid(),text:String(note.text||'')})).filter(note=>note.text.trim())};
      activate();detect(doc);
    },
    async loadAgentSetProject(value,{editablePages=false}={}) {
      if(session)throw new Error('当前页面已有素材，请为批注会话打开新页面');
      if(!value||value.schemaVersion!=='edithere-web-project-1'||value.kind!=='set')throw new Error('组图草稿格式不支持');
      await importJSON({name:value.name||'组图',size:JSON.stringify(value).length,text:async()=>JSON.stringify(value)});
      agentBound=true;session.editablePages=editablePages;refresh();
    },
    async loadAgentSetFeedback(value) {
      if(session)throw new Error('当前页面已有素材，请为批注会话打开新页面');
      const pages=[];
      for(const item of value.pages){
        const saved=value.feedback.pages.find(page=>page.id===item.id);
        const page=saved?await docFromFeedback({...saved.feedback,image:I.descriptor(item.image,'embedded','page.png')},saved.width,saved.height,null,item.id):makeDoc(await decode(item.image),item.image,null,item.id);
        page.name=item.name;pages.push({...serializedDoc(page),width:page.image.naturalWidth,height:page.image.naturalHeight});
      }
      await importJSON({name:value.name,size:0,text:async()=>JSON.stringify({schemaVersion:'edithere-web-project-1',tool:'EditHere Web',savedAt:new Date().toISOString(),kind:'set',name:value.name,width:pages[0].width,height:pages[0].height,pages,groupNotes:value.feedback.groupNotes.map(note=>({id:uid(),text:note.text}))})});
      agentBound=true;refresh();
    },
    async addAgentPages(items) {
      if(!isSet()&&!emptyAgentSet)throw new Error('当前不是组图会话');
      const pages=[],known=new Set(session?.pages.map(page=>page.id));
      for(const item of items||[]){
        const data=item&&(item.dataUrl||item.image);
        if(typeof data!=='string'||known.has(item.id))continue;
        checkPageCount(known.size+1);
        const image=await decode(data);
        const page=makeDoc(image,data,null,item.id||uid());
        known.add(page.id);
        page.name=item.name||nextPageName();pages.push(page);
      }
      if(!pages.length||!agentBound||document.body.dataset.agentLocked==='true')return;
      if(!session)startSet(pages);
      else {
        checkPageCount(session.pages.length+pages.length);
        session.pages.push(...pages);
        // An open note, drag or paste must finish against its original page.
        if(drag||pan||busy||document.querySelector('dialog[open]')){renderPages();updateMediaMeta();}
        else selectPage(pages.at(-1).id,{publish:false});
      }
      changed();notify('收到新截图：'+pages.map(page=>pageDisplayName(page)).join('、'));
    },
    feedbackForDsh() {
      if(isSet())return {feedback:clone(feedback('embedded',false,true)),annotated:annotatedPageExports()};
      if(session?.kind==='image'){
        requireValidFeedbackNotes();
        if(!hasContent(doc))throw new Error('还没有批注：请先在画面上添加意见');
        const exportedAt=new Date().toISOString(),page=session.document,name=page.name||session.name;
        const value=F.exportSet({name:session.name,
          pageIndex:[{id:page.id,name,width:page.image.naturalWidth,height:page.image.naturalHeight}],
          pages:[{id:page.id,name,width:page.image.naturalWidth,height:page.image.naturalHeight,feedback:exportDoc(page,true,exportedAt)}],
          groupNotes:[]},exportedAt);
        return {feedback:value,annotated:[{id:page.id,index:1,name,dataUrl:annotatedCanvas(page).toDataURL('image/png')}]};
      }
      throw new Error('当前不是可提交的图片或组图会话');
    },
    async loadAgentProject(value) {
      if(!value.project||value.project.kind!=='image'||value.project.document?.image!==value.image)throw new Error('批注草稿与会话原图不匹配');
      if(value.capture){F.validateCapture(value.capture);if(value.project.document.capture&&F.serialize(value.project.document.capture)!==F.serialize(value.capture))throw new Error('批注草稿与会话页面信息不匹配');value={...value,project:{...value.project,document:{...value.project.document,capture:clone(value.capture)}}};}
      await importJSON({name:value.name||value.project.name,size:JSON.stringify(value.project).length,text:async()=>JSON.stringify(value.project)});
      agentBound=true;agentOptions={imageMode:value.imageMode??'file',preview:value.preview??false,outputFileName:value.outputFileName};
    },
    async loadAgentFeedback(value) {
      if(value.capture){F.validateCapture(value.capture);if(value.feedback?.capture&&F.serialize(value.feedback.capture)!==F.serialize(value.capture))throw new Error('反馈与会话页面信息不匹配');value={...value,feedback:{...value.feedback,capture:clone(value.capture)}};}
      const descriptor=value.feedback?.image;
      if(descriptor&&typeof descriptor==='object')I.verify(descriptor,value.image);else if(descriptor!==value.image)throw new Error('反馈与会话原图不匹配');
      const complete={...value.feedback,image:typeof descriptor==='object'?I.descriptor(value.image,'embedded','feedback.png',{devicePixelRatio:descriptor.devicePixelRatio}):value.image};
      await importJSON({name:value.name,size:JSON.stringify(complete).length,text:async()=>JSON.stringify(complete)});
      const metadata=F.imageMetadata(value.feedback);
      feedbackStamp={session,metadata,snapshot:clone(value.feedback)};
      exportCache=null;
      agentBound=true;agentOptions={imageMode:value.imageMode??'file',preview:value.preview??false,outputFileName:value.outputFileName};
    },
    project() {if(!session)throw new Error('请先打开素材');return clone(project());},
    projectRevision() {return projectRevision;},
    onProjectChange(listener) {projectListeners.add(listener);return ()=>projectListeners.delete(listener);},
    markAgentDraftSaved(revision) {if(revision===projectRevision)dirty=false;},
    feedback() {return clone(feedback(agentOptions.imageMode,agentOptions.preview,true));},
    feedbackSubmission() {
      if(isSet()){
        const layers=session.pages.filter(page=>page.embeddedImages?.length);
        return {feedback:clone(feedback('embedded',layers.length>0,true)),
          ...(layers.length?{pagePreviews:layers.map(page=>({id:page.id,dataUrl:annotatedData(page)}))}:{})};
      }
      const preview=agentOptions.preview||!!session.document?.embeddedImages?.length;
      return {feedback:clone(feedback(agentOptions.imageMode,preview,true)),...(preview?{previewDataUrl:annotatedData(session.document)}:{})};
    },
    notify,
    canCancel() {return !dirty||confirm('取消这次 AI 批注会话？当前编辑仍会保留在页面中，可保存项目。');},
    releaseAgent() {agentBound=false;emptyAgentSet=null;syncSetOwnership();renderPages();},
    completedAgent() {
      dirty=false;document.body.dataset.agentState='completed';
      $('workspace').inert=true;$('open').disabled=true;
      globalThis.EditHereChrome?.syncGeometry(null);
    }
  };
})();
