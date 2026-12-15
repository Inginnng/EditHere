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

export function resolveAnnotationRect(note: AnnotationItem, blocks: ExplodeBlock[], preview?: PixelRect) {
  if (preview) return preview;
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
