import '../web/src/image-format.js';

const imageFormat = globalThis.EditHereImage;
const { limits, validSize, mimeOf, headerDimensions } = imageFormat;
const maxImages = 32;
const handles = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'];
const resizeCursors = ['nwse-resize', 'ns-resize', 'nesw-resize', 'ew-resize'];
const clamp = (n, min, max) => Math.min(Math.max(n, min), max);
const widthOf = (r) => r.x2 - r.x1;
const heightOf = (r) => r.y2 - r.y1;
const boundedRect = (x, y, w, h, bounds) => {
  const x1 = clamp(x, 0, bounds.width - w), y1 = clamp(y, 0, bounds.height - h);
  return { x1, y1, x2: Math.min(bounds.width, x1 + w), y2: Math.min(bounds.height, y1 + h) };
};
const center = (r) => ({ x: (r.x1 + r.x2) / 2, y: (r.y1 + r.y2) / 2 });
const radians = (angle = 0) => angle * Math.PI / 180;
const rotate = (x, y, angle) => {
  const t = radians(angle);
  return { x: x * Math.cos(t) - y * Math.sin(t), y: x * Math.sin(t) + y * Math.cos(t) };
};
function normalizeRotation(angle = 0) {
  const rounded = Math.round((angle % 360) * 100) / 100;
  return (rounded > 180 ? rounded - 360 : rounded <= -180 ? rounded + 360 : rounded) || 0;
}
function dragRotation(image, start, current, snap) {
  const c = center(image.rect);
  if ((current.x === c.x && current.y === c.y) || (current.x === start.x && current.y === start.y)) return image.rotation;
  const angle = (p) => Math.atan2(p.y - c.y, p.x - c.x);
  const degrees = (image.rotation ?? 0) + (angle(current) - angle(start)) * 180 / Math.PI;
  return normalizeRotation(snap ? Math.round(degrees / 15) * 15 : degrees) || undefined;
}
function resizeCursor(handle, angle = 0) {
  return resizeCursors[(handles.indexOf(handle) + Math.round(angle / 45) + 4) % 4];
}
function contains(image, point) {
  const r = image.rect, c = center(r);
  const p = rotate(point.x - c.x, point.y - c.y, -(image.rotation ?? 0));
  return Math.abs(p.x) <= widthOf(r) / 2 && Math.abs(p.y) <= heightOf(r) / 2;
}
function move(r, dx, dy, bounds) {
  if (!dx && !dy) return r;
  const w = widthOf(r), h = heightOf(r);
  const x = clamp(r.x1 + dx, Math.min(0, bounds.width - w, r.x1), Math.max(0, bounds.width - w, r.x1));
  const y = clamp(r.y1 + dy, Math.min(0, bounds.height - h, r.y1), Math.max(0, bounds.height - h, r.y1));
  return { x1: x, y1: y, x2: x + w, y2: y + h };
}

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
  if (!dx && !dy) return r;
  if (image.rotation || r.x1 < 0 || r.y1 < 0 || r.x2 > bounds.width || r.y2 > bounds.height) {
    const angle = image.rotation ?? 0, c = center(r), originalW = widthOf(r), originalH = heightOf(r);
    const local = rotate(dx, dy, -angle);
    const horizontal = rotate(x / 2, 0, angle), vertical = rotate(0, y / 2, angle);
    const anchorX = c.x - horizontal.x * originalW - vertical.x * originalH;
    const anchorY = c.y - horizontal.y * originalW - vertical.y * originalH;
    const ratio = image.naturalWidth / image.naturalHeight;
    const minW = Math.min(1, originalW), minH = Math.min(1, originalH);
    let w = clamp(originalW + x * local.x, minW, limits.side);
    let h = clamp(originalH + y * local.y, minH, limits.side);
    // Each edge is linear in the local width and height about the fixed anchor.
    const edges = [
      [anchorX - Math.min(0, r.x1), horizontal.x - .5, vertical.x],
      [Math.max(bounds.width, r.x2) - anchorX, -horizontal.x - .5, -vertical.x],
      [anchorY - Math.min(0, r.y1), horizontal.y, vertical.y - .5],
      [Math.max(bounds.height, r.y2) - anchorY, -horizontal.y, -vertical.y - .5],
    ];
    if (preserveRatio) {
      let min = Math.max(minW, minH * ratio), max = Math.min(limits.side, limits.side * ratio);
      for (const [origin, dw, dh] of edges) {
        const slope = dw + dh / ratio;
        if (slope > 1e-12) min = Math.max(min, -origin / slope);
        else if (slope < -1e-12) max = Math.min(max, -origin / slope);
        else if (origin < -1e-8) return r;
      }
      if (max < min) return r;
      const proposed = x && (!y || Math.abs(local.x) >= Math.abs(local.y * ratio)) ? w : h * ratio;
      w = clamp(proposed, min, max);
      h = w / ratio;
    } else {
      let fraction = 1;
      for (const [origin, dw, dh] of edges) {
        const end = origin + dw * w + dh * h;
        if (end < -1e-8) {
          const start = Math.max(0, origin + dw * originalW + dh * originalH);
          fraction = Math.min(fraction, start / (start - end));
        }
      }
      w = originalW + (w - originalW) * fraction;
      h = originalH + (h - originalH) * fraction;
    }
    const cx = anchorX + horizontal.x * w + vertical.x * h;
    const cy = anchorY + horizontal.y * w + vertical.y * h;
    return { x1: cx - w / 2, y1: cy - h / 2, x2: cx + w / 2, y2: cy + h / 2 };
  }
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

