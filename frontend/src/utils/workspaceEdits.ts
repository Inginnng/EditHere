import type { AnnotationItem, BrushStroke, EmbeddedImage, ExplodeBlock, GalleryPage, MosaicRegion, PixelPoint, PixelRect } from '../bridge/types';
import embeddedImages from '../../../shared/embedded-images.mjs';
import {
  clampPoint, containsRect, hasBlockTransform, isBlockTransformed, mapRectBetween,
  moveRect, rectArea, rectsIntersect, resizeRect, resolveAnnotationRect, sameRect, type ResizeHandle,
} from './workspaceGeometry';

export function nextNoteNumber(notes: { number: number }[]) {
  const max = notes.reduce((value, note) => Math.max(value, note.number), 0);
  if (max < 0x7fffffff) return max + 1;
  // Imported projects may already use the largest positive Qt int.
  const used = new Set(notes.map(note => note.number));
  let number = 1;
  while (used.has(number)) number++;
  return number;
}

export function unusedNoteId(notes: { id: string }[], base: string) {
  if (!notes.some(note => note.id === base)) return base;
  const used = new Set(notes.map(note => note.id));
  let suffix = 2;
  while (used.has(base + '-' + suffix)) suffix++;
  return base + '-' + suffix;
}

export function reindexNotes(notes: AnnotationItem[]) {
  return notes.map((note, index) => note.number === index + 1 ? note : { ...note, number: index + 1 });
}

export function withEmbeddedImages(page: GalleryPage, images: EmbeddedImage[]) {
  const byId = new Map(images.map((image) => [image.id, image]));
  const annotations = page.annotations.flatMap((note) => {
    if (!note.embeddedImageId) return [note];
    const image = byId.get(note.embeddedImageId);
    byId.delete(note.embeddedImageId);
    return image ? [{ ...note, rect: embeddedImages.annotationRect(image, page) }] : [];
  });
  for (const image of byId.values()) annotations.push({
    id: unusedNoteId(annotations, `embed-${image.id}`), number: 0, text: '', kind: 'region',
    embeddedImageId: image.id, rect: embeddedImages.annotationRect(image, page),
  });
  return { ...page, embeddedImages: images, annotations: reindexNotes(annotations) };
}

// Derive each preview from the committed page. Intermediate positions never
// remove a note from the source used by the next pointer sample.
export function moveBlock(page: GalleryPage, block: ExplodeBlock, dest: PixelRect) {
  const { source, dest: from } = block;
  const dx = dest.x1 - source.x1;
  const dy = dest.y1 - source.y1;
  const scaleX = (dest.x2 - dest.x1) / (source.x2 - source.x1);
  const scaleY = (dest.y2 - dest.y1) / (source.y2 - source.y1);
  const movement = hasBlockTransform(source, dest) ? { source, rect: dest, dx, dy, scaleX, scaleY } : undefined;
  const annotations = page.annotations.flatMap((note): AnnotationItem[] => {
    if (note.blockId === block.id) {
      const ocrOnly = !movement && !note.text.trim();
      if (ocrOnly && !note.ocrtext?.trim()) return [];
      return [{ ...note, rect: dest, movement, movementCard: ocrOnly || undefined,
        blockId: movement || block.manual ? block.id : undefined }];
    }
    if (!note.parent || !sameRect(note.parent.source, source)) return [note];
    const rect = note.parent.confirmed && note.rect ? mapRectBetween(note.rect, from, dest) : note.rect;
    return [{ ...note, rect, parent: movement ? note.parent : null }];
  });
  if (movement && !annotations.some(note => note.blockId === block.id)) {
    annotations.push({ id: unusedNoteId(annotations, 'move-' + block.id), number: nextNoteNumber(annotations),
      kind: 'region', text: '', blockId: block.id, rect: dest, movement });
  }
  return { ...page, blocks: page.blocks.map((item) => item.id === block.id ? { ...item, source, dest } : item),
    annotations: page.embeddedImages?.length ? reindexNotes(annotations) : annotations };
}

