import { clampRect, rectsIntersect, containsRect, isBlockTransformed, mapRectBetween, rectArea, resolveAnnotationRect } from './workspaceGeometry';
import embeddedImages from '../../../shared/embedded-images.mjs';
import type { Translate } from '../i18n';
import type { BrushStroke, ExplodeBlock, GalleryPage, GroupNote, MosaicRegion, PixelRect } from '../bridge/types';

type Bitmap = HTMLImageElement | HTMLCanvasElement;

function loadImageElement(src: string): Promise<HTMLImageElement | null> {
  return new Promise((resolve) => {
    const img = new Image();
    if (src.startsWith('http://') || src.startsWith('https://')) {
      img.crossOrigin = 'anonymous';
    }
    img.onload = () => resolve(img);
    img.onerror = () => resolve(null);
    img.src = src;
  });
}

export async function loadBitmapForPage(
  page: GalleryPage,
  mediaContainer?: HTMLElement | null
): Promise<HTMLImageElement | null> {
  if (page.imageUrl) return loadImageElement(page.imageUrl);

  const svg = mediaContainer?.querySelector('svg.artboard-svg') as SVGSVGElement | null;
  if (!svg) return null;

  const clone = svg.cloneNode(true) as SVGSVGElement;
  clone.setAttribute('xmlns', 'http://www.w3.org/2000/svg');
  clone.setAttribute('width', String(page.width));
  clone.setAttribute('height', String(page.height));
  const serialized = new XMLSerializer().serializeToString(clone);
  const blob = new Blob([serialized], { type: 'image/svg+xml;charset=utf-8' });
  const blobUrl = URL.createObjectURL(blob);
  try {
    return await loadImageElement(blobUrl);
  } finally {
    URL.revokeObjectURL(blobUrl);
  }
}

export function drawMosaicsOnContext(
  ctx: CanvasRenderingContext2D,
  sourceImg: Bitmap,
  mosaics: MosaicRegion[],
  pageWidth: number,
  pageHeight: number,
  destWidth = pageWidth,
  destHeight = pageHeight
): void {
  if (!mosaics.length) return;
  const imgW = sourceImg instanceof HTMLImageElement ? sourceImg.naturalWidth || pageWidth : sourceImg.width;
  const imgH = sourceImg instanceof HTMLImageElement ? sourceImg.naturalHeight || pageHeight : sourceImg.height;
  const imgScaleX = imgW / Math.max(1, pageWidth);
  const imgScaleY = imgH / Math.max(1, pageHeight);
  const dstScaleX = destWidth / Math.max(1, pageWidth);
  const dstScaleY = destHeight / Math.max(1, pageHeight);

  const sampleCanvas = document.createElement('canvas');
  // Use the same downsampling path for an image, a live canvas and an export canvas.
  const sampleCtx = sampleCanvas.getContext('2d', { willReadFrequently: true });

  for (const region of mosaics) {
    const rx = Math.max(0, Math.min(pageWidth, region.rect.x1));
    const ry = Math.max(0, Math.min(pageHeight, region.rect.y1));
    const rw = Math.max(1, Math.min(pageWidth - rx, region.rect.x2 - rx));
    const rh = Math.max(1, Math.min(pageHeight - ry, region.rect.y2 - ry));

    const sx = rx * imgScaleX;
    const sy = ry * imgScaleY;
    const sw = rw * imgScaleX;
    const sh = rh * imgScaleY;

    const dx = rx * dstScaleX;
    const dy = ry * dstScaleY;
    const dw = rw * dstScaleX;
    const dh = rh * dstScaleY;

    if (region.style === 'pixelate' && sampleCtx) {
      const block = Math.max(4, Math.round(region.strength || 12));
      const cellsW = Math.max(1, Math.round(rw / block));
      const cellsH = Math.max(1, Math.round(rh / block));
      sampleCanvas.width = cellsW;
      sampleCanvas.height = cellsH;
      sampleCtx.clearRect(0, 0, cellsW, cellsH);
      sampleCtx.drawImage(sourceImg, sx, sy, sw, sh, 0, 0, cellsW, cellsH);

      ctx.save();
      ctx.beginPath();
      ctx.rect(dx, dy, dw, dh);
      ctx.clip();
      ctx.imageSmoothingEnabled = false;
      ctx.drawImage(sampleCanvas, 0, 0, cellsW, cellsH, dx, dy, dw, dh);
      ctx.restore();
    } else {
      const pad = 16;
      const padSx = Math.max(0, sx - pad);
      const padSy = Math.max(0, sy - pad);
      const padSw = Math.min(imgW - padSx, sw + pad * 2);
      const padSh = Math.min(imgH - padSy, sh + pad * 2);
      const padDx = dx - (sx - padSx) * (dstScaleX / imgScaleX);
      const padDy = dy - (sy - padSy) * (dstScaleY / imgScaleY);
      const padDw = padSw * (dstScaleX / imgScaleX);
      const padDh = padSh * (dstScaleY / imgScaleY);

      ctx.save();
      ctx.beginPath();
      ctx.rect(dx, dy, dw, dh);
      ctx.clip();
      ctx.filter = `blur(${Math.max(4, Math.round((region.strength || 12) * 0.85))}px)`;
      ctx.drawImage(sourceImg, padSx, padSy, padSw, padSh, padDx, padDy, padDw, padDh);
      ctx.restore();
    }
  }
}

