import type { GalleryPage } from '../bridge/types';
import { appendDetectedBlocks } from './workspaceGeometry';

export interface CanvasStep {
  page: GalleryPage;
  // Only a crop changes the backing bitmap. Its undo snapshot may hold a PNG
  // instead of the original media URL, which the native host reuses.
  bitmap: boolean;
}

// While a textarea is open, its first change owns the undo step. Cancelling
// an empty draft or editing back to the original text restores the old branch.
export interface CanvasNoteEdit {
  id: string;
  index: number;
  step?: CanvasStep;
  redo?: CanvasStep[];
  evicted?: CanvasStep;
}

export interface CanvasHistory {
  undo: CanvasStep[];
  redo: CanvasStep[];
  restoring?: CanvasStep;
}

const MAX_STEPS = 40;

export function retainCanvasHistory(history: CanvasHistory, pages: GalleryPage[]) {
  const ids = new Set(pages.map(({ id }) => id));
  history.undo = history.undo.filter(({ page }) => ids.has(page.id));
  history.redo = history.redo.filter(({ page }) => ids.has(page.id));
}

function pushStep(stack: CanvasStep[], step: CanvasStep) {
  stack.push(step);
  if (stack.length > MAX_STEPS) stack.shift();
}

export function recordCanvasStep(history: CanvasHistory, page: GalleryPage, bitmap = false) {
  pushStep(history.undo, { page, bitmap });
  history.redo.length = 0;
}

// Canvas commands affect one page. Reordering, renaming and selecting pages
// are separate workspace operations and must never enter the canvas history.
export function editCanvasPage(history: CanvasHistory, pages: GalleryPage[], pageId: string,
    edit: (page: GalleryPage) => GalleryPage, note?: CanvasNoteEdit): GalleryPage[] {
  if (history.restoring?.page.id === pageId) return pages;
  const index = pages.findIndex(({ id }) => id === pageId);
  if (index < 0) return pages;
  const page = pages[index];
  const next = edit(page);
  if (next === page) return pages;
  if (!note?.step || note.step.page.id !== pageId || history.undo.at(-1) !== note.step) {
    if (note) {
      note.redo = history.redo.slice();
      note.evicted = history.undo.length === MAX_STEPS ? history.undo[0] : undefined;
    }
    recordCanvasStep(history, page);
    if (note) note.step = history.undo.at(-1);
  }
  const result = pages.slice();
  result[index] = next;
  return result;
}

export function restoreCanvasStep(history: CanvasHistory, pages: GalleryPage[], undo: boolean,
    step: CanvasStep, discard?: CanvasNoteEdit): GalleryPage[] {
  const from = undo ? history.undo : history.redo;
  const position = from.lastIndexOf(step);
  // Another page can be edited while a native restore is in flight. Its new
  // entry must survive, even if the edit has cleared the requested redo step.
  if (position < 0 && history.restoring !== step) return pages;
  if (discard && (!undo || discard.step !== step || history.undo.at(-1) !== step)) return pages;
  const saved = step.page;
  const index = pages.findIndex(({ id }) => id === saved.id);
  if (index < 0) return pages;
  const page = pages[index];
  if (position >= 0) from.splice(position, 1);
  if (discard) {
    if (discard.evicted) history.undo.unshift(discard.evicted);
    if (discard.redo && !history.redo.length) history.redo = discard.redo;
    retainCanvasHistory(history, pages);
  } else {
    pushStep(undo ? history.redo : history.undo, { page, bitmap: step.bitmap });
  }

  const { width, height, imageUrl, imageBytes, sceneId, annotations, mosaics, brushStrokes, embeddedImages } = saved;
  const detectedLater = !step.bitmap && !saved.blocksDetected && page.blocksDetected;
  const result = pages.slice();
  result[index] = {
    ...page,
    ...(step.bitmap ? { width, height, imageUrl, imageBytes, sceneId } : {}),
    blocks: detectedLater ? appendDetectedBlocks(saved.blocks, page.blocks) : saved.blocks,
    blocksDetected: detectedLater ? true : saved.blocksDetected,
    annotations, mosaics, brushStrokes, embeddedImages,
  };
  return result;
}
