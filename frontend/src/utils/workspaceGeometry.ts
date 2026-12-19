import type { AnnotationItem, ExplodeBlock, PixelPoint, PixelRect } from '../bridge/types';

export function hasBlockTransform(source: PixelRect, dest: PixelRect): boolean {
  return Math.abs(dest.x1 - source.x1) >= 1 ||
    Math.abs(dest.y1 - source.y1) >= 1 ||
    Math.abs(dest.x2 - source.x2) >= 1 ||
    Math.abs(dest.y2 - source.y2) >= 1 ||
    Math.abs(dest.x2 - dest.x1 - (source.x2 - source.x1)) >= 1 ||
    Math.abs(dest.y2 - dest.y1 - (source.y2 - source.y1)) >= 1;
}

export const isBlockTransformed = (block: ExplodeBlock) => hasBlockTransform(block.source, block.dest);

export function resolveAnnotationRect(note: AnnotationItem, blocks: ExplodeBlock[]) {
  if (!note.blockId) return note.movement?.rect ?? note.rect;
  return blocks.find((block) => block.id === note.blockId)?.dest ?? note.movement?.rect ?? note.rect;
}

export function rectArea(rect: PixelRect) {
  return (rect.x2 - rect.x1) * (rect.y2 - rect.y1);
}

export function mapRectBetween(rect: PixelRect, from: PixelRect, to: PixelRect): PixelRect {
  const x = (value: number) => from.x1 === from.x2 ? to.x1 : to.x1 + (value - from.x1) * (to.x2 - to.x1) / (from.x2 - from.x1);
  const y = (value: number) => from.y1 === from.y2 ? to.y1 : to.y1 + (value - from.y1) * (to.y2 - to.y1) / (from.y2 - from.y1);
  return { x1: x(rect.x1), y1: y(rect.y1), x2: x(rect.x2), y2: y(rect.y2) };
}

export function containsRect(outer: PixelRect, inner: PixelRect) {
  return inner.x1 >= outer.x1 && inner.y1 >= outer.y1 && inner.x2 <= outer.x2 && inner.y2 <= outer.y2;
}

// A fresh cut is drawn in result coordinates. Resolve its original pixels only
// when it starts moving, so drawing a guide alone never exports a movement.
export function sliceSource(block: ExplodeBlock, blocks: ExplodeBlock[]) {
  if (!block.manual || isBlockTransformed(block)) return block.source;
  for (let i = blocks.length - 1; i >= 0; i--) {
    const parent = blocks[i];
    if (isBlockTransformed(parent) && containsRect(parent.dest, block.dest)) {
      return mapRectBetween(block.dest, parent.dest, parent.source);
    }
  }
  return block.source;
}

// Native detection returns the whole page, including the capture's original
// IDs. Keep local transforms and append only new suggestions. Undo may supply
// a newer canvas snapshot here, so manual cuts must never be carried forward.
export function appendDetectedBlocks(blocks: ExplodeBlock[], detected: ExplodeBlock[]) {
  if (!blocks.length && !detected.some(block => block.manual)) return detected;
  const known = new Set(blocks.map(block => block.id));
  const added = detected.filter(block => !block.manual && !known.has(block.id));
  return added.length ? blocks.concat(added) : blocks;
}

export function smartSelectionBlocks(blocks: ExplodeBlock[]) {
  const moved = blocks.filter(isBlockTransformed).sort((a, b) => rectArea(a.source) - rectArea(b.source));
  if (moved.length === 0) return blocks;
  return blocks.map((block) => {
    if (isBlockTransformed(block)) return block;
    const rect = block.source;
    const owner = moved.find(({ source }) => containsRect(source, rect));
    return owner ? { ...block, dest: mapRectBetween(rect, owner.source, owner.dest) } : block;
  });
}

export function blocksAtPoint(blocks: ExplodeBlock[], { x, y }: PixelPoint) {
  const rectangles = new Set<string>();
  return blocks.filter(({ dest }) => {
    if (x < dest.x1 || x >= dest.x2 || y < dest.y1 || y >= dest.y2) return false;
    const key = [dest.x1, dest.y1, dest.x2, dest.y2].join(',');
    if (rectangles.has(key)) return false;
    rectangles.add(key);
    return true;
  }).sort((a, b) => rectArea(a.dest) - rectArea(b.dest));
}