export function cropPageBitmap(
  sourceImg: Bitmap,
  pageWidth: number,
  pageHeight: number,
  cropRect: PixelRect
): { dataUrl: string; pngBase64: string; width: number; height: number } {
  const { x1, y1, x2, y2 } = clampRect(cropRect, pageWidth, pageHeight);
  const width = x2 - x1;
  const height = y2 - y1;

  const imgW = sourceImg instanceof HTMLImageElement ? sourceImg.naturalWidth || pageWidth : sourceImg.width;
  const imgH = sourceImg instanceof HTMLImageElement ? sourceImg.naturalHeight || pageHeight : sourceImg.height;
  const sx = (x1 / Math.max(1, pageWidth)) * imgW;
  const sy = (y1 / Math.max(1, pageHeight)) * imgH;
  const sw = (width / Math.max(1, pageWidth)) * imgW;
  const sh = (height / Math.max(1, pageHeight)) * imgH;

  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  const ctx = canvas.getContext('2d');
  if (!ctx) return { dataUrl: '', pngBase64: '', width, height };
  ctx.drawImage(sourceImg, sx, sy, sw, sh, 0, 0, width, height);
  const dataUrl = canvas.toDataURL('image/png');
  const pngBase64 = dataUrl.split(',')[1] ?? '';
  return { dataUrl: pngBase64 ? dataUrl : '', pngBase64, width, height };
}

function drawBadgeCircle(
  ctx: CanvasRenderingContext2D,
  cx: number,
  cy: number,
  num: number,
  fill: string
) {
  ctx.save();
  ctx.shadowColor = 'rgba(0,0,0,0.28)';
  ctx.shadowBlur = 5;
  ctx.shadowOffsetY = 2;
  ctx.beginPath();
  ctx.arc(cx, cy, 11, 0, Math.PI * 2);
  ctx.fillStyle = fill;
  ctx.fill();
  ctx.shadowColor = 'transparent';
  ctx.lineWidth = 2;
  ctx.strokeStyle = '#ffffff';
  ctx.stroke();

  ctx.fillStyle = '#ffffff';
  ctx.font = '600 11px ui-monospace, SF Mono, Consolas, monospace';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(String(num), cx, cy + 0.5);
  ctx.restore();
}

function makeCanvas(width: number, height: number) {
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  return canvas;
}

function traceRect(ctx: CanvasRenderingContext2D, rect: PixelRect) {
  ctx.rect(rect.x1, rect.y1, rect.x2 - rect.x1, rect.y2 - rect.y1);
}

function clipToRects(ctx: CanvasRenderingContext2D, rects?: PixelRect[]) {
  if (!rects) return;
  ctx.beginPath();
  for (const rect of rects) traceRect(ctx, rect);
  ctx.clip();
}

export function createRedactedSource(
  bitmap: Bitmap, width: number, height: number, mosaics: MosaicRegion[], strokes: BrushStroke[],
) {
  return paintRedactedSource(makeCanvas(width, height), bitmap, mosaics, strokes);
}

export function paintRedactedSource(
  canvas: HTMLCanvasElement, bitmap: Bitmap, mosaics: MosaicRegion[], strokes: BrushStroke[],
) {
  const { width, height } = canvas;
  const ctx = canvas.getContext('2d')!;
  ctx.clearRect(0, 0, width, height);
  ctx.drawImage(bitmap, 0, 0, width, height);
  drawMosaicsOnContext(ctx, bitmap, mosaics, width, height);
  drawBrushStrokesOnContext(ctx, strokes, width, height);
  return canvas;
}

