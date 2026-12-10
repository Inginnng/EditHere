const MiB = 1024 * 1024;
const limits = { count: 32, bytes: 8 * MiB, totalBytes: 24 * MiB, side: 4096, pixels: 8000000, totalPixels: 24000000 };
const pngPrefix = 'data:image/png;base64,';
const handles = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'];
const clamp = (n, min, max) => Math.min(Math.max(n, min), max);
const widthOf = (r) => r.x2 - r.x1;
const heightOf = (r) => r.y2 - r.y1;
const boundedRect = (x, y, w, h, bounds) => {
  const x1 = clamp(x, 0, bounds.width - w), y1 = clamp(y, 0, bounds.height - h);
  return { x1, y1, x2: Math.min(bounds.width, x1 + w), y2: Math.min(bounds.height, y1 + h) };
};
const contains = (r, p) => p.x >= r.x1 && p.x <= r.x2 && p.y >= r.y1 && p.y <= r.y2;
const move = (r, dx, dy, bounds) => boundedRect(r.x1 + dx, r.y1 + dy, widthOf(r), heightOf(r), bounds);

function placements(images, point, bounds) {
  const sizes = images.map(({ naturalWidth, naturalHeight }) => {
    const scale = Math.min(1, bounds.width * .35 / naturalWidth, bounds.height * .35 / naturalHeight);
    return { w: naturalWidth * scale, h: naturalHeight * scale };
  });
  const stepX = Math.min(24, (bounds.width - Math.max(...sizes.map(s => s.w))) / Math.max(1, sizes.length - 1));
  const stepY = Math.min(24, (bounds.height - Math.max(...sizes.map(s => s.h))) / Math.max(1, sizes.length - 1));
  const x = clamp(point.x, Math.max(...sizes.map((s, i) => s.w / 2 - i * stepX)),
    bounds.width - Math.max(...sizes.map((s, i) => s.w / 2 + i * stepX)));
  const y = clamp(point.y, Math.max(...sizes.map((s, i) => s.h / 2 - i * stepY)),
    bounds.height - Math.max(...sizes.map((s, i) => s.h / 2 + i * stepY)));
  return sizes.map(({ w, h }, i) => boundedRect(x + i * stepX - w / 2, y + i * stepY - h / 2, w, h, bounds));
}

function resize(image, handle, dx, dy, bounds, preserveRatio) {
  const r = image.rect;
  const x = handle.includes('w') ? -1 : handle.includes('e') ? 1 : 0;
  const y = handle.includes('n') ? -1 : handle.includes('s') ? 1 : 0;
  const anchorX = x < 0 ? r.x2 : x > 0 ? r.x1 : (r.x1 + r.x2) / 2;
  const anchorY = y < 0 ? r.y2 : y > 0 ? r.y1 : (r.y1 + r.y2) / 2;
  const maxW = x < 0 ? anchorX : x > 0 ? bounds.width - anchorX : 2 * Math.min(anchorX, bounds.width - anchorX);
  const maxH = y < 0 ? anchorY : y > 0 ? bounds.height - anchorY : 2 * Math.min(anchorY, bounds.height - anchorY);
  let w = clamp(widthOf(r) + x * dx, Math.min(1, maxW), maxW);
  let h = clamp(heightOf(r) + y * dy, Math.min(1, maxH), maxH);
  if (preserveRatio && (dx || dy)) {
    const ratio = image.naturalWidth / image.naturalHeight;
    const limit = Math.min(maxW, maxH * ratio);
    const proposed = x && (!y || Math.abs(dx) >= Math.abs(dy * ratio)) ? w : h * ratio;
    w = clamp(proposed, Math.min(Math.max(1, ratio), limit), limit);
    h = Math.min(maxH, w / ratio);
  }
  return boundedRect(anchorX - w * (1 - x) / 2, anchorY - h * (1 - y) / 2, w, h, bounds);
}

function cropImage(image, crop) {
  const r = image.rect;
  const x1 = Math.max(r.x1, crop.x1), y1 = Math.max(r.y1, crop.y1);
  const x2 = Math.min(r.x2, crop.x2), y2 = Math.min(r.y2, crop.y2);
  if (x2 <= x1 || y2 <= y1) return [];
  const source = sourceRect(image);
  const sx = (x) => source.x1 + (x - r.x1) / widthOf(r) * widthOf(source);
  const sy = (y) => source.y1 + (y - r.y1) / heightOf(r) * heightOf(source);
  const clipped = x1 !== r.x1 || y1 !== r.y1 || x2 !== r.x2 || y2 !== r.y2;
  return [{
    ...image,
    rect: { x1: x1 - crop.x1, y1: y1 - crop.y1, x2: x2 - crop.x1, y2: y2 - crop.y1 },
    ...(clipped ? { sourceRect: { x1: sx(x1), y1: sy(y1), x2: sx(x2), y2: sy(y2) } } : {}),
  }];
}