export function removeOutline(page: GalleryPage, block: ExplodeBlock): GalleryPage {
  const blocks = page.blocks.filter((item) => item.id !== block.id);
  const moved = isBlockTransformed(block);
  // A detached cut returns to its nearest still-moved parent, just as it does in the composite.
  const owner = moved && blocks.filter((item) => isBlockTransformed(item) &&
    rectArea(item.source) > rectArea(block.source) && containsRect(item.source, block.source))
    .sort((a, b) => rectArea(a.source) - rectArea(b.source))[0];
  const restored = owner ? mapRectBetween(block.source, owner.source, owner.dest) : block.source;
  const annotations = page.annotations.flatMap((note): AnnotationItem[] => {
    const linked = note.blockId === block.id;
    if (!linked && !(moved && note.parent && sameRect(note.parent.source, block.source))) return [note];
    const ocrOnly = linked && !note.text.trim();
    if (ocrOnly && !note.ocrtext?.trim()) return [];
    const rect = linked ? restored : note.parent?.confirmed && note.rect
      ? mapRectBetween(note.rect, block.dest, restored) : note.rect;
    const parent = rect && (linked || note.parent?.confirmed) ? noteParent(rect, blocks) : null;
    return [{ ...note, rect, parent: parent?.confirmed ? parent : null,
      ...(linked ? { blockId: undefined, movement: undefined, movementCard: ocrOnly || undefined } : {}) }];
  });
  return { ...page, blocks, blocksDetected: true,
    annotations: page.embeddedImages?.length ? reindexNotes(annotations) : annotations };
}

export function noteParent(rect: PixelRect, blocks: ExplodeBlock[]): AnnotationItem['parent'] {
  let candidate: AnnotationItem['parent'] = null;
  let bestArea = 0;
  for (const { source, dest } of blocks.filter(isBlockTransformed)) {
    const width = Math.min(rect.x2, dest.x2) - Math.max(rect.x1, dest.x1);
    const height = Math.min(rect.y2, dest.y2) - Math.max(rect.y1, dest.y1);
    if (width <= 0 || height <= 0) continue;
    const confirmed = width === rect.x2 - rect.x1 && height === rect.y2 - rect.y1;
    const area = confirmed ? (dest.x2 - dest.x1) * (dest.y2 - dest.y1) : width * height;
    if (!candidate || (confirmed && (!candidate.confirmed || area < bestArea)) ||
        (!confirmed && !candidate.confirmed && area > bestArea)) {
      candidate = { source, confirmed };
      bestArea = area;
    }
  }
  return candidate;
}

export type CanvasEdit =
  | { kind: 'block'; pageId: string; block: ExplodeBlock; dest: PixelRect }
  | { kind: 'region'; pageId: string; index: number; id: string; rect: PixelRect }
  | { kind: 'point'; pageId: string; index: number; id: string; point: PixelPoint };

export function dragCanvasEdit(start: CanvasEdit, dx: number, dy: number, width: number, height: number,
  handle?: ResizeHandle): CanvasEdit {
  if (start.kind === 'point') {
    const point = clampPoint(start.point.x + Math.round(dx), start.point.y + Math.round(dy), width, height);
    return { ...start, point };
  }
  const original = start.kind === 'block' ? start.dest : start.rect;
  const rect = handle ? resizeRect(original, handle, dx, dy, width, height, start.kind === 'block' ? 18 : 1)
    : moveRect(original, dx, dy, width, height);
  if (start.kind === 'region') return { ...start, rect };
  if (!hasBlockTransform(original, rect)) return start;
  const { source } = start.block;
  const snapBack = hasBlockTransform(source, original) && !hasBlockTransform(source, rect);
  return { ...start, dest: snapBack ? source : rect };
}

export function applyCanvasEdit(page: GalleryPage, edit: CanvasEdit): GalleryPage {
  if (page.id !== edit.pageId) return page;
  if (edit.kind === 'block') {
    const block = page.blocks.find(item => item.id === edit.block.id);
    if (!block || !sameRect(block.dest, edit.block.dest) || sameRect(block.dest, edit.dest)) return page;
    return moveBlock(page, edit.block, edit.dest);
  }
  const note = page.annotations[edit.index];
  if (!note || note.id !== edit.id || note.kind !== edit.kind || note.blockId || note.movement) return page;
  let updated: AnnotationItem;
  if (edit.kind === 'point') {
    const { point } = edit;
    if (!note.point || (note.point.x === point.x && note.point.y === point.y)) return page;
    updated = { ...note, point };
  } else {
    const { rect } = edit;
    if (!note.rect || sameRect(note.rect, rect)) return page;
    // Keep an explicit standalone/child decision within the same component,
    // but a box no longer overlapping its parent cannot remain attached.
    const candidate = noteParent(rect, page.blocks);
    const previous = note.parent ?? noteParent(note.rect, page.blocks);
    const parent = candidate && previous && sameRect(candidate.source, previous.source)
      ? (note.parent?.confirmed ? note.parent : note.parent ? candidate : null) : candidate;
    updated = { ...note, rect, parent };
  }
  if (updated.ocrtext) updated.ocrtext = '';
  if (updated.movementCard) delete updated.movementCard;
  const annotations = page.annotations.slice();
  annotations[edit.index] = updated;
  return { ...page, annotations };
}