// A detached child owns its pixels. Do not paint a second copy in the parent
// or bake edits from the exposed background into that child's source.
function detachedSlices(parent: ExplodeBlock, blocks: ExplodeBlock[]) {
  const holes: PixelRect[] = [];
  for (const child of blocks) {
    if (child === parent || !containsRect(parent.source, child.source) ||
        rectArea(child.source) >= rectArea(parent.source)) continue;
    holes.push(mapRectBetween(child.source, parent.source, parent.dest));
  }
  return holes;
}

function clipDetachedSlices(ctx: CanvasRenderingContext2D, dest: PixelRect, holes: PixelRect[]) {
  for (const hole of holes) {
    ctx.beginPath();
    traceRect(ctx, dest);
    traceRect(ctx, hole);
    ctx.clip('evenodd');
  }
}

let cavityTile: HTMLCanvasElement | undefined;

export function paintExplodedComposite(
  canvas: HTMLCanvasElement, source: HTMLCanvasElement, blocks: ExplodeBlock[], dirty?: PixelRect[],
) {
  const ctx = canvas.getContext('2d')!;
  ctx.save();
  clipToRects(ctx, dirty);
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.drawImage(source, 0, 0);
  const affected = (rect: PixelRect) => !dirty || dirty.some((area) => rectsIntersect(rect, area));
  if (!cavityTile && blocks.length) {
    cavityTile = makeCanvas(12, 12);
    const tile = cavityTile.getContext('2d')!;
    tile.fillStyle = '#f3f4f7';
    tile.fillRect(0, 0, 12, 12);
    tile.fillStyle = '#dcdfe6';
    tile.fillRect(0, 0, 6, 6);
    tile.fillRect(6, 6, 6, 6);
  }
  const checker = cavityTile && ctx.createPattern(cavityTile, 'repeat');
  for (const b of blocks) {
    if (!affected(b.source)) continue;
    const x = b.source.x1;
    const y = b.source.y1;
    const cw = b.source.x2 - b.source.x1;
    const ch = b.source.y2 - b.source.y1;
    ctx.save();
    ctx.beginPath();
    ctx.rect(x, y, cw, ch);
    ctx.clip();
    ctx.fillStyle = checker || '#f3f4f7';
    ctx.fillRect(x, y, cw, ch);
    ctx.strokeStyle = 'rgba(15, 23, 42, 0.16)';
    ctx.lineWidth = 1;
    ctx.strokeRect(x + 0.5, y + 0.5, cw - 1, ch - 1);
    ctx.restore();
  }
  for (const block of blocks) {
    const { source: src, dest } = block;
    if (!affected(dest)) continue;
    ctx.save();
    clipDetachedSlices(ctx, dest, detachedSlices(block, blocks));
    ctx.drawImage(source, src.x1, src.y1, src.x2 - src.x1, src.y2 - src.y1,
      dest.x1, dest.y1, dest.x2 - dest.x1, dest.y2 - dest.y1);
    ctx.restore();
  }
  ctx.restore();
}

export function paintResult(
  canvas: HTMLCanvasElement, composite: HTMLCanvasElement,
  mosaics: MosaicRegion[], strokes: BrushStroke[], dirty?: PixelRect[],
) {
  const ctx = canvas.getContext('2d')!;
  const { width, height } = canvas;
  ctx.save();
  clipToRects(ctx, dirty);
  ctx.clearRect(0, 0, width, height);
  ctx.drawImage(composite, 0, 0);
  drawMosaicsOnContext(ctx, composite, mosaics, width, height);
  drawBrushStrokesOnContext(ctx, strokes, width, height);
  ctx.restore();
}

export function splitPageEdits({ blocks, mosaics = [], brushStrokes = [] }: GalleryPage) {
  return {
    blocks: blocks.filter(isBlockTransformed),
    preMosaics: mosaics.filter((edit) => edit.layer !== 'post-explode'),
    preStrokes: brushStrokes.filter((edit) => edit.layer !== 'post-explode'),
    postMosaics: mosaics.filter((edit) => edit.layer === 'post-explode'),
    postStrokes: brushStrokes.filter((edit) => edit.layer === 'post-explode'),
  };
}

export function composePageLayers(page: GalleryPage, bitmap: Bitmap, edits = splitPageEdits(page)) {
  const { width, height } = page;
  const { blocks, preMosaics, preStrokes, postMosaics, postStrokes } = edits;
  const source = createRedactedSource(bitmap, width, height, preMosaics, preStrokes);
  const composite = blocks.length ? makeCanvas(width, height) : source;
  if (blocks.length) paintExplodedComposite(composite, source, blocks);
  return { source, composite, blocks, postMosaics, postStrokes };
}