function rotatedBounds(image) {
  const r = image.rect;
  if (!image.rotation) return r;
  const c = center(r), w = widthOf(r) / 2, h = heightOf(r) / 2;
  const a = rotate(w, h, image.rotation), b = rotate(w, -h, image.rotation);
  const dx = Math.max(Math.abs(a.x), Math.abs(b.x)), dy = Math.max(Math.abs(a.y), Math.abs(b.y));
  return { x1: c.x - dx, y1: c.y - dy, x2: c.x + dx, y2: c.y + dy };
}

function annotationRect(image, { width, height }) {
  const r = rotatedBounds(image);
  const snap = (n) => Math.abs(n - Math.round(n)) < 1e-8 ? Math.round(n) : n;
  const align = ({ x1, y1, x2, y2 }) => ({
    x1: clamp(Math.floor(x1), 0, width), y1: clamp(Math.floor(y1), 0, height),
    x2: clamp(Math.ceil(x2), 0, width), y2: clamp(Math.ceil(y2), 0, height),
  });
  const aligned = align({ x1: snap(r.x1), y1: snap(r.y1), x2: snap(r.x2), y2: snap(r.y2) });
  // Keep a visible sliver when snapping would collapse it against a canvas edge.
  return widthOf(aligned) > 0 && heightOf(aligned) > 0 ? aligned : align(r);
}

function annotationAnchor(image, { width, height }) {
  const r = image.rect, c = center(r);
  const corner = rotate(r.x1 - c.x, r.y1 - c.y, image.rotation ?? 0);
  return { x: clamp(c.x + corner.x, 0, width - 1), y: clamp(c.y + corner.y, 0, height - 1) };
}

function visiblePlacement(image, { width, height }) {
  return cropImage(image, { x1: 0, y1: 0, x2: width, y2: height }).length > 0;
}

function cropImage(image, crop) {
  const r = image.rect;
  if (image.rotation) {
    const bounds = rotatedBounds(image);
    if (bounds.x2 <= crop.x1 || bounds.x1 >= crop.x2 || bounds.y2 <= crop.y1 || bounds.y1 >= crop.y2) return [];
    // Test the two image-local axes as well as the crop's axes.
    const c = center(r), cc = center(crop), w = widthOf(crop) / 2, h = heightOf(crop) / 2;
    const offset = rotate(cc.x - c.x, cc.y - c.y, -image.rotation);
    const a = rotate(w, h, -image.rotation), b = rotate(w, -h, -image.rotation);
    if (Math.abs(offset.x) >= widthOf(r) / 2 + Math.max(Math.abs(a.x), Math.abs(b.x)) ||
        Math.abs(offset.y) >= heightOf(r) / 2 + Math.max(Math.abs(a.y), Math.abs(b.y))) return [];
    return [{ ...image, rect: { x1: r.x1 - crop.x1, y1: r.y1 - crop.y1, x2: r.x2 - crop.x1, y2: r.y2 - crop.y1 } }];
  }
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
  if (image.rotation) {
    const c = center(r);
    ctx.save();
    ctx.translate(c.x, c.y);
    ctx.rotate(radians(image.rotation));
    ctx.translate(-c.x, -c.y);
  }
  ctx.drawImage(bitmap, s.x1, s.y1, widthOf(s), heightOf(s), r.x1, r.y1, widthOf(r), heightOf(r));
  if (image.rotation) ctx.restore();
}

