/* Workspace chrome shared by the offline editor and embedded panels. */
(() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const geometryToggle = $('geometry-toggle'), geometry = $('geometry');
  let geometryKey = null;
  function placeGeometry() {
    if (geometry.hidden) return;
    const anchor = geometryToggle.getBoundingClientRect(), popup = geometry.getBoundingClientRect(), gap = 7, edge = 10;
    const bottom = Math.min(innerHeight - edge, document.querySelector('.tools').getBoundingClientRect().top - gap);
    const top = anchor.bottom + gap + popup.height <= bottom ? anchor.bottom + gap : anchor.top - gap - popup.height;
    geometry.style.left = Math.max(edge, Math.min(anchor.right - popup.width, innerWidth - popup.width - edge)) + 'px';
    geometry.style.top = Math.max(edge, Math.min(top, bottom - popup.height)) + 'px';
  }
  function setGeometry(open) {
    geometry.hidden = !open || geometryToggle.disabled;
    geometryToggle.setAttribute('aria-expanded', String(!geometry.hidden));
    if (!geometry.hidden) {
      $('geometry-details').open = true;
      placeGeometry();
    }
  }
  geometryToggle.onclick = () => setGeometry(geometry.hidden);
  $('geometry-close').onclick = () => { setGeometry(false); geometryToggle.focus(); };
  new ResizeObserver(placeGeometry).observe(geometry);
  new ResizeObserver(placeGeometry).observe(document.querySelector('.sidebar'));
  window.addEventListener('resize', placeGeometry);
  window.addEventListener('edithere:layout', placeGeometry);
  document.addEventListener('pointerdown', event => {
    if (!event.target.closest('#geometry,#geometry-toggle')) setGeometry(false);
  });
  $('component-note').addEventListener('click', () => setGeometry(false));
  let manuallyChosen = false;
  const compact = matchMedia('(max-width: 899px), (max-aspect-ratio: 6/5)');
  function setInspector(open) {
    if (!open) setGeometry(false);
    document.body.dataset.inspectorOpen = String(open);
    $('inspect-toggle').setAttribute('aria-expanded', String(open));
    $('inspect-toggle').setAttribute('aria-label', open ? '收起修改意见' : '显示修改意见');
    window.dispatchEvent(new Event('edithere:layout'));
  }
  setInspector(!compact.matches);
  $('inspect-toggle').onclick = () => { manuallyChosen = true; setInspector(document.body.dataset.inspectorOpen !== 'true'); };
  $('panel-close').onclick = () => { manuallyChosen = true; setInspector(false); };
  compact.addEventListener('change', () => { if (!manuallyChosen) setInspector(!compact.matches); });
  globalThis.EditHereChrome = {
    syncGeometry(key, hasSelection = Boolean(key)) {
      if (key !== geometryKey || !key) setGeometry(false);
      geometryKey = key;
      geometryToggle.disabled = !key;
      geometryToggle.title = hasSelection ? '调整选中组件的布局' : key ? '恢复当前画面的所有组件' : '选中组件后调整布局';
      placeGeometry();
    },
    refreshCount(count) {
      $('inspect-count').textContent = count;
      $('inspect-count').hidden = !count;
      $('inspect-toggle').title = count ? '修改意见 · ' + count : '修改意见';
    },
    revealNote(id, focus = false) {
      setInspector(true);
      requestAnimationFrame(() => {
        if (!id) return;
        const note = $('notes').querySelector('[data-note="' + CSS.escape(id) + '"]');
        if (focus) note?.focus({ preventScroll: true });
        note?.scrollIntoView({ block: 'nearest' });
      });
    }
  };
  function syncTheme() {
    const dark = document.documentElement.dataset.theme === 'dark';
    $('theme-toggle').querySelector('use').setAttribute('href', dark ? '#i-sun' : '#i-moon');
    $('theme-toggle').setAttribute('aria-label', dark ? '切换浅色主题' : '切换深色主题');
    $('theme-toggle').title = dark ? '切换浅色主题' : '切换深色主题';
    $('theme-toggle').setAttribute('aria-pressed', String(dark));
  }
  $('theme-toggle').onclick = () => {
    document.documentElement.dataset.theme = document.documentElement.dataset.theme === 'dark' ? 'light' : 'dark';
    syncTheme();
  };
  // MCP hosts can change theme after opening the view.
  new MutationObserver(syncTheme).observe(document.documentElement, { attributes:true, attributeFilter:['data-theme'] });
  syncTheme();
  $('help').onclick = () => $('help-dialog').showModal();
  $('fit-icon').onclick = () => $('fit').click();
  function fitHeader() {
    const header = document.querySelector('.header');
    // Equal side tracks keep zoom at the screen center as the feedback label changes.
    const [brand, controls, actions] = header.children;
    for (const density of ['regular', 'compact', 'icons', 'tight']) {
      document.body.dataset.headerDensity = density;
      const side = Math.max(brand.offsetWidth, actions.offsetWidth);
      const gap = parseFloat(getComputedStyle(header).columnGap);
      const middle = controls.scrollWidth + controls.offsetWidth - controls.clientWidth;
      if (controls.offsetWidth ? 2 * (side + gap) + middle <= header.clientWidth + .5 :
          brand.offsetWidth + actions.offsetWidth + 2 * gap <= header.clientWidth) break;
    }
    window.dispatchEvent(new Event('edithere:layout'));
  }
  const headerObserver = new ResizeObserver(fitHeader);
  for (const element of document.querySelectorAll('.header,.header>*')) headerObserver.observe(element);
  new MutationObserver(fitHeader).observe($('workspace'), { attributes:true, attributeFilter:['hidden'] });
  const utilityToggle = $('utility-toggle');
  utilityToggle.onclick = () => utilityToggle.setAttribute('aria-expanded', String(utilityToggle.getAttribute('aria-expanded') !== 'true'));
  document.addEventListener('click', event => {
    if (!event.target.closest('.utility-dock') || event.target.closest('.utility-actions button')) utilityToggle.setAttribute('aria-expanded', 'false');
  });
  document.addEventListener('keydown', event => {
    if (event.key === 'Escape') {
      utilityToggle.setAttribute('aria-expanded', 'false');
      if (!geometry.hidden) { setGeometry(false); geometryToggle.focus(); }
    }
  });
  new ResizeObserver(() => {
    document.documentElement.style.setProperty('--tools-height', document.querySelector('.tools').getBoundingClientRect().height + 'px');
    window.dispatchEvent(new Event('edithere:layout'));
  }).observe(document.querySelector('.tools'));
  new ResizeObserver(() => {
    document.documentElement.style.setProperty('--strip-height', $('set-bar').getBoundingClientRect().height + 'px');
  }).observe($('set-bar'));
  new ResizeObserver(() => {
    document.documentElement.style.setProperty('--video-panel-height', $('video-controls').getBoundingClientRect().height + 'px');
    window.dispatchEvent(new Event('edithere:layout'));
  }).observe($('video-controls'));
})();