export async function composePageToPng(
  page: GalleryPage, sourceImg: Bitmap, includeAnnotations: boolean,
): Promise<{ dataUrl: string; pngBase64: string }> {
  const images = page.embeddedImages ?? [];
  const bitmaps = await Promise.all(images.map(embeddedImages.bitmap));
  const { width: w, height: h } = page;
  const { composite, blocks: transformedBlocks, postMosaics, postStrokes } = composePageLayers(page, sourceImg);
  // Only a post-move mosaic needs a separate canvas to sample unmodified pixels.
  const canvas = postMosaics.length ? makeCanvas(w, h) : composite;
  const ctx = canvas.getContext('2d')!;
  if (postMosaics.length) paintResult(canvas, composite, postMosaics, postStrokes);
  else drawBrushStrokesOnContext(ctx, postStrokes, w, h);
  images.forEach((image, index) => embeddedImages.draw(ctx, image, bitmaps[index]));

  if (includeAnnotations) {
    for (const b of transformedBlocks) {
      const x1 = (b.source.x1 + b.source.x2) / 2;
      const y1 = (b.source.y1 + b.source.y2) / 2;
      const x2 = (b.dest.x1 + b.dest.x2) / 2;
      const y2 = (b.dest.y1 + b.dest.y2) / 2;
      const len = Math.hypot(x2 - x1, y2 - y1);
      if (len < 6) continue;
      const ux = (x2 - x1) / len;
      const uy = (y2 - y1) / len;
      const nx = -uy;
      const ny = ux;
      const head = Math.min(11, Math.max(6, len * 0.25));
      ctx.save();
      ctx.lineCap = 'round';
      ctx.lineJoin = 'round';
      ctx.strokeStyle = 'rgba(255,255,255,0.88)';
      ctx.lineWidth = 4;
      ctx.beginPath();
      ctx.moveTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.stroke();

      ctx.strokeStyle = '#007aff';
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.moveTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.stroke();

      ctx.beginPath();
      ctx.moveTo(x2 - ux * head + nx * head * 0.45, y2 - uy * head + ny * head * 0.45);
      ctx.lineTo(x2, y2);
      ctx.lineTo(x2 - ux * head - nx * head * 0.45, y2 - uy * head - ny * head * 0.45);
      ctx.stroke();
      ctx.restore();
    }
    for (const note of page.annotations) {
      const image = images.find((layer) => layer.id === note.embeddedImageId);
      if (image) {
        const { x, y } = embeddedImages.annotationAnchor(image, page);
        drawBadgeCircle(ctx, Math.max(12, Math.min(w - 12, x)), Math.max(12, Math.min(h - 12, y)), note.number, '#007aff');
        continue;
      }
      const rect = resolveAnnotationRect(note, page.blocks);
      if (note.kind === 'region' && rect) {
        const { x1: x, y1: y } = rect;
        const rw = Math.max(2, rect.x2 - x);
        const rh = Math.max(2, rect.y2 - y);
        ctx.save();
        ctx.fillStyle = note.movement ? 'rgba(88, 86, 214, 0.08)' : 'rgba(0, 122, 255, 0.08)';
        ctx.fillRect(x, y, rw, rh);
        ctx.strokeStyle = note.movement ? '#5856d6' : '#007aff';
        ctx.lineWidth = 2;
        ctx.strokeRect(x + 1, y + 1, Math.max(1, rw - 2), Math.max(1, rh - 2));
        ctx.restore();
        drawBadgeCircle(ctx, Math.max(12, x), Math.max(12, y), note.number, note.movement ? '#5856d6' : '#007aff');
      } else if (note.kind === 'point' && note.point) {
        drawBadgeCircle(
          ctx,
          Math.max(12, Math.min(w - 12, note.point.x)),
          Math.max(12, Math.min(h - 12, note.point.y)),
          note.number,
          '#007aff'
        );
      }
    }
  }

  const dataUrl = canvas.toDataURL('image/png');
  const pngBase64 = dataUrl.split(',')[1] ?? '';
  return { dataUrl, pngBase64 };
}

