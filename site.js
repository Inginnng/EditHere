(() => {
  'use strict';
  const root = document.documentElement;
  if (root.hasAttribute('data-root') && /^zh/i.test(navigator.language)) {
    location.replace('./zh/' + location.search + location.hash);
    return;
  }
  const zh = root.lang.startsWith('zh'), lang = zh ? 'zh' : 'en';
  const tr = (cn, en) => zh ? cn : en;
  const $ = id => document.getElementById(id);
  const lab = $('demo'), stage = $('stage'), shop = $('shop'), hint = $('hint'), input = $('input');
  const start = { x:60, y:426 }, initial = hint.textContent;
  const state = { ...start, orange:false, notes:[], mode:'drag', preview:false };
  let gesture, pending, editing = -1;
  const clamp = (n,min,max) => Math.max(min,Math.min(n,max));
  const absolute = e => {
    const rect=stage.getBoundingClientRect();
    return { x: Math.round(clamp((e.clientX-rect.left)*1000/rect.width,0,1000)), y: Math.round(clamp((e.clientY-rect.top)*600/rect.height,0,600)) };
  };
  function place(el, rect) {
    el.style.left=rect.x/10+'%'; el.style.top=rect.y/6+'%';
    if ('width' in rect) {el.style.width=rect.width/10+'%'; el.style.height=rect.height/6+'%';}
  }
  function area(a,b) {
    return {x:Math.min(a.x,b.x),y:Math.min(a.y,b.y),width:Math.abs(a.x-b.x),height:Math.abs(a.y-b.y)};
  }
  function render() {
    const dx=state.x-start.x,dy=state.y-start.y, moved=!!(dx||dy);
    const changed=moved||state.orange||state.notes.length>0;
    place(shop,state);
    lab.dataset.mode=state.mode;
    lab.classList.toggle('preview',state.preview);
    lab.classList.toggle('active',changed||!!gesture);
    shop.classList.toggle('matched',state.orange);
    shop.disabled=state.preview||state.mode==='region';
    stage.querySelector('.old').hidden=!moved;
    const line=stage.querySelector('line');
    line.setAttribute('x2',state.x+117);line.setAttribute('y2',state.y+38);
    for (const name of ['drag','region']) $(name).setAttribute('aria-pressed',String(state.mode===name&&!state.preview));
    $('color').setAttribute('aria-pressed',String(state.orange));
    $('preview').setAttribute('aria-pressed',String(state.preview));
    $('preview').lastChild.nodeValue=state.preview?tr('返回编辑','Edit'):tr('预览效果','Preview');
    if(state.preview) hint.textContent=tr('本地预览仅显示位置和配色，文字批注见反馈。','Local preview shows position and color. See feedback for notes.');
    else if(state.mode==='region') hint.textContent=tr('在图上拖出一个框，写下修改意见。','Draw a rectangle and add a note.');
    else if(changed) {
      const parts=[];
      if(moved) parts.push('Δx '+dx+' · Δy '+dy+' px');
      if(state.orange) parts.push(tr('已换橙色','Orange button'));
      if(state.notes.length) parts.push(state.notes.length+tr(' 条批注',state.notes.length===1?' note':' notes'));
      hint.textContent=parts.join(' / ');
    } else hint.textContent=initial;
  }
  function notes() {
    const layer=$('marks'); layer.replaceChildren();
    state.notes.forEach((n,i)=>{
      const item=document.createElement('div'), btn=document.createElement('button');
      item.className='mark';place(item,n);btn.textContent=i+1;btn.title=n.text;
      btn.setAttribute('aria-label',tr('编辑批注 ','Edit note ')+(i+1)+' '+n.text);
      btn.onclick=()=>openNote(n,i);item.append(btn);layer.append(item);
    });
  }
  function mode(name){state.mode=name;state.preview=false;render();}
  $('drag').onclick=()=>mode('drag');
  $('region').onclick=()=>mode('region');
  $('color').onclick=()=>{state.orange=!state.orange;render()};
  $('preview').onclick=()=>{state.preview=!state.preview;render()};
  $('reset').onclick=()=>{gesture=null;Object.assign(state,start,{orange:false,notes:[],preview:false,mode:'drag'});$('selection').hidden=true;notes();render()};
  function move(x,y){state.x=clamp(x,15,751);state.y=clamp(y,15,509);render()}
  stage.addEventListener('pointerdown',e=>{
    if(!e.isPrimary||e.button!==0||state.preview||gesture||e.target.closest('#marks button'))return;
    if(state.mode==='drag'&&!e.target.closest('#shop'))return;
    e.preventDefault(); const from=absolute(e);
    gesture={id:e.pointerId,from,mode:state.mode,x:state.x,y:state.y,dragged:false};
    stage.setPointerCapture(e.pointerId);
    if(state.mode==='region'){place($('selection'),area(from,from));$('selection').hidden=false;}
    render();
  });
  function track(e) {
    if(!gesture||e.pointerId!==gesture.id)return;
    const p=absolute(e),dx=p.x-gesture.from.x,dy=p.y-gesture.from.y;
    if(Math.abs(dx)+Math.abs(dy)>6)gesture.dragged=true;
    if(gesture.mode==='region')place($('selection'),area(gesture.from,p));
    else if(gesture.dragged)move(gesture.x+dx,gesture.y+dy);
  }
  stage.addEventListener('pointermove',track);
  stage.addEventListener('pointerup',e=>{
    if(!gesture||e.pointerId!==gesture.id)return;
    track(e);const g=gesture;gesture=null;
    if(stage.hasPointerCapture(e.pointerId))stage.releasePointerCapture(e.pointerId);
    if(g.mode==='drag'){if(!g.dragged)state.orange=!state.orange;render();return}
    const rect=area(g.from,absolute(e));
    if(rect.width<10||rect.height<10){$('selection').hidden=true;hint.textContent=tr('框选范围太小，请按住并拖动。','Hold and drag to draw a larger box.');return;}
    openNote(rect,-1);
  });
  function cancel(e){
    if(!gesture||e.pointerId!==gesture.id)return;
    const {x,y}=gesture;gesture=null;$('selection').hidden=true;move(x,y);
  }
  stage.addEventListener('lostpointercapture',cancel);
  stage.addEventListener('pointercancel',cancel);
  shop.addEventListener('keydown',e=>{
    const d=e.shiftKey?25:5,delta={ArrowLeft:[-d,0],ArrowRight:[d,0],ArrowDown:[0,d],ArrowUp:[0,-d]}[e.key];
    if(delta){e.preventDefault();move(state.x+delta[0],state.y+delta[1]);}
  });
  shop.addEventListener('click',e=>{if(e.detail===0){state.orange=!state.orange;render()}});
  function openNote(rect,i) {
    pending=rect;editing=i;input.value=rect.text||'';input.setCustomValidity('');$('remove').hidden=i<0;
    $('note').showModal();input.focus();
  }
  $('note').onclose=()=>{$('selection').hidden=true;pending=null;render()};
  input.oninput=()=>input.setCustomValidity('');
  $('note-form').onsubmit=e=>{
    e.preventDefault();const text=input.value.trim();
    if(!text){input.setCustomValidity(tr('请输入批注内容。','Please enter a note.'));input.reportValidity();return;}
    const next={...pending,text};
    if(editing<0)state.notes.push(next);else state.notes[editing]=next;
    notes();$('note').close();mode('drag');
  };
  $('remove').onclick=()=>{if(editing>=0)state.notes.splice(editing,1);notes();$('note').close();mode('drag')};
  document.querySelectorAll('[data-close]').forEach(btn=>btn.onclick=()=>btn.closest('dialog').close());
  $('show').onclick=()=>{
    const summary=[],{x,y,orange}=state;
    if(x!==start.x||y!==start.y)summary.push(tr('移动「立即购买」按钮','Move “Shop now”')+' ('+start.x+', '+start.y+') → ('+x+', '+y+') px.');
    if(orange)summary.push(tr('将购买按钮改为耳机同款橙色 #FF691B。','Match the button to the orange headphones (#FF691B).'));
    state.notes.forEach(n=>summary.push('['+n.x+', '+n.y+' · '+n.width+' × '+n.height+' px] '+n.text));
    $('output').textContent=summary.length?[tr('SONO 商品页 · 1000 × 600 px，坐标原点在左上角。','SONO product page · 1000 × 600 px, coordinates from the top left.'),...summary.map((s,i)=>(i+1)+'. '+s)].join('\n\n'):tr('还没有修改。试着拖动按钮，或框选某个区域添加批注。','No changes yet. Drag the button or draw a box and add a note.');
    $('copy-output').hidden=!summary.length;
    $('result').showModal();
  };
  const timers=new WeakMap();
  for (const id of ['output','setup']) {
    const button=$('copy-'+id),label=button.lastChild.nodeValue;
    button.onclick=async()=>{
      const el=$(id);
      try{await navigator.clipboard.writeText(el.textContent);button.lastChild.nodeValue=tr('已复制','Copied');}
      catch{const r=document.createRange();r.selectNodeContents(el);const sel=window.getSelection();sel.removeAllRanges();sel.addRange(r);button.lastChild.nodeValue=tr('请手动复制','Copy selection');}
      clearTimeout(timers.get(button));timers.set(button,setTimeout(()=>button.lastChild.nodeValue=label,2250));
    };
  }
  const film=$('film'),motion=$('motion'),buttons=[...document.querySelectorAll('.case')];
  let playing=false,selected='layout',manual=false;
  function showCase(name,animate) {
    const btn=buttons.find(b=>b.dataset.case===name);if(!btn)return;
    selected=name;playing=animate;
    buttons.forEach(b=>b.setAttribute('aria-pressed',String(b===btn)));
    film.alt=btn.querySelector('span').textContent;
    film.src=film.dataset.base+name+'-'+lang+(animate?'':'-still')+'.webp';
    motion.textContent=animate?tr('显示静帧','Show still'):tr('播放实录','Play demo');
  }
  const reduced=matchMedia('(prefers-reduced-motion: reduce)').matches;
  const hash=location.hash.slice(1);
  if(buttons.some(b=>b.id===hash))showCase(hash.slice(5),false);
  buttons.forEach(btn=>btn.onclick=()=>{manual=true;showCase(btn.dataset.case,!reduced);history.replaceState(null,'','#'+btn.id)});
  motion.onclick=()=>{manual=true;showCase(selected,!playing)};
  if('IntersectionObserver' in window&&!reduced) {
    const observer=new IntersectionObserver(list=>{
      if(list[0].isIntersecting){if(!manual)showCase(selected,true);observer.disconnect();}
    },{threshold:.23});observer.observe(film);
  }
  render();
})();
