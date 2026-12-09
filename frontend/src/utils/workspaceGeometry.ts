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
  return preview ?? blocks.find((block) => block.id === note.blockId)?.dest ?? note.movement?.rect ?? note.rect;
}

export function rectArea(rect: PixelRect) {
  return (rect.x2 - rect.x1) * (rect.y2 - rect.y1);
}

export function mapRectBetween(rect: PixelRect, from: PixelRect, to: PixelRect): PixelRect {
  const x = (value: number) => from.x1 === from.x2 ? to.x1 : to.x1 + (value - from.x1) * (to.x2 - to.x1) / (from.x2 - from.x1);
  const y = (value: number) => from.y1 === from.y2 ? to.y1 : to.y1 + (value - from.y1) * (to.y2 - to.y1) / (from.y2 - from.y1);
  return { x1: x(rect.x1), y1: y(rect.y1), x2: x(rect.x2), y2: y(rect.y2) };
}

export function smartSelectionBlocks(blocks: ExplodeBlock[]) {
  const moved = blocks.filter(isBlockTransformed).sort((a, b) => rectArea(a.source) - rectArea(b.source));
  if (moved.length === 0) return blocks;
  return blocks.map((block) => {
    if (isBlockTransformed(block)) return block;
    const rect = block.source;
    const owner = moved.find(({ source }) => rect.x1 >= source.x1 && rect.y1 >= source.y1 &&
      rect.x2 <= source.x2 && rect.y2 <= source.y2);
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
