import type { Translate } from '../i18n';
import type { AnnotationItem, GalleryPage, GroupNote, PixelRect } from '../bridge/types';
import { DesktopRpcError } from '../bridge/desktopBridge';

export interface ValidationIssue {
  scope: 'page_note' | 'group_note' | 'document' | 'image_set';
  reason: string;
  field: string;
  expected: string;
  actual: string | number;
  message?: string;
  pageId?: string;
  pageIndex?: number;
  noteId?: string;
  noteIndex?: number;
  noteNumber?: number;
  noteKind?: AnnotationItem['kind'];
  hasMovement?: boolean;
  groupNoteId?: string;
  groupNoteIndex?: number;
}

export type ValidationErrorHandler = (error: unknown) => boolean;
export interface ValidationTarget {
  pageId?: string;
  index: number;
}

export function parseValidationIssuesFromError(error: unknown): ValidationIssue[] {
  if (!(error instanceof DesktopRpcError) || error.code !== 'validation_failed') return [];
  const issues = error.details?.issues;
  if (!Array.isArray(issues)) return [];
  return issues.filter((issue): issue is ValidationIssue =>
    issue && ['page_note', 'group_note', 'document', 'image_set'].includes(issue.scope) &&
    typeof issue.reason === 'string' && typeof issue.field === 'string');
}

const projectRect = (rect: PixelRect) => ({ x1: rect.x1, y1: rect.y1, x2: rect.x2, y2: rect.y2 });
const projectPoint = ({ x, y }: { x: number; y: number }) => ({ x, y });

export function buildDraftExportSnapshot(pages: GalleryPage[], groupNotes: GroupNote[], issues: ValidationIssue[]) {
  return {
    schemaVersion: 'edithere-draft-snapshot-1',
    exportedAt: new Date().toISOString(),
    pages: pages.map(({ id, name, width, height, annotations }) => ({
      id, name, width, height,
      annotations: annotations.map(({ id, number, kind, text, rect, point, movement, embeddedImageId, parent, ocrtext }) => ({
        id, number, kind, text,
        rect: rect && projectRect(rect),
        point: point && projectPoint(point),
        embeddedImageId,
        movement: movement && {
          source: projectRect(movement.source), rect: projectRect(movement.rect),
          dx: movement.dx, dy: movement.dy, scaleX: movement.scaleX, scaleY: movement.scaleY,
        },
        parent: parent && { source: projectRect(parent.source), confirmed: parent.confirmed },
        ocrtext,
      })),
    })),
    groupNotes: groupNotes.map(({ id, number, text }) => ({ id, number, text })),
    validationIssues: issues.map(({
      scope, reason, field, expected, actual, pageId, pageIndex, noteId, noteIndex, noteNumber,
      noteKind, hasMovement, groupNoteId, groupNoteIndex,
    }) => ({
      scope, reason, field, expected, actual, pageId, pageIndex, noteId, noteIndex, noteNumber,
      noteKind, hasMovement, groupNoteId, groupNoteIndex,
    })),
  };
}

// Favorite, name and detection-guide updates leave the committed image and notes intact.
export function samePageContent(page: GalleryPage, current: GalleryPage) {
  return page.id === current.id && page.width === current.width && page.height === current.height &&
    page.imageUrl === current.imageUrl && page.sceneId === current.sceneId && page.annotations === current.annotations &&
    page.mosaics === current.mosaics && page.brushStrokes === current.brushStrokes &&
    page.embeddedImages === current.embeddedImages;
}

export function validationSnapshotMatches(
  before: { pages: GalleryPage[]; groupNotes: GroupNote[] },
  after: { pages: GalleryPage[]; groupNotes: GroupNote[] },
) {
  return before.groupNotes === after.groupNotes && before.pages.length === after.pages.length &&
    before.pages.every((page, i) => samePageContent(page, after.pages[i]));
}

function resolveIndex(items: { id: string }[], id?: string, position?: number): number {
  const fallback = position && position > 0 && position <= items.length ? position - 1 : -1;
  if (!id) return fallback;
  let index = -1;
  for (let i = 0; i < items.length; i++) {
    if (items[i].id !== id) continue;
    if (index >= 0) return fallback;
    index = i;
  }
  return index >= 0 ? index : fallback;
}