function sourceRect(image) {
  return image.sourceRect ?? { x1: 0, y1: 0, x2: image.naturalWidth, y2: image.naturalHeight };
}

function draw(ctx, image, bitmap) {
  const s = sourceRect(image), r = image.rect;
  ctx.drawImage(bitmap, s.x1, s.y1, widthOf(s), heightOf(s), r.x1, r.y1, widthOf(r), heightOf(r));
}

const looksLikeImage = (file) => !file.type.startsWith('video/') &&
  !/\.(?:edithere|edithere-web|json|zip|mp4|mov|mkv|webm|avi|m4v|wmv|mpg|mpeg|og[gv]|ts|mts|m2ts)$/i.test(file.name) &&
  (/^image\//i.test(file.type) || /\.(?:png|jpe?g|webp|gif|bmp|avif|ico|svg|tiff?|heic|heif)$/i.test(file.name));
const validSize = (w, h) => Number.isInteger(w) && Number.isInteger(h) && w > 0 && h > 0 &&
  w <= limits.side && h <= limits.side && w * h <= limits.pixels;
const pngBytes = (url) => (url.length - pngPrefix.length) / 4 * 3 -
  (url.endsWith('==') ? 2 : url.endsWith('=') ? 1 : 0);

function checkBudget(images) {
  if (images.length > limits.count ||
      images.reduce((sum, image) => sum + pngBytes(image.dataUrl), 0) > limits.totalBytes ||
      images.reduce((sum, image) => sum + image.naturalWidth * image.naturalHeight, 0) > limits.totalPixels) {
    throw new Error('Embedded image limit exceeded.');
  }
}

const bitmaps = new Map();
async function bitmap(image) {
  let pending = bitmaps.get(image.dataUrl);
  if (!pending) {
    const element = new Image();
    element.src = image.dataUrl;
    pending = element.decode().then(() => {
      if (element.naturalWidth !== image.naturalWidth || element.naturalHeight !== image.naturalHeight) {
        throw new Error('Embedded image dimensions differ.');
      }
      return element;
    }).catch(error => {
      bitmaps.delete(image.dataUrl);
      throw error;
    });
  }
  bitmaps.delete(image.dataUrl);
  bitmaps.set(image.dataUrl, pending);
  if (bitmaps.size > 8) bitmaps.delete(bitmaps.keys().next().value);
  return pending;
}

async function readFiles(files, existing = []) {
  if (files.length + existing.length > limits.count || files.some(file => file.size > limits.bytes) ||
      files.reduce((sum, file) => sum + file.size, 0) > limits.totalBytes) throw new Error('Embedded image limit exceeded.');
  const result = [];
  for (const file of files) {
    const url = URL.createObjectURL(file);
    const element = new Image();
    try {
      element.src = url;
      await element.decode();
      const { naturalWidth, naturalHeight } = element;
      if (!validSize(naturalWidth, naturalHeight)) throw new Error('Embedded image dimensions exceed the limit.');
      const canvas = document.createElement('canvas');
      canvas.width = naturalWidth;
      canvas.height = naturalHeight;
      let dataUrl;
      try {
        canvas.getContext('2d').drawImage(element, 0, 0);
        dataUrl = canvas.toDataURL('image/png');
      } finally {
        canvas.width = canvas.height = 0;
      }
      if (!dataUrl.startsWith(pngPrefix) || pngBytes(dataUrl) > limits.bytes) throw new Error('Embedded PNG exceeds the limit.');
      const id = globalThis.crypto?.randomUUID?.() ?? `embedded-${Date.now()}-${Math.random().toString(36).slice(2)}`;
      result.push({ id, name: file.name.trim().slice(0, 255) || 'Image', mimeType: 'image/png', naturalWidth, naturalHeight, dataUrl });
      checkBudget([...existing, ...result]);
    } finally {
      URL.revokeObjectURL(url);
    }
  }
  return result;
}

function feedback(images, { width, height }) {
  return images.map(({ id, name, naturalWidth, naturalHeight, rect, sourcePath }) => ({
    id, name, naturalWidth, naturalHeight, rect,
    relativeRect: { x1: rect.x1 / width, y1: rect.y1 / height, x2: rect.x2 / width, y2: rect.y2 / height },
    ...(sourcePath ? { sourcePath } : {}),
  }));
}

function watchDrop({ zone, labels, onEmbed, onOpen, emptyOverlay }) {
  let depth = 0, dismissed = false, overlay;
  const hide = () => {
    overlay?.remove();
    overlay = undefined;
    if (emptyOverlay) emptyOverlay.hidden = true;
  };
  const clear = () => { depth = 0; dismissed = false; hide(); };
  const filesOnly = (event) => Array.from(event.dataTransfer?.types ?? []).includes('Files');
  const inZone = (r, e) => e.clientX >= r.left && e.clientX < r.right && e.clientY >= r.top && e.clientY < r.bottom;
  const position = (element, x, y, width, height) => Object.assign(element.style, {
    left: x + 'px', top: y + 'px', width: width + 'px', height: height + 'px',
  });
  const update = (event) => {
    if (!filesOnly(event)) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = 'copy';
    const target = zone();
    if (dismissed || !target) {
      hide();
      if (emptyOverlay && !dismissed) emptyOverlay.hidden = false;
      return;
    }
    const files = Array.from(event.dataTransfer.files);
    const items = Array.from(event.dataTransfer.items).filter(item => item.kind === 'file');
    const images = files.length ? files.every(looksLikeImage) : items.length && items.every(item => item.type.startsWith('image/'));
    if (!images) { hide(); return; }

    if (!overlay) {
      overlay = document.createElement('div');
      overlay.className = 'image-drop-overlay';
      overlay.setAttribute('aria-hidden', 'true');
      for (const name of ['embed', 'top', 'right', 'bottom', 'left', 'aim']) {
        const item = document.createElement('div');
        item.className = 'image-drop-' + name;
        if (name !== 'aim') item.classList.add('image-drop-zone');
        overlay.append(item);
      }
      document.body.append(overlay);
    }
    const [embed, top, right, bottom, left, aim] = overlay.children;
    const r = target.bounds ?? target.area.getBoundingClientRect(), image = target.canvas.getBoundingClientRect();
    const x = Math.max(0, r.left), y = Math.max(0, r.top);
    const w = Math.min(innerWidth, r.right) - x, h = Math.min(innerHeight, r.bottom) - y;
    if (w <= 0 || h <= 0) { hide(); return; }
    const active = inZone(r, event) && !event.altKey;
    position(embed, x, y, w, h);
    const areas = [[top,0,0,innerWidth,y],[right,x+w,y,innerWidth-x-w,h],
      [bottom,0,y+h,innerWidth,innerHeight-y-h],[left,0,y,x,h]];
    const outside = areas.find(([, a, b, c, d]) => inZone({left:a,top:b,right:a+c,bottom:b+d}, event));
    const label = outside ?? areas.reduce((best, item) => item[3] * item[4] > best[3] * best[4] ? item : best);
    for (const area of areas) {
      const [item, a, b, c, d] = area;
      position(item, a, b, c, d);
      item.classList.toggle('is-active', !active);
      item.textContent = area === label ? labels().page : '';
    }
    embed.textContent = labels().embed;
    embed.classList.toggle('is-active', active);
    const aimLeft = Math.max(x, image.left), aimRight = Math.min(x + w, image.right);
    const aimTop = Math.max(y, image.top), aimBottom = Math.min(y + h, image.bottom);
    aim.hidden = !active || aimRight <= aimLeft || aimBottom <= aimTop;
    if (!aim.hidden) position(aim,
      clamp(event.clientX, aimLeft, aimRight) - 9, clamp(event.clientY, aimTop, aimBottom) - 9, 18, 18);
  };
  const enter = (event) => { if (filesOnly(event)) { depth++; update(event); } };
  const leave = (event) => {
    depth = Math.max(0, depth - 1);
    if (depth === 0 || !event.relatedTarget &&
        (event.target === document.documentElement || event.clientX <= 0 || event.clientY <= 0 ||
         event.clientX >= innerWidth || event.clientY >= innerHeight)) clear();
  };
  const drop = (event) => {
    const files = Array.from(event.dataTransfer?.files ?? []);
    if (!files.length) { clear(); return; }
    event.preventDefault();
    const target = zone();
    const embed = !event.altKey && target && inZone(target.bounds ?? target.area.getBoundingClientRect(), event) && files.every(looksLikeImage);
    const cancelled = dismissed;
    clear();
    if (cancelled) return;
    if (embed) onEmbed(files, event, target);
    else onOpen(files);
  };
  const key = (event) => {
    if (event.key !== 'Escape' || (!depth && !overlay && emptyOverlay?.hidden !== false)) return;
    dismissed = true;
    hide();
    event.preventDefault();
    event.stopImmediatePropagation();
  };
  const listeners = [['dragenter', enter], ['dragover', update], ['dragleave', leave],
    ['drop', drop], ['keydown', key, true], ['blur', clear]];
  for (const [type, listener, capture] of listeners) window.addEventListener(type, listener, capture);
  return () => {
    clear();
    for (const [type, listener, capture] of listeners) window.removeEventListener(type, listener, capture);
  };
}

const embeddedImages = { handles, placements, contains, move, resize, cropImage, sourceRect, draw,
  looksLikeImage, readFiles, bitmap, checkBudget, feedback, watchDrop };
export default embeddedImages;