export function drawBrushStrokesOnContext(
  ctx: CanvasRenderingContext2D,
  strokes: BrushStroke[],
  pageWidth: number,
  pageHeight: number,
  destWidth = pageWidth,
  destHeight = pageHeight
): void {
  if (!strokes.length) return;
  const sx = destWidth / Math.max(1, pageWidth);
  const sy = destHeight / Math.max(1, pageHeight);
  const swScale = (sx + sy) / 2;

  for (const stroke of strokes) {
    if (!stroke.points.length) continue;
    ctx.save();
    ctx.globalAlpha = stroke.opacity ?? 1;
    ctx.strokeStyle = stroke.color || '#FF453A';
    ctx.lineWidth = Math.max(1, stroke.width * swScale);
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    ctx.beginPath();
    const pts = stroke.points;
    ctx.moveTo(pts[0].x * sx, pts[0].y * sy);
    if (pts.length === 1) {
      ctx.lineTo(pts[0].x * sx + 0.1, pts[0].y * sy + 0.1);
    } else {
      for (let i = 1; i < pts.length - 1; i++) {
        const midX = ((pts[i].x + pts[i + 1].x) / 2) * sx;
        const midY = ((pts[i].y + pts[i + 1].y) / 2) * sy;
        ctx.quadraticCurveTo(pts[i].x * sx, pts[i].y * sy, midX, midY);
      }
      const last = pts[pts.length - 1];
      ctx.lineTo(last.x * sx, last.y * sy);
    }
    ctx.stroke();
    ctx.restore();
  }
}

function composeSourceForProject(page: GalleryPage, bitmap: Bitmap): string {
  const { width, height } = page;
  const { source, composite, blocks, postMosaics, postStrokes } = composePageLayers(page, bitmap);
  if (postMosaics.length || postStrokes.length) {
    const overlay = makeCanvas(width, height);
    const edits = overlay.getContext('2d')!;
    drawMosaicsOnContext(edits, composite, postMosaics, width, height);
    drawBrushStrokesOnContext(edits, postStrokes, width, height);

    const ctx = source.getContext('2d')!;
    const layers = blocks.map((block) => ({ ...block, holes: detachedSlices(block, blocks) }));
    const clipOutside = (rect: PixelRect, holes?: PixelRect[]) => {
      ctx.beginPath();
      ctx.rect(0, 0, width, height);
      // Wind the occluder backwards. Each hole restores visibility, including
      // where several cuts overlap or a grandchild sits inside a child.
      ctx.rect(rect.x2, rect.y1, rect.x1 - rect.x2, rect.y2 - rect.y1);
      if (holes) for (const hole of holes) traceRect(ctx, hole);
      ctx.clip('nonzero');
    };
    ctx.save();
    // Source cavities are regenerated by the project layout. Persist only visible background.
    for (const { source: src, dest, holes } of layers) {
      clipOutside(src);
      clipOutside(dest, holes);
    }
    ctx.drawImage(overlay, 0, 0);
    ctx.restore();

    // Only the topmost destination owns each edited pixel. Map it back to that slice.
    const topFirst = layers.reverse();
    for (const [index, { source: src, dest, holes }] of topFirst.entries()) {
      ctx.save();
      ctx.translate(src.x1, src.y1);
      ctx.scale((src.x2 - src.x1) / (dest.x2 - dest.x1), (src.y2 - src.y1) / (dest.y2 - dest.y1));
      ctx.translate(-dest.x1, -dest.y1);
      clipToRects(ctx, [dest]);
      clipDetachedSlices(ctx, dest, holes);
      for (let i = 0; i < index; i++) clipOutside(topFirst[i].dest, topFirst[i].holes);
      ctx.drawImage(overlay, 0, 0);
      ctx.restore();
    }
  }
  return source.toDataURL('image/png').split(',')[1] ?? '';
}

export type PrepareWorkspaceSnapshot = (media?: HTMLElement | null) => Promise<
  Awaited<ReturnType<typeof attachRedactedPagesToPayload>> & { generation: number; changedSinceSnapshot: boolean }
>;