export type ResizeHandle = 'nw' | 'n' | 'ne' | 'e' | 'se' | 's' | 'sw' | 'w';

export function sameRect(a: PixelRect, b: PixelRect) {
  return a.x1 === b.x1 && a.y1 === b.y1 && a.x2 === b.x2 && a.y2 === b.y2;
}

export function rectsIntersect(a: PixelRect, b: PixelRect, pad = 0) {
  return a.x1 - pad < b.x2 && a.x2 + pad > b.x1 && a.y1 - pad < b.y2 && a.y2 + pad > b.y1;
}

// Points name individual pixels. Rectangle end coordinates may instead equal the image size.
export function clampPoint(x: number, y: number, width: number, height: number): PixelPoint {
  return { x: Math.max(0, Math.min(width - 1, x)), y: Math.max(0, Math.min(height - 1, y)) };
}

export function clampRect(r: PixelRect, maxW: number, maxH: number): PixelRect {
  const x1 = Math.max(0, Math.min(maxW - 1, Math.round(r.x1)));
  const y1 = Math.max(0, Math.min(maxH - 1, Math.round(r.y1)));
  const x2 = Math.max(x1 + 1, Math.min(maxW, Math.round(r.x2)));
  const y2 = Math.max(y1 + 1, Math.min(maxH, Math.round(r.y2)));
  return { x1, y1, x2, y2 };
}

export function moveRect(rect: PixelRect, dx: number, dy: number, width: number, height: number): PixelRect {
  if (!Math.round(dx) && !Math.round(dy)) return rect;
  const w = rect.x2 - rect.x1, h = rect.y2 - rect.y1;
  const x1 = Math.max(0, Math.min(width - w, rect.x1 + Math.round(dx)));
  const y1 = Math.max(0, Math.min(height - h, rect.y1 + Math.round(dy)));
  return { x1, y1, x2: x1 + w, y2: y1 + h };
}

export function resizeRect(
  o: PixelRect,
  handle: ResizeHandle,
  dxRaw: number,
  dyRaw: number,
  pageW: number,
  pageH: number,
  minSize: number,
  lockedRatio: number | null = null
): PixelRect {
  let { x1, y1, x2, y2 } = o;
  // A tiny crop can already be smaller than the preferred handle spacing.
  minSize = Math.min(minSize, o.x2 - o.x1, o.y2 - o.y1);
  const dx = Math.round(dxRaw);
  const dy = Math.round(dyRaw);
  if (!dx && !dy) return o;
  if (handle.includes('w')) x1 = Math.max(0, Math.min(x2 - minSize, o.x1 + dx));
  if (handle.includes('e')) x2 = Math.min(pageW, Math.max(x1 + minSize, o.x2 + dx));
  if (handle.includes('n')) y1 = Math.max(0, Math.min(y2 - minSize, o.y1 + dy));
  if (handle.includes('s')) y2 = Math.min(pageH, Math.max(y1 + minSize, o.y2 + dy));

  if (lockedRatio) {
    const west = handle.includes('w'), east = handle.includes('e');
    const north = handle.includes('n'), south = handle.includes('s');
    const cx = (o.x1 + o.x2) / 2, cy = (o.y1 + o.y2) / 2;
    // Fix the opposite handle. For a corner, project both drag axes onto the ratio diagonal.
    const maxW = west ? o.x2 : east ? pageW - o.x1 : 2 * Math.min(cx, pageW - cx);
    const maxH = north ? o.y2 : south ? pageH - o.y1 : 2 * Math.min(cy, pageH - cy);
    const height = !west && !east ? y2 - y1 : !north && !south ? (x2 - x1) / lockedRatio :
      ((x2 - x1) * lockedRatio + y2 - y1) / (lockedRatio ** 2 + 1);
    const bounded = Math.min(maxH, maxW / lockedRatio, Math.max(minSize, minSize / lockedRatio, height));
    const w = Math.max(1, Math.round(bounded * lockedRatio)), h = Math.max(1, Math.round(bounded));
    x1 = west ? o.x2 - w : east ? o.x1 : Math.round(cx - w / 2);
    y1 = north ? o.y2 - h : south ? o.y1 : Math.round(cy - h / 2);
    x2 = x1 + w;
    y2 = y1 + h;
  }
  return { x1, y1, x2, y2 };
}