function shiftRectAfterCrop(r: PixelRect, crop: PixelRect): PixelRect | null {
  const cw = crop.x2 - crop.x1;
  const ch = crop.y2 - crop.y1;
  const x1 = Math.max(0, Math.min(cw, r.x1 - crop.x1));
  const y1 = Math.max(0, Math.min(ch, r.y1 - crop.y1));
  const x2 = Math.max(0, Math.min(cw, r.x2 - crop.x1));
  const y2 = Math.max(0, Math.min(ch, r.y2 - crop.y1));
  if (x2 <= x1 || y2 <= y1) return null;
  return { x1, y1, x2, y2 };
}

function annotationsAfterCrop(page: GalleryPage, crop: PixelRect, bakedRedactions: boolean) {
  const width = crop.x2 - crop.x1, height = crop.y2 - crop.y1;
  return reindexNotes(page.annotations.flatMap((original): AnnotationItem[] => {
    // Explicitly clear OCR on redo. Omitting it lets the native document reuse the old value.
    const note = bakedRedactions && original.ocrtext ? { ...original, ocrtext: '' } : original;
    if (note.embeddedImageId) return [note];
    if (note.kind === 'point' && note.point) {
      const x = note.point.x - crop.x1, y = note.point.y - crop.y1;
      if (x < 0 || y < 0 || x >= width || y >= height) return [];
      return [{ ...note, point: clampPoint(Math.round(x), Math.round(y), width, height) }];
    }
    const rect = note.kind === 'region' && resolveAnnotationRect(note, page.blocks);
    if (!rect) return [note];
    const shifted = shiftRectAfterCrop(rect, crop);
    if (!shifted) return [];
    const clipped = !containsRect(crop, rect);
    // A card whose offset rounded away can still carry OCR. Keep that text
    // only when all of its pixels survived and the image was not redacted.
    const ocrOnly = (note.movementCard || !!note.movement) && !note.text.trim();
    if (ocrOnly && (!note.ocrtext?.trim() || clipped)) return [];
    return [{ ...note, rect: shifted, blockId: undefined, movement: undefined, movementCard: ocrOnly || undefined, parent: null,
      ...(note.ocrtext && clipped ? { ocrtext: '' } : {}) }];
  }));
}

function strokeIntersectsCrop(stroke: BrushStroke, crop: PixelRect) {
  // Avoid spreading an unbounded freehand path onto the JS call stack.
  let x1 = Infinity, y1 = Infinity, x2 = -Infinity, y2 = -Infinity;
  for (const { x, y } of stroke.points) {
    x1 = Math.min(x, x1); y1 = Math.min(y, y1);
    x2 = Math.max(x, x2); y2 = Math.max(y, y2);
  }
  return rectsIntersect({ x1, y1, x2, y2 }, crop, stroke.width / 2);
}

export function cropPageEdits(page: GalleryPage, crop: PixelRect, bitmap: { dataUrl: string; width: number; height: number },
  blocks: ExplodeBlock[], bakedMosaicIds: ReadonlySet<string>, bakedStrokeIds: ReadonlySet<string>): GalleryPage {
  const annotations = annotationsAfterCrop(page, crop, bakedMosaicIds.size > 0 || bakedStrokeIds.size > 0);
  const mosaics = (page.mosaics ?? []).flatMap((edit): MosaicRegion[] => {
    if (bakedMosaicIds.has(edit.id)) return [];
    const rect = shiftRectAfterCrop(edit.rect, crop);
    return rect ? [{ ...edit, rect, layer: 'pre-explode' }] : [];
  });
  const brushStrokes = (page.brushStrokes ?? [])
    .filter(stroke => !bakedStrokeIds.has(stroke.id) && strokeIntersectsCrop(stroke, crop))
    .map((stroke): BrushStroke => ({
      ...stroke, layer: 'pre-explode',
      points: stroke.points.map(({ x, y }) => ({ x: x - crop.x1, y: y - crop.y1 })),
    }));
  const next = { ...page, width: bitmap.width, height: bitmap.height, imageUrl: bitmap.dataUrl,
    sceneId: undefined, blocks, blocksDetected: true, annotations, mosaics, brushStrokes };
  return page.embeddedImages?.length
    ? withEmbeddedImages(next, page.embeddedImages.flatMap((image) => embeddedImages.cropImage(image, crop)))
    : next;
}
