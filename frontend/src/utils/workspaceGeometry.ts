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

export function blockAtPoint(blocks: ExplodeBlock[], { x, y }: PixelPoint) {
  const contains = ({ dest }: ExplodeBlock) => x >= dest.x1 && x < dest.x2 && y >= dest.y1 && y < dest.y2;
  return [...blocks].reverse().find((block) => isBlockTransformed(block) && contains(block)) ?? blocks.find(contains);
}