export function resolveValidationTarget(
  issue: ValidationIssue, pages: GalleryPage[], groupNotes: GroupNote[],
): ValidationTarget | undefined {
  if (issue.scope === 'group_note') {
    const index = resolveIndex(groupNotes, issue.groupNoteId, issue.groupNoteIndex);
    return index < 0 ? undefined : { index };
  }
  if (issue.scope !== 'page_note') return undefined;
  const page = issue.pageId ? pages.find(({ id }) => id === issue.pageId) : pages[(issue.pageIndex ?? 1) - 1];
  if (!page) return undefined;
  const id = issue.reason === 'duplicate_id' || issue.reason === 'empty_id' ? undefined : issue.noteId;
  const index = resolveIndex(page.annotations, id, issue.noteIndex);
  return index < 0 ? undefined : { pageId: page.id, index };
}

function validRect(rect: PixelRect | undefined, page: GalleryPage): boolean {
  return !!rect && [rect.x1, rect.y1, rect.x2, rect.y2].every(Number.isFinite) &&
    rect.x1 >= 0 && rect.y1 >= 0 && rect.x2 <= page.width && rect.y2 <= page.height &&
    rect.x2 > rect.x1 && rect.y2 > rect.y1;
}

export function collectPreviewIssues(pages: GalleryPage[], groupNotes: GroupNote[], confirmParents = true) {
  const issues: ValidationIssue[] = [];
  pages.forEach((page, pageIndex) => {
    const ids = new Set<string>();
    const unlinkedImages = new Set(page.embeddedImages?.map(({ id }) => id));
    page.annotations.forEach((note, index) => {
      const hasMovement = Boolean(note.movement) || (note.kind === 'region' && note.movementCard === true);
      const add = (reason: string, field: string, expected: string, actual: string | number) => {
        issues.push({
          scope: 'page_note', reason, field, expected, actual, pageId: page.id, pageIndex: pageIndex + 1,
          noteId: note.id, noteIndex: index + 1, noteNumber: note.number, noteKind: note.kind,
          hasMovement,
        });
      };
      if (!note.id) add('empty_id', 'id', 'non_empty', 'empty');
      else if (ids.has(note.id)) add('duplicate_id', 'id', 'unique_id', 'duplicate');
      ids.add(note.id);
      if (note.text.length > 10000) add('text_too_long', 'text', '<=10000', note.text.length);
      else if (!hasMovement && !note.embeddedImageId && !note.text.trim()) add('empty_text', 'text', 'non_empty', 0);
      if (note.embeddedImageId && (!unlinkedImages.delete(note.embeddedImageId) || note.kind !== 'region' ||
          note.movement || note.parent))
        add('invalid_geometry', 'rect', 'within_canvas', 'invalid');
      else if (note.kind === 'region' && (!validRect(note.rect, page) ||
          (note.movement && (!validRect(note.movement.source, page) || !validRect(note.movement.rect, page)))))
        add('invalid_geometry', 'rect', 'within_canvas', 'invalid');
      if (note.kind === 'point' && (!note.point || !Number.isInteger(note.point.x) ||
          !Number.isInteger(note.point.y) || note.point.x < 0 || note.point.y < 0 ||
          note.point.x >= page.width || note.point.y >= page.height))
        add('invalid_geometry', 'point', 'within_canvas', 'invalid');
      if (confirmParents && note.parent && !note.parent.confirmed)
        add('unconfirmed_parent', 'parent', 'confirmed_parent', 'unknown');
    });
  });
  let count = 0;
  groupNotes.forEach(({ id, text }, index) => {
    if (!text.trim()) return;
    const add = (reason: string, field: string, expected: string, actual: number) => {
      issues.push({ scope: 'group_note', reason, field, expected, actual, groupNoteId: id, groupNoteIndex: index + 1 });
    };
    if (++count > 1000) add('too_many_group_notes', 'groupNotes', '<=1000', count);
    if (text.length > 10000) add('group_note_too_long', 'text', '<=10000', text.length);
  });
  return issues;
}


export function validationMessage(t: Translate, issue: ValidationIssue): string {
  switch (issue.reason) {
    case 'empty_text': return t('validation.requiredText');
    case 'empty_id': return t('validation.emptyId');
    case 'duplicate_id': return t('validation.duplicateId');
    case 'text_too_long':
    case 'group_note_too_long': return t('validation.textTooLong');
    case 'too_many_group_notes': return t('validation.tooManyGroupNotes');
    case 'invalid_geometry': return t('validation.invalidGeometry');
    case 'unconfirmed_parent': return t('workspace.confirmParentNote');
    case 'image_set_invalid': return issue.message || t('validation.invalidImageSet');
    default: return issue.message || t('validation.invalidDocument');
  }
}