export async function attachRedactedPagesToPayload(
  pages: GalleryPage[], groupNotes: GroupNote[], t: Translate, mediaContainer?: HTMLElement | null,
) {
  const serializedPages: Array<GalleryPage & { redactedPngBase64?: string }> = [];
  // Process one bitmap at a time. A gallery can contain 128 million pixels.
  for (const page of pages) {
    const edited = page.mosaics?.length || page.brushStrokes?.length;
    // The host already has the source. Never echo a cropped data URL or unused detection guides.
    const snapshot = { ...page, blocks: page.blocks.filter(isBlockTransformed),
      embeddedImages: page.embeddedImages ?? [],
      imageUrl: !edited && !page.imageUrl?.startsWith('data:') ? page.imageUrl : undefined };
    if (!edited) {
      serializedPages.push(snapshot);
      continue;
    }
    try {
      const bitmap = await loadBitmapForPage(page, mediaContainer);
      const redactedPngBase64 = bitmap && composeSourceForProject(page, bitmap);
      if (!redactedPngBase64) throw new Error('Empty image');
      serializedPages.push({ ...snapshot, redactedPngBase64 });
    } catch (cause) {
      throw new Error(t('workspace.couldNotApplyImageEdits', { page: page.name }), { cause });
    }
  }
  return { pages: serializedPages, groupNotes };
}

let loupeCanvas: HTMLCanvasElement | null = null;
let loupeSampleCanvas: HTMLCanvasElement | null = null;

export function sampleLoupeGrid(
  sourceImg: Bitmap,
  pageWidth: number,
  pageHeight: number,
  px: number,
  py: number,
  radius = 6
): { dataUrl: string; hex: string; rgb: string } | null {
  const imgW = sourceImg instanceof HTMLImageElement ? sourceImg.naturalWidth || pageWidth : sourceImg.width;
  const imgH = sourceImg instanceof HTMLImageElement ? sourceImg.naturalHeight || pageHeight : sourceImg.height;
  const ix = Math.max(0, Math.min(imgW - 1, Math.round((px / Math.max(1, pageWidth)) * imgW)));
  const iy = Math.max(0, Math.min(imgH - 1, Math.round((py / Math.max(1, pageHeight)) * imgH)));
  const grid = radius * 2 + 1;

  if (!loupeSampleCanvas) loupeSampleCanvas = document.createElement('canvas');
  loupeSampleCanvas.width = grid;
  loupeSampleCanvas.height = grid;
  const sctx = loupeSampleCanvas.getContext('2d', { willReadFrequently: true });
  if (!sctx) return null;

  sctx.fillStyle = '#000000';
  sctx.fillRect(0, 0, grid, grid);
  const srcX0 = Math.max(0, ix - radius);
  const srcY0 = Math.max(0, iy - radius);
  const srcX1 = Math.min(imgW, ix + radius + 1);
  const srcY1 = Math.min(imgH, iy + radius + 1);
  const sw = Math.max(0, srcX1 - srcX0);
  const sh = Math.max(0, srcY1 - srcY0);
  if (sw > 0 && sh > 0) {
    sctx.drawImage(sourceImg, srcX0, srcY0, sw, sh, srcX0 - (ix - radius), srcY0 - (iy - radius), sw, sh);
  }

  const centerPixel = sctx.getImageData(radius, radius, 1, 1).data;
  const r = centerPixel[0];
  const g = centerPixel[1];
  const b = centerPixel[2];
  const hex =
    '#' +
    [r, g, b]
      .map((n) => n.toString(16).padStart(2, '0'))
      .join('')
      .toUpperCase();
  const rgb = `${r}, ${g}, ${b}`;

  const scale = 8;
  const outSize = grid * scale;
  if (!loupeCanvas) loupeCanvas = document.createElement('canvas');
  loupeCanvas.width = outSize;
  loupeCanvas.height = outSize;
  const octx = loupeCanvas.getContext('2d');
  if (!octx) return null;

  octx.imageSmoothingEnabled = false;
  octx.drawImage(loupeSampleCanvas, 0, 0, grid, grid, 0, 0, outSize, outSize);

  // Subtle pixel grid + center reticle
  octx.strokeStyle = 'rgba(255, 255, 255, 0.14)';
  octx.lineWidth = 1;
  for (let i = 1; i < grid; i++) {
    const p = i * scale + 0.5;
    octx.beginPath();
    octx.moveTo(p, 0);
    octx.lineTo(p, outSize);
    octx.moveTo(0, p);
    octx.lineTo(outSize, p);
    octx.stroke();
  }
  const c = radius * scale;
  octx.strokeStyle = '#ffffff';
  octx.lineWidth = 1.5;
  octx.strokeRect(c + 0.5, c + 0.5, scale - 1, scale - 1);
  octx.strokeStyle = '#007aff';
  octx.lineWidth = 1;
  octx.strokeRect(c - 0.5, c - 0.5, scale + 1, scale + 1);

  return { dataUrl: loupeCanvas.toDataURL('image/png'), hex, rgb };
}