const looksLikeImage = (file) => !file.type.startsWith('video/') &&
  !/\.(?:edithere|edithere-web|json|zip|mp4|mov|mkv|webm|avi|m4v|wmv|mpg|mpeg|og[gv]|ts|mts|m2ts)$/i.test(file.name) &&
  (/^image\//i.test(file.type) || /\.(?:png|jpe?g|webp|gif|bmp|avif|ico|svg|tiff?|heic|heif)$/i.test(file.name));
function imageError(code) {
  return Object.assign(new Error(code), { code });
}

function checkBudget(images, originalLength = 0) {
  if (images.length > maxImages) throw imageError('too_many_images');
  if (images.reduce((sum, image) => sum + image.dataUrl.length, originalLength) > limits.projectBytes) {
    throw imageError('budget_exceeded');
  }
}

const bitmaps = new Map();
async function decodeImage(src) {
  const element = new Image();
  element.src = src;
  await element.decode();
  return element;
}

async function decodeBitmap(image) {
  const result = image.mimeType === 'image/gif'
    ? await createImageBitmap(new Blob([imageFormat.dataBytes(image.dataUrl, limits.bytes).bytes], { type: image.mimeType }))
    : await decodeImage(image.dataUrl);
  if ((result.naturalWidth ?? result.width) !== image.naturalWidth ||
      (result.naturalHeight ?? result.height) !== image.naturalHeight) {
    result.close?.();
    throw imageError('decode_failed');
  }
  return result;
}

function bitmap(image) {
  let pending = bitmaps.get(image.dataUrl);
  if (!pending) {
    pending = decodeBitmap(image).catch(() => {
      bitmaps.delete(image.dataUrl);
      throw imageError('decode_failed');
    });
  }
  bitmaps.delete(image.dataUrl);
  bitmaps.set(image.dataUrl, pending);
  if (bitmaps.size > 8) bitmaps.delete(bitmaps.keys().next().value);
  return pending;
}

function fittedSize(width, height, desiredScale = 1) {
  const scale = Math.min(desiredScale, limits.side / Math.max(width, height), Math.sqrt(limits.pixels / width / height));
  let w = Math.max(1, Math.round(width * scale)), h = Math.max(1, Math.round(height * scale));
  if (w * h > limits.pixels) {
    if (w >= h) w = Math.floor(limits.pixels / h);
    else h = Math.floor(limits.pixels / w);
  }
  return [w, h];
}

async function svgRasterSource(file) {
  const root = new DOMParser().parseFromString(await file.text(), 'image/svg+xml').documentElement;
  if (root.localName !== 'svg' || root.namespaceURI !== 'http://www.w3.org/2000/svg') throw imageError('decode_failed');
  const viewBox = root.getAttribute('viewBox')?.trim().split(/[\s,]+/).map(Number);
  const units = { px: 1, pt: 96 / 72, pc: 16, in: 96, cm: 96 / 2.54, mm: 96 / 25.4, q: 96 / 101.6 };
  const viewport = ['width', 'height'].map(key => {
    const value = root.style.getPropertyValue(key) || root.getAttribute(key);
    const match = value?.trim().toLowerCase().match(/^(\d+(?:\.\d*)?|\.\d+)(px|pt|pc|in|cm|mm|q)?$/);
    return match ? Number(match[1]) * units[match[2] ?? 'px'] : 0;
  });
  const hasViewBox = viewBox?.length === 4 && viewBox.every(Number.isFinite) && viewBox[2] > 0 && viewBox[3] > 0;
  const [w, h] = viewport.every(Boolean) ? viewport : hasViewBox ? viewBox.slice(2) : viewport;
  if (!w || !h) return new Blob([file], { type: 'image/svg+xml' });
  const [width, height] = fittedSize(w, h, Math.max(1, 1024 / Math.max(w, h)));
  if (!hasViewBox) root.setAttribute('viewBox', `0 0 ${w} ${h}`);
  root.setAttribute('width', String(width));
  root.setAttribute('height', String(height));
  if (root.style.width) root.style.setProperty('width', `${width}px`, 'important');
  if (root.style.height) root.style.setProperty('height', `${height}px`, 'important');
  return new Blob([new XMLSerializer().serializeToString(root)], { type: 'image/svg+xml' });
}

function encodeBlob(blob) {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(reader.result);
    reader.onerror = reader.onabort = () => reject(imageError('decode_failed'));
    reader.readAsDataURL(blob);
  });
}

async function readFiles(files, existing = [], originalLength = 0) {
  if (files.length + existing.length > maxImages) throw imageError('too_many_images');
  if (files.some(file => file.size > limits.bytes)) throw imageError('file_too_large');
  const result = [];
  for (const file of files) {
    let url, firstFrame;
    try {
      const bytes = new Uint8Array(await file.arrayBuffer()), mime = mimeOf(bytes);
      const svg = !mime && (file.type === 'image/svg+xml' || /\.svg$/i.test(file.name));
      const blob = svg ? await svgRasterSource(file) : mime && file.type !== mime ? new Blob([file], { type: mime }) : file;
      const header = mime ? headerDimensions(bytes, mime) : null;
      url = URL.createObjectURL(blob);
      let element;
      try {
        element = await decodeImage(url);
      } catch {
        const supported = mime || svg || /\.(?:png|jpe?g|webp|gif|bmp|avif|ico)$/i.test(file.name) ||
          /^image\/(?:png|jpeg|webp|gif|bmp|avif|x-icon|vnd\.microsoft\.icon)$/.test(file.type);
        throw imageError(supported ? 'decode_failed' : 'unsupported_format');
      }
      const { naturalWidth: w, naturalHeight: h } = element;
      if (!w || !h) throw imageError('decode_failed');
      const unchanged = header && validSize(w, h) && header.width === w && header.height === h &&
        (header.orientation ?? 1) === 1;
      let blobToStore = blob, naturalWidth = w, naturalHeight = h;
      if (!unchanged) {
        const canvas = document.createElement('canvas');
        [naturalWidth, naturalHeight] = fittedSize(w, h);
        canvas.width = naturalWidth;
        canvas.height = naturalHeight;
        const outputType = mime === 'image/jpeg' ? mime : 'image/png';
        try {
          if (mime === 'image/gif') firstFrame = await createImageBitmap(blob);
          const ctx = canvas.getContext('2d');
          ctx.imageSmoothingQuality = 'high';
          ctx.drawImage(firstFrame ?? element, 0, 0, naturalWidth, naturalHeight);
          blobToStore = await new Promise(resolve => canvas.toBlob(resolve, outputType, 0.92));
          if (blobToStore?.type !== outputType) throw imageError('decode_failed');
        } finally {
          canvas.width = canvas.height = 0;
        }
      }
      if (blobToStore.size > limits.bytes) throw imageError('file_too_large');
      const dataUrl = await encodeBlob(blobToStore);
      const id = globalThis.crypto?.randomUUID?.() ?? `embedded-${Date.now()}-${Math.random().toString(36).slice(2)}`;
      result.push({ id, name: file.name.trim().slice(0, 255) || 'Image', mimeType: blobToStore.type, naturalWidth, naturalHeight, dataUrl });
      checkBudget([...existing, ...result], originalLength);
    } catch (error) {
      throw error.code && typeof error.code === 'string' ? error : imageError('decode_failed');
    } finally {
      firstFrame?.close();
      if (url) URL.revokeObjectURL(url);
    }
  }
  return result;
}

function feedback({ name, naturalWidth, naturalHeight, rect, sourcePath, rotation }, { width, height }) {
  return {
    name, naturalWidth, naturalHeight,
    relativeRect: { x1: rect.x1 / width, y1: rect.y1 / height, x2: rect.x2 / width, y2: rect.y2 / height },
    ...(sourcePath ? { sourcePath } : {}),
    ...(rotation ? { rotation } : {}),
  };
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

const embeddedImages = { handles, placements, contains, move, resize, resizeCursor, normalizeRotation, dragRotation, cropImage, sourceRect, annotationRect, annotationAnchor, visiblePlacement, draw,
  looksLikeImage, readFiles, bitmap, checkBudget, feedback, watchDrop };
export default embeddedImages;
