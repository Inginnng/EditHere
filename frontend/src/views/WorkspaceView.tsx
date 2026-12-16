import { placeLoupe } from '../utils/loupePlacement';
import type { WorkspaceExportAction } from '../bridge/types';
import { createPortal } from 'react-dom';
import { useI18n } from '../i18n';
import { canHandleShortcut, createShortcutMatcher, TEXT_INPUT_SELECTOR } from '../utils/shortcuts';
import { Fragment, useEffect, useLayoutEffect, useMemo, useRef, useState, type CSSProperties, type MutableRefObject } from 'react';
import embeddedImages, { type EmbedErrorCode } from '../../../shared/embedded-images.mjs';
import * as Dialog from '@radix-ui/react-dialog';
import * as DropdownMenu from '@radix-ui/react-dropdown-menu';
import * as Tabs from '@radix-ui/react-tabs';
import {
  AiSparkleIcon,
  BrushToolIcon,
  CaptureIcon,
  CloseIcon,
  CopyBundleIcon,
  CopyImageIcon,
  CopyTextIcon,
  CropToolIcon,
  DeleteIcon,
  EditIcon,
  ExplodeIcon,
  ExportFileIcon,
  FitCanvasIcon,
  HideIcon,
  ImportImageIcon,
  InspectorCloseIcon,
  InspectorOpenIcon,
  JsonFileIcon,
  MagnifierIcon,
  MinusIcon,
  MoreIcon,
  MosaicToolIcon,
  NoteAddIcon,
  PanToolIcon,
  PauseIcon,
  PinIcon,
  PlayIcon,
  PlusIcon,
  PointToolIcon,
  RectToolIcon,
  RedoIcon,
  ResetIcon,
  SaveImageIcon,
  SaveProjectIcon,
  SelectToolIcon,
  ShieldOkIcon,
  ShowIcon,
  SmartSelectIcon,
  StarIcon,
  UndoIcon,
  VideoIcon,
} from '../components/AppIcons';
import { desktopRpc, isDesktopWebView } from '../bridge/desktopBridge';
import { SceneArtwork } from '../components/DemoScenes';
import {
  buildFeedbackPayload,
  initialVideoMarkers,
} from '../bridge/mockBridge';
import type {
  AnnotationItem,
  BrushStroke,
  EmbeddedImage,
  ExplodeBlock,
  GalleryPage,
  GroupNote,
  MosaicRegion,
  PixelPoint,
  PixelRect,
  ToolMode,
} from '../bridge/types';
import {
  attachRedactedPagesToPayload,
  composePageLayers,
  createRedactedSource,
  composePageToPng,
  cropPageBitmap,
  paintExplodedComposite,
  paintResult,
  rectsIntersect,
  loadBitmapForPage,
  sampleLoupeGrid,
  paintRedactedSource,
  drawBrushStrokesOnContext,
} from '../utils/canvasCompose';
import { blocksAtPoint, containsRect, hasBlockTransform, isBlockTransformed, mapRectBetween, rectArea, resolveAnnotationRect, sliceSource, smartSelectionBlocks } from '../utils/workspaceGeometry';
import { detectImageRegions } from '../utils/regionDetector';

type ResizeHandle = 'nw' | 'n' | 'ne' | 'e' | 'se' | 's' | 'sw' | 'w';
type CropRatio = 'free' | '16:9' | '4:3' | '1:1';

const RESIZE_HANDLES: Array<{ id: ResizeHandle; cursor: string }> = [
  { id: 'nw', cursor: 'nwse-resize' },
  { id: 'n', cursor: 'ns-resize' },
  { id: 'ne', cursor: 'nesw-resize' },
  { id: 'e', cursor: 'ew-resize' },
  { id: 'se', cursor: 'nwse-resize' },
  { id: 's', cursor: 'ns-resize' },
  { id: 'sw', cursor: 'nesw-resize' },
  { id: 'w', cursor: 'ew-resize' },
];

const BRUSH_COLORS = ['#FF453A', '#FF9F0A', '#30D158', '#0A84FF', '#BF5AF2', '#FFFFFF'];
const MIN_ZOOM = 25;
const MAX_ZOOM = 1000;
const ZOOM_STEP = 1.2;
const ANNOTATION_DRAG_THRESHOLD_PX = 6;
const WORKSPACE_SHORTCUT_IDS = [
  'open', 'paste', 'save', 'export', 'copy', 'copyJson', 'saveImage', 'pinImage', 'hideAnnotations', 'addGlobalNote',
  'undo', 'redo', 'fit', 'delete', 'close', 'smart', 'point', 'rectangle', 'adjust', 'explode', 'component',
] as const;
const DEFAULT_TOOLS: readonly ToolMode[] = ['smart', 'point', 'box', 'select'];
const FIT_VIEW = { zoom: 100, panOffset: { x: 0, y: 0 } };

export interface EmbeddedDropTarget {
  area: HTMLElement;
  canvas: HTMLElement;
  embed(files: File[], event?: DragEvent): void;
}

interface EmbeddedDrag {
  pageId: string;
  pointerId: number;
  image: EmbeddedImage;
  handle?: ResizeHandle | 'rotate';
  point: PixelPoint;
  clientX: number;
  clientY: number;
  scaleX: number;
  scaleY: number;
}

function EmbeddedGif({ image, style }: { image: EmbeddedImage; style: CSSProperties }) {
  const ref = useRef<HTMLCanvasElement>(null);
  useEffect(() => {
    let active = true;
    void embeddedImages.bitmap(image).then((bitmap) => {
      if (active) ref.current?.getContext('2d')?.drawImage(bitmap, 0, 0);
    }).catch(() => {});
    return () => { active = false; };
  }, [image]);
  return <canvas ref={ref} width={image.naturalWidth} height={image.naturalHeight} style={style}
    role="img" aria-label={image.name} />;
}

function clampZoom(zoom: number) {
  return Math.max(MIN_ZOOM, Math.min(MAX_ZOOM, zoom));
}

interface ExplodeDragSession {
  kind: 'move' | 'resize';
  handle?: ResizeHandle;
  blockId: string;
  pageId: string;
  pointerId: number;
  capture: HTMLElement;
  startClientX: number;
  startClientY: number;
  origDest: PixelRect;
  dest: PixelRect;
  source: PixelRect;
  pageW: number;
  pageH: number;
  scaleX: number;
  scaleY: number;
  snapshot: GalleryPage;
  origSelectedNoteId: string;
  touched: boolean;
}

interface CanvasPointer {
  pageId: string;
  pointerId: number;
  capture: HTMLElement;
}

interface DrawSession extends CanvasPointer {
  mode: 'box' | 'mosaic' | 'smart' | 'cut';
  startPt: PixelPoint;
  startClientX: number;
  startClientY: number;
  dragging: boolean;
}

function rectBetween(start: PixelPoint, end: PixelPoint): PixelRect {
  return { x1: Math.min(start.x, end.x), y1: Math.min(start.y, end.y),
    x2: Math.max(start.x, end.x), y2: Math.max(start.y, end.y) };
}

function releasePointer({ capture, pointerId }: Pick<CanvasPointer, 'capture' | 'pointerId'>) {
  if (capture.hasPointerCapture(pointerId)) capture.releasePointerCapture(pointerId);
}

interface AnnotationDragSession extends CanvasPointer {
  kind: 'region' | 'point';
  noteId: string;
  startClientX: number;
  startClientY: number;
  origRect?: PixelRect;
  resize?: { handle: ResizeHandle; rect: PixelRect };
  origPoint?: PixelPoint;
  pageW: number;
  pageH: number;
  scaleX: number;
  scaleY: number;
  snapshot: GalleryPage;
  moved: boolean;
}

interface CropDragSession extends CanvasPointer {
  sessionId: number;
  kind: 'move' | 'resize';
  handle?: ResizeHandle;
  startClientX: number;
  startClientY: number;
  origRect: PixelRect;
  pageW: number;
  pageH: number;
  scaleX: number;
  scaleY: number;
}

interface LoupeState {
  px: number;
  py: number;
  left: number;
  top: number;
  dataUrl: string;
  hex: string;
  rgb: string;
}

import {
  collectPreviewIssues, resolveValidationTarget, validationMessage,
  type ValidationErrorHandler, type ValidationIssue, type ValidationTarget,
} from '../utils/annotationValidation';

export interface CanvasHistory {
  undo: GalleryPage[][];
  redo: GalleryPage[][];
}

interface WorkspaceViewProps {
  history: CanvasHistory;
  captureValidationContext: () => ValidationErrorHandler;
  checkPreviewValidation: (confirmParents?: boolean) => boolean;
  validationIssues: ValidationIssue[];
  pendingFocusTarget: ValidationTarget | null;
  onValidationFocused: () => void;
  exportAction: WorkspaceExportAction;
  onChangeExportAction: (action: WorkspaceExportAction) => void;
  pages: GalleryPage[];
  activePageId: string;
  groupNotes: GroupNote[];
  fitImageOnOpen: boolean;
  defaultTool: number;
  shortcuts: Record<string, string>;
  onCapture?: () => void;
  onAddPageCapture: () => void;
  onClose: () => void;
  onSelectPage: (pageId: string) => void;
  onRemovePage: (pageId: string) => Promise<boolean>;
  onFavoritePage: (pageId: string, favorite: boolean) => Promise<void>;
  onChangePage: (pageId: string, change: { name: string } | { offset: -1 | 1 }) => Promise<void>;
  onReorderPage: (pageId: string, targetIndex: number) => void;
  prepareWorkspaceSnapshot: (media: HTMLElement | null) => Promise<
    Awaited<ReturnType<typeof attachRedactedPagesToPayload>> & { generation: number; changedSinceSnapshot: boolean }
  >;
  getWorkspaceGeneration: () => number;
  embeddedDropRef: MutableRefObject<EmbeddedDropTarget | null>;
  onUpdatePages: (updater: (prev: GalleryPage[]) => GalleryPage[]) => void;
  onUpdateGroupNotes: (updater: (prev: GroupNote[]) => GroupNote[]) => void;
  onOpenFiles: () => void;
  onPasteImage: () => void;
  onViewShortcut: (event: KeyboardEvent) => void;
  onAnalyze?: () => void;
  onToast: (message: string) => void;
}

function sameRect(a: PixelRect, b: PixelRect) {
  return a.x1 === b.x1 && a.y1 === b.y1 && a.x2 === b.x2 && a.y2 === b.y2;
}

function movedDestinations(before: ExplodeBlock[], after: ExplodeBlock[]): PixelRect[] | undefined {
  if (before.length !== after.length) return;
  const dirty: PixelRect[] = [];
  for (let i = 0; i < before.length; i++) {
    const prev = before[i], next = after[i];
    if (prev === next) continue;
    if (prev.id !== next.id || !sameRect(prev.source, next.source)) return;
    for (const rect of [prev.dest, next.dest]) {
      dirty.push({ x1: Math.floor(rect.x1) - 1, y1: Math.floor(rect.y1) - 1,
        x2: Math.ceil(rect.x2) + 1, y2: Math.ceil(rect.y2) + 1 });
    }
  }
  return dirty;
}

function reindexNotes(notes: AnnotationItem[]) {
  return notes.map((note, index) => note.number === index + 1 ? note : { ...note, number: index + 1 });
}

function withEmbeddedImages(page: GalleryPage, images: EmbeddedImage[]) {
  const byId = new Map(images.map((image) => [image.id, image]));
  const annotations = page.annotations.flatMap((note) => {
    if (!note.embeddedImageId) return [note];
    const image = byId.get(note.embeddedImageId);
    byId.delete(note.embeddedImageId);
    return image ? [{ ...note, rect: embeddedImages.annotationRect(image, page) }] : [];
  });
  for (const image of byId.values()) annotations.push({
    id: `embed-${image.id}`, number: 0, text: '', kind: 'region',
    embeddedImageId: image.id, rect: embeddedImages.annotationRect(image, page),
  });
  return { ...page, embeddedImages: images, annotations: reindexNotes(annotations) };
}

function moveBlock(page: GalleryPage, block: ExplodeBlock, dest: PixelRect, originalNotes: AnnotationItem[]) {
  const { source, dest: from } = block;
  const dx = dest.x1 - source.x1;
  const dy = dest.y1 - source.y1;
  const scaleX = (dest.x2 - dest.x1) / (source.x2 - source.x1);
  const scaleY = (dest.y2 - dest.y1) / (source.y2 - source.y1);
  const movement = hasBlockTransform(source, dest) ? { source, rect: dest, dx, dy, scaleX, scaleY } : undefined;
  const moveNoteId = 'move-' + block.id;
  const originalById = new Map(originalNotes.map((note) => [note.id, note]));
  const originalLinked = originalNotes.filter((note) => note.blockId === block.id);
  const touched = new Set<string>();
  const updateLinked = (note: AnnotationItem): AnnotationItem[] => {
    touched.add(note.id);
    if (!movement && !note.text.trim()) return [];
    return [{ ...note, rect: dest, movement, blockId: movement || block.manual ? block.id : undefined }];
  };
  const annotations = page.annotations.flatMap((note): AnnotationItem[] => {
    if (note.blockId === block.id || originalById.get(note.id)?.blockId === block.id) return updateLinked(note);
    if (note.parent?.confirmed && sameRect(note.parent.source, source)) {
      const rect = originalById.get(note.id)?.rect;
      if (rect) return [{ ...note, rect: mapRectBetween(rect, from, dest) }];
    }
    return [note];
  });
  if (movement) {
    for (const note of originalLinked) {
      if (!touched.has(note.id)) annotations.push(...updateLinked(note));
    }
    if (!annotations.some((note) => note.blockId === block.id)) {
      annotations.push({ id: moveNoteId, number: annotations.reduce((max, note) => Math.max(max, note.number), 0) + 1,
        kind: 'region', text: '', blockId: block.id, rect: dest, movement });
    }
  }
  return { ...page, blocks: page.blocks.map((item) => item.id === block.id ? { ...item, source, dest } : item),
    annotations: page.embeddedImages?.length ? reindexNotes(annotations) : annotations };
}

function removeOutline(page: GalleryPage, block: ExplodeBlock): GalleryPage {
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
    if (linked && !note.text.trim()) return [];
    const rect = linked ? restored : note.parent?.confirmed && note.rect
      ? mapRectBetween(note.rect, block.dest, restored) : note.rect;
    const parent = rect && (linked || note.parent?.confirmed) ? noteParent(rect, blocks) : null;
    return [{ ...note, rect, parent: parent?.confirmed ? parent : null,
      ...(linked ? { blockId: undefined, movement: undefined } : {}) }];
  });
  return { ...page, blocks, blocksDetected: true,
    annotations: page.embeddedImages?.length ? reindexNotes(annotations) : annotations };
}

function restoreCanvasStates(current: GalleryPage[], byId: Map<string, GalleryPage>) {
  return current.map((page) => {
    const saved = byId.get(page.id);
    if (!saved) return page;
    const { width, height, imageUrl, imageBytes, sceneId, blocks, annotations, mosaics, brushStrokes, embeddedImages } = saved;
    return { ...page, width, height, imageUrl, imageBytes, sceneId, blocks, blocksDetected: saved.blocksDetected,
      annotations, mosaics, brushStrokes, embeddedImages };
  });
}

function noteParent(rect: PixelRect, blocks: ExplodeBlock[]): AnnotationItem['parent'] {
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

function clampRect(r: PixelRect, maxW: number, maxH: number): PixelRect {
  const x1 = Math.max(0, Math.min(maxW - 1, Math.round(r.x1)));
  const y1 = Math.max(0, Math.min(maxH - 1, Math.round(r.y1)));
  const x2 = Math.max(x1 + 1, Math.min(maxW, Math.round(r.x2)));
  const y2 = Math.max(y1 + 1, Math.min(maxH, Math.round(r.y2)));
  return { x1, y1, x2, y2 };
}

function shiftRectAfterCrop(r: PixelRect, crop: PixelRect): PixelRect | null {
  const cw = crop.x2 - crop.x1;
  const ch = crop.y2 - crop.y1;
  const x1 = Math.max(0, Math.min(cw, r.x1 - crop.x1));
  const y1 = Math.max(0, Math.min(ch, r.y1 - crop.y1));
  const x2 = Math.max(0, Math.min(cw, r.x2 - crop.x1));
  const y2 = Math.max(0, Math.min(ch, r.y2 - crop.y1));
  if (x2 - x1 < 8 || y2 - y1 < 8) return null;
  return { x1, y1, x2, y2 };
}

function ratioValue(ratio: CropRatio): number | null {
  if (ratio === '16:9') return 16 / 9;
  if (ratio === '4:3') return 4 / 3;
  if (ratio === '1:1') return 1;
  return null;
}

export default function WorkspaceView({
  exportAction,
  onChangeExportAction,
  pages,
  history,
  captureValidationContext,
  checkPreviewValidation,
  validationIssues,
  pendingFocusTarget,
  onValidationFocused,
  activePageId,
  groupNotes,
  fitImageOnOpen,
  defaultTool,
  shortcuts,
  onCapture,
  onAddPageCapture,
  onClose,
  onSelectPage,
  onRemovePage,
  onFavoritePage,
  onChangePage,
  onReorderPage,
  prepareWorkspaceSnapshot,
  getWorkspaceGeneration,
  embeddedDropRef,
  onUpdatePages,
  onUpdateGroupNotes,
  onOpenFiles,
  onPasteImage,
  onViewShortcut,
  onAnalyze,
  onToast,
}: WorkspaceViewProps) {
  const t = useI18n();
  const shortcutLabel = (label: string, id: string) => {
    const keys = shortcuts[id];
    return keys ? t("workspace.shortcutTooltip", { label, keys }) : label;
  };
  const activePage = pages.find((p) => p.id === activePageId) ?? pages[0];
  const [selectedEmbed, setSelectedEmbed] = useState<{ pageId: string; id: string } | null>(null);
  const [embedPreview, setEmbedPreview] = useState<EmbeddedImage | null>(null);
  const embedDragRef = useRef<EmbeddedDrag | null>(null);
  const selectedImage = selectedEmbed?.pageId === activePage?.id
    ? activePage?.embeddedImages?.find(({ id }) => id === selectedEmbed?.id) : undefined;
  const [addPageOpen, setAddPageOpen] = useState(false);
  const [renamePageId, setRenamePageId] = useState<string | null>(null);
  const [pageNameDraft, setPageNameDraft] = useState('');
  const [removePageId, setRemovePageId] = useState<string | null>(null);
  const [removingPage, setRemovingPage] = useState(false);
  const removePageTarget = pages.find((page) => page.id === removePageId);
  const removeTriggerRef = useRef<HTMLButtonElement | null>(null);
  const removeCancelRef = useRef<HTMLButtonElement>(null);
  const addPageTriggerRef = useRef<HTMLButtonElement>(null);
  const favoriteFocusRef = useRef<HTMLButtonElement | null>(null);
  useLayoutEffect(() => {
    const button = favoriteFocusRef.current;
    favoriteFocusRef.current = null;
    if (!button?.isConnected || (document.activeElement !== document.body && document.activeElement !== button)) return;
    button.focus({ preventScroll: true });
    button.scrollIntoView({ block: 'nearest', inline: 'nearest' });
  }, [pages]);
  const confirmRemovePage = async () => {
    if (!removePageTarget || removingPage) return;
    setRemovingPage(true);
    if (await onRemovePage(removePageTarget.id)) setRemovePageId(null);
    setRemovingPage(false);
  };

  // Right-click context menu anchored at the pointer.
  const [pageMenu, setPageMenu] = useState<{ pageId: string; x: number; y: number } | null>(null);
  const pageMenuTarget = pageMenu ? pages.find((page) => page.id === pageMenu.pageId) : undefined;

  // Drag-to-reorder card sorting.
  const galleryStripRef = useRef<HTMLDivElement | null>(null);
  const [dragSort, setDragSort] = useState<{ pageId: string; fromIndex: number; overIndex: number } | null>(null);
  const dragSortRef = useRef<{
    pageId: string; pointerId: number; startX: number; startY: number; index: number; dragging: boolean;
  } | null>(null);
  const suppressClickRef = useRef(false);
  const computeOverIndex = (clientX: number, draggedId: string): number => {
    const strip = galleryStripRef.current;
    if (!strip) return 0;
    let index = 0;
    for (const thumb of Array.from(strip.querySelectorAll<HTMLElement>('.gallery-thumb[data-page-id]'))) {
      if (thumb.getAttribute('data-page-id') === draggedId) continue;
      const rect = thumb.getBoundingClientRect();
      if (clientX > rect.left + rect.width / 2) index++;
    }
    return index;
  };
  const startCardDrag = (event: React.PointerEvent<HTMLDivElement>, pageId: string, index: number) => {
    if (event.button !== 0) return;
    const target = event.target as Element;
    if (target.closest('.gallery-favorite-btn, .gallery-remove-btn, [role="menu"]')) return;
    dragSortRef.current = { pageId, pointerId: event.pointerId, startX: event.clientX,
      startY: event.clientY, index, dragging: false };
    suppressClickRef.current = false;
  };
  const moveCardDrag = (event: PointerEvent) => {
    const session = dragSortRef.current;
    if (!session || session.pointerId !== event.pointerId) return;
    if (!session.dragging) {
      if (Math.hypot(event.clientX - session.startX, event.clientY - session.startY) < 6) return;
      session.dragging = true;
      suppressClickRef.current = true;
    }
    setDragSort({ pageId: session.pageId, fromIndex: session.index, overIndex: computeOverIndex(event.clientX, session.pageId) });
  };
  const endCardDrag = (event: PointerEvent) => {
    const session = dragSortRef.current;
    if (!session || session.pointerId !== event.pointerId) return;
    dragSortRef.current = null;
    if (!session.dragging) return;
    const overIndex = computeOverIndex(event.clientX, session.pageId);
    setDragSort(null);
    suppressClickRef.current = true;
    if (overIndex !== session.index) onReorderPage(session.pageId, overIndex);
  };
  const cardDragRef = useRef({ move: moveCardDrag, end: endCardDrag });
  cardDragRef.current = { move: moveCardDrag, end: endCardDrag };
  useEffect(() => {
    const move = (event: PointerEvent) => cardDragRef.current.move(event);
    const end = (event: PointerEvent) => cardDragRef.current.end(event);
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', end);
    window.addEventListener('pointercancel', end);
    return () => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', end);
      window.removeEventListener('pointercancel', end);
    };
  }, []);

  const [tool, setTool] = useState<ToolMode>(() => DEFAULT_TOOLS[defaultTool] ?? 'smart');
  const [explodeActive, setExplodeActive] = useState(false);
  const explodeActiveRef = useRef(false);
  const toolRef = useRef(tool);
  const toolBeforeExplodeRef = useRef<ToolMode>('box');
  const explodeInteractive = explodeActive && tool === 'explode';
  const drawingSlice = explodeActive && tool === 'box';
  const activePageIdRef = useRef(activePage?.id);
  activePageIdRef.current = activePage?.id;
  const mountedRef = useRef(false);
  useLayoutEffect(() => {
    mountedRef.current = true;
    return () => { mountedRef.current = false; };
  }, []);
  const [{ zoom, panOffset }, setCanvasView] = useState(FIT_VIEW);
  const [pixelFitScale, setPixelFitScale] = useState(1);
  const actualSizeRef = useRef(false);
  const prevLayoutPageIdRef = useRef<string | undefined>(undefined);
  const skipViewResetRef = useRef<{ pageId: string; width: number; height: number } | null>(null);
  const [isPanning, setIsPanning] = useState(false);
  const [spacePressed, setSpacePressed] = useState(false);

  const [selectedNoteId, setSelectedNoteId] = useState<string>(activePage?.annotations[0]?.id ?? '');
  const [annotationResizePreview, setAnnotationResizePreview] = useState<{
    pageId: string; noteId: string; rect: PixelRect;
  } | null>(null);
  const [hoveredNoteId, setHoveredNoteId] = useState<string | null>(null);
  const [inlineEditNoteId, setInlineEditNoteId] = useState<string | null>(null);
  const [selectedMosaicId, setSelectedMosaicId] = useState<string | null>(null);
  const [editingNoteId, setEditingNoteId] = useState<string | null>(null);
  const [editingNoteIndex, setEditingNoteIndex] = useState<number | null>(null);
  const [selectedNoteIndex, setSelectedNoteIndex] = useState<number | null>(null);
  const newEmptyRegion = useRef<string | null>(null);
  const [inspectorTab, setInspectorTab] = useState<'page' | 'group'>('page');
  const [inspectorOpen, setInspectorOpen] = useState(() =>
    typeof window !== 'undefined' ? window.innerWidth > 960 : true
  );
  const [hoverBlockId, setHoverBlockId] = useState<string | null>(null);
  const smartLevelRef = useRef(0);
  const [smartHoverLevel, setSmartHoverLevel] = useState({ index: 0, count: 0 });
  const [selectedBlockId, setSelectedBlockId] = useState<string | null>(null);
  const [explosionWaveKey, setExplosionWaveKey] = useState(0);
  const [showExplosionWave, setShowExplosionWave] = useState(false);
  const explosionWaveTimerRef = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);
  const [jsonOpen, setJsonOpen] = useState(false);

  // Instant custom tooltip state (Point 2)
  const [dockTip, setDockTip] = useState<{
    text: string;
    left: number;
    top: number;
    placement: 'above' | 'below';
  } | null>(null);
  const tipDelayRef = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);
  const tipVisibleRef = useRef(false);
  tipVisibleRef.current = Boolean(dockTip);

  // Anchored contextual subbar offset (Point 6)
  const [subbarLeft, setSubbarLeft] = useState<number | null>(null);

  // Tool options & Brush state
  const [hideAnnotations, setHideAnnotations] = useState(false);
  const [magnifierEnabled, setMagnifierEnabled] = useState(false);
  const [mosaicStyle, setMosaicStyle] = useState<'pixelate' | 'blur'>('pixelate');
  const [mosaicStrength, setMosaicStrength] = useState(12);
  const [brushMode, setBrushMode] = useState<'pen' | 'highlighter'>('pen');
  const [brushColor, setBrushColor] = useState('#FF453A');
  const [brushWidth, setBrushWidth] = useState(4);
  const [activeStroke, setActiveStroke] = useState<{
    color: string; width: number; opacity?: number; initialPath: string;
  } | null>(null);
  const previewPathRef = useRef<SVGPathElement>(null);
  const brushSessionRef = useRef<(CanvasPointer & { stroke: BrushStroke; path: string }) | null>(null);

  // Interactive crop state
  const [cropRect, setCropRect] = useState<PixelRect | null>(null);
  const [cropRatio, setCropRatio] = useState<CropRatio>('free');
  const cropSessionIdRef = useRef(0);
  const pendingCropRef = useRef<{ pageId: string; sessionId: number } | null>(null);
  const [pendingCropPageId, setPendingCropPageId] = useState<string | null>(null);
  const cropLocked = pendingCropPageId === activePage?.id;
  const isCropLocked = (pageId: string) => pendingCropRef.current?.pageId === pageId;
  const cropRatioRef = useRef<CropRatio>(cropRatio);
  cropRatioRef.current = cropRatio;

  // Loupe hover state
  const [loupe, setLoupe] = useState<LoupeState | null>(null);
  const loupeRafRef = useRef<number | null>(null);
  const hoverCloseTimerRef = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);

  // Draft box / mosaic draw / manual Explode cut-draw state
  const [draftBox, setDraftBox] = useState<PixelRect | null>(null);
  const drawSessionRef = useRef<DrawSession | null>(null);

  const [, setHistoryTick] = useState(0);

  // Window-tracked drag sessions
  const explodeDragRef = useRef<ExplodeDragSession | null>(null);
  const annDragRef = useRef<AnnotationDragSession | null>(null);
  const cropDragRef = useRef<CropDragSession | null>(null);
  const panDragRef = useRef<(Omit<CanvasPointer, 'pageId'> & {
    startClientX: number; startClientY: number; origX: number; origY: number;
  }) | null>(null);
  const updatePagesRef = useRef(onUpdatePages);
  updatePagesRef.current = onUpdatePages;

  // Video timeline preview shell
  const [videoMode, setVideoMode] = useState(false);
  const [videoPlaying, setVideoPlaying] = useState(false);
  const [videoTimeMs, setVideoTimeMs] = useState(3240);

  const canvasColRef = useRef<HTMLDivElement>(null);
  const brushBtnRef = useRef<HTMLButtonElement>(null);
  const mosaicBtnRef = useRef<HTMLButtonElement>(null);
  const cropBtnRef = useRef<HTMLButtonElement>(null);
  const subbarRef = useRef<HTMLDivElement>(null);
  const stageRef = useRef<HTMLDivElement>(null);
  const inspectorRef = useRef<HTMLDivElement>(null);
  const artboardRef = useRef<HTMLDivElement>(null);
  const artboardMediaRef = useRef<HTMLDivElement>(null);
  const resultCanvasRef = useRef<HTMLCanvasElement>(null);
  const compositionRef = useRef<{
    bitmap: HTMLImageElement;
    source: HTMLCanvasElement;
    composite: HTMLCanvasElement;
    blocks: ExplodeBlock[];
    preMosaics: MosaicRegion[];
    preStrokes: BrushStroke[];
    postMosaics: MosaicRegion[];
    postStrokes: BrushStroke[];
  } | null>(null);
  const sourceBitmapRef = useRef<HTMLImageElement | null>(null);
  const [bitmapReadyTick, setBitmapReadyTick] = useState(0);

  // Auto collapse inspector on narrow viewports (<960px) so the canvas never gets squished vertically
  useEffect(() => {
    const mq = window.matchMedia('(max-width: 960px)');
    const onChange = (e: MediaQueryListEvent) => {
      if (e.matches) setInspectorOpen(false);
    };
    mq.addEventListener('change', onChange);
    return () => mq.removeEventListener('change', onChange);
  }, []);

  useEffect(
    () => () => {
      clearTimeout(hoverCloseTimerRef.current);
      clearTimeout(tipDelayRef.current);
      clearTimeout(explosionWaveTimerRef.current);
    },
    []
  );

  const showTip = (target: HTMLElement, text: string, placement: 'above' | 'below' = 'above') => {
    clearTimeout(tipDelayRef.current);
    const col = canvasColRef.current;
    if (!col) return;
    const colRect = col.getBoundingClientRect();
    const btnRect = target.getBoundingClientRect();
    const left = Math.max(54, Math.min(colRect.width - 54, btnRect.left - colRect.left + btnRect.width / 2));
    const top = placement === 'above' ? btnRect.top - colRect.top - 8 : btnRect.bottom - colRect.top + 8;
    if (tipVisibleRef.current) {
      setDockTip({ text, left, top, placement });
    } else {
      tipDelayRef.current = setTimeout(() => {
        setDockTip({ text, left, top, placement });
      }, 65);
    }
  };

  const hideTip = () => {
    clearTimeout(tipDelayRef.current);
    setDockTip(null);
  };

  const tipProps = (text: string, placement: 'above' | 'below' = 'above') => ({
    onPointerEnter: (e: React.PointerEvent<HTMLElement>) => showTip(e.currentTarget, text, placement),
    onPointerLeave: hideTip,
    onPointerDown: hideTip,
  });

  useLayoutEffect(() => {
    const computeSubbarPos = () => {
      const col = canvasColRef.current;
      const bar = subbarRef.current;
      if (!col || !bar) {
        setSubbarLeft(null);
        return;
      }
      const anchor =
        tool === 'brush'
          ? brushBtnRef.current
          : tool === 'mosaic'
            ? mosaicBtnRef.current
            : tool === 'crop'
              ? cropBtnRef.current
              : null;
      if (!anchor) {
        setSubbarLeft(null);
        return;
      }
      const colRect = col.getBoundingClientRect();
      const anchorRect = anchor.getBoundingClientRect();
      const subW = bar.offsetWidth;
      if (colRect.width <= 0 || subW <= 0) {
        setSubbarLeft(null);
        return;
      }
      const desired = anchorRect.left - colRect.left + anchorRect.width / 2 - subW / 2;
      const clamped = Math.round(Math.max(12, Math.min(colRect.width - subW - 12, desired)));
      setSubbarLeft(clamped);
    };
    computeSubbarPos();
    window.addEventListener('resize', computeSubbarPos);
    return () => window.removeEventListener('resize', computeSubbarPos);
  }, [tool, inspectorOpen, pages.length, cropRect !== null, activePage?.mosaics?.length, activePage?.brushStrokes?.length]);

  const scheduleHoverOpen = (noteId: string) => {
    clearTimeout(hoverCloseTimerRef.current);
    setHoveredNoteId(noteId);
  };

  const scheduleHoverClose = (noteId: string) => {
    clearTimeout(hoverCloseTimerRef.current);
    hoverCloseTimerRef.current = setTimeout(() => {
      setHoveredNoteId((cur) => (cur === noteId && inlineEditNoteId !== noteId ? null : cur));
    }, 260);
  };

  const pushUndoSnapshot = (snapshot: GalleryPage[]) => {
    history.undo.push(snapshot);
    if (history.undo.length > 40) history.undo.shift();
    history.redo.length = 0;
    setHistoryTick((t) => t + 1);
  };

  const finishExplodeDrag = (pointerId?: number) => {
    const drag = explodeDragRef.current;
    if (!drag || (pointerId !== undefined && drag.pointerId !== pointerId)) return;
    explodeDragRef.current = null;
    if (hasBlockTransform(drag.origDest, drag.dest)) pushUndoSnapshot([drag.snapshot]);
    releasePointer(drag);
  };

  const cancelExplodeDrag = () => {
    const drag = explodeDragRef.current;
    if (!drag) return false;
    explodeDragRef.current = null;
    if (drag.touched) {
      const original = drag.snapshot.annotations;
      const affectedIds = new Set(original.filter((note) => note.blockId === drag.blockId ||
        (note.parent?.confirmed && sameRect(note.parent.source, drag.source))).map((note) => note.id));
      const originalIds = new Set(original.map((note) => note.id));
      const createdMoveId = originalIds.has('move-' + drag.blockId) ? null : 'move-' + drag.blockId;
      updatePagesRef.current((prev) => prev.map((page) => {
        if (page.id !== drag.pageId) return page;
        const current = new Map(page.annotations.map((note) => [note.id, note]));
        const restored = original.flatMap((note) => affectedIds.has(note.id) ? [note] :
          current.has(note.id) ? [current.get(note.id)!] : []);
        return {
          ...page,
          blocks: drag.snapshot.blocks,
          annotations: [...restored, ...page.annotations.filter((note) => !originalIds.has(note.id) && note.id !== createdMoveId)],
        };
      }));
    }
    setSelectedNoteId(drag.origSelectedNoteId);
    releasePointer(drag);
    return true;
  };

  const cancelBoxDraw = (pointerId?: number) => {
    const draw = drawSessionRef.current;
    if (!draw || (pointerId !== undefined && draw.pointerId !== pointerId)) return false;
    drawSessionRef.current = null;
    setDraftBox(null);
    setHoverBlockId(null);
    releasePointer(draw);
    return true;
  };

  const cancelBrushStroke = (pointerId?: number) => {
    const brush = brushSessionRef.current;
    if (!brush || (pointerId !== undefined && brush.pointerId !== pointerId)) return false;
    brushSessionRef.current = null;
    setActiveStroke(null);
    releasePointer(brush);
    return true;
  };

  const endPanDrag = (pointerId?: number, restore = false) => {
    const drag = panDragRef.current;
    if (!drag || (pointerId !== undefined && drag.pointerId !== pointerId)) return false;
    panDragRef.current = null;
    setIsPanning(false);
    if (restore) setCanvasView((view) => ({ ...view, panOffset: { x: drag.origX, y: drag.origY } }));
    releasePointer(drag);
    return true;
  };

  const endCropDrag = (pointerId?: number) => {
    const drag = cropDragRef.current;
    if (!drag || (pointerId !== undefined && drag.pointerId !== pointerId)) return;
    cropDragRef.current = null;
    releasePointer(drag);
  };

  const selectTool = (next: ToolMode) => {
    const previous = toolRef.current;
    if (previous === next) return;
    if (previous === 'explode') {
      finishExplodeDrag();
      setSelectedBlockId(null);
    }
    if (previous === 'crop') {
      endCropDrag();
      setCropRect(null);
      cropSessionIdRef.current += 1;
    }
    cancelAnnotationDrag();
    cancelBoxDraw();
    cancelBrushStroke();
    cancelEmbeddedDrag();
    setSelectedEmbed(null);
    setHoverBlockId(null);
    smartLevelRef.current = 0;
    toolRef.current = next;
    setTool(next);
  };

  const returnToCanvasTool = () => selectTool(explodeActiveRef.current ? 'explode' : 'box');

  const commitPages = (updater: (prev: GalleryPage[]) => GalleryPage[]) => {
    updatePagesRef.current((prev) => {
      const next = updater(prev);
      const snapshot = prev.filter((page, index) => next[index] !== page);
      if (!snapshot.length) return prev;
      pushUndoSnapshot(snapshot);
      return next;
    });
  };

  const cancelEmbeddedDrag = (pointerId?: number) => {
    const drag = embedDragRef.current;
    if (!drag || (pointerId !== undefined && drag.pointerId !== pointerId)) return false;
    embedDragRef.current = null;
    setEmbedPreview(null);
    if (artboardRef.current?.hasPointerCapture(drag.pointerId)) artboardRef.current.releasePointerCapture(drag.pointerId);
    return true;
  };

  const previewEmbeddedDrag = (drag: EmbeddedDrag, event: React.PointerEvent) => {
    const dx = (event.clientX - drag.clientX) * drag.scaleX;
    const dy = (event.clientY - drag.clientY) * drag.scaleY;
    let next: EmbeddedImage;
    if (drag.handle === 'rotate') {
      const rotation = embeddedImages.dragRotation(drag.image, drag.point,
        { x: drag.point.x + dx, y: drag.point.y + dy }, event.shiftKey);
      next = { ...drag.image, rotation };
    } else {
      const rect = drag.handle ? embeddedImages.resize(drag.image, drag.handle, dx, dy, activePage, event.shiftKey) :
        embeddedImages.move(drag.image.rect, dx, dy, activePage);
      next = { ...drag.image, rect };
    }
    return embeddedImages.visiblePlacement(next, activePage) ? next : drag.image;
  };

  const selectEmbedded = (id: string, noteId?: string) => {
    setSelectedEmbed({ pageId: activePage.id, id });
    setSelectedNoteId(noteId ?? activePage.annotations.find((note) => note.embeddedImageId === id)?.id ?? '');
    setSelectedNoteIndex(null);
    setInspectorTab('page');
    setSelectedMosaicId(null);
    setSelectedBlockId(null);
  };

  const startEmbeddedDrag = (event: React.PointerEvent<HTMLDivElement>, point: PixelPoint) => {
    const handle = (event.target as HTMLElement).dataset.embedHandle as EmbeddedDrag['handle'];
    const image = handle ? selectedImage :
      activePage.embeddedImages?.slice().reverse().find((item) => embeddedImages.contains(item, point));
    if (!image || isCropLocked(activePage.id)) return false;
    const bounds = event.currentTarget.getBoundingClientRect();
    const scaleX = activePage.width / bounds.width, scaleY = activePage.height / bounds.height;
    embedDragRef.current = { pageId: activePage.id, pointerId: event.pointerId, image, handle, scaleX, scaleY,
      point: { x: (event.clientX - bounds.left) * scaleX, y: (event.clientY - bounds.top) * scaleY },
      clientX: event.clientX, clientY: event.clientY };
    event.preventDefault();
    event.currentTarget.focus({ preventScroll: true });
    event.currentTarget.setPointerCapture(event.pointerId);
    setInlineEditNoteId(null);
    setHoveredNoteId(null);
    selectEmbedded(image.id);
    return true;
  };

  const selectEmbeddedImageInsideNote = (event: React.PointerEvent<HTMLDivElement>) => {
    if (tool !== 'select' || spacePressed || event.button !== 0 || !event.isPrimary ||
        !(event.target instanceof HTMLElement) || !event.target.matches('.box-annotation-rect')) return;
    const { left, right, top, bottom } = event.target.getBoundingClientRect();
    const { clientX: x, clientY: y } = event;
    if (Math.min(x - left, right - x, y - top, bottom - y) > 4 &&
        startEmbeddedDrag(event, clientToPixel(x, y))) event.stopPropagation();
  };

  useLayoutEffect(() => {
    const area = canvasColRef.current, canvas = artboardRef.current;
    if (!activePage || activePage.isVideo || !area || !canvas || jsonOpen || addPageOpen ||
        renamePageId !== null || removePageTarget) return;
    const generation = getWorkspaceGeneration();
    const target: EmbeddedDropTarget = {
      area,
      canvas,
      embed: (files, event) => {
        const point = event ? clientToPixel(event.clientX, event.clientY) : { x: activePage.width / 2, y: activePage.height / 2 };
        const originalLength = activePage.imageUrl?.startsWith('data:') ? activePage.imageUrl.length :
          Math.ceil((activePage.imageBytes ?? 0) / 3) * 4;
        const paths = event && isDesktopWebView() && window.chrome?.webview?.postMessageWithAdditionalObjects
          ? desktopRpc<{ paths: string[] }>('image.resolveDropPaths', {}, 1500, files)
            .then(({ paths }) => paths).catch((): string[] => [])
          : Promise.resolve<string[]>([]);
        void Promise.all([embeddedImages.readFiles(files, activePage.embeddedImages, originalLength), paths]).then(([images, sourcePaths]) => {
          if (!canvas.isConnected || generation !== getWorkspaceGeneration() || isCropLocked(activePage.id)) return;
          let added = false;
          commitPages((prev) => prev.map((page) => {
            if (page.id !== activePage.id || page.imageUrl !== activePage.imageUrl || page.isVideo) return page;
            const rects = embeddedImages.placements(images, point, page);
            const placed = images.map((image, i): EmbeddedImage => ({
              ...image,
              rect: rects[i],
              ...(sourcePaths[i] ? { sourcePath: sourcePaths[i] } : {}),
            }));
            const next = [...(page.embeddedImages ?? []), ...placed];
            if (page.annotations.length + placed.length > 1000)
              throw { code: 'too_many_notes' };
            embeddedImages.checkBudget(next, originalLength);
            added = true;
            return withEmbeddedImages(page, next);
          }));
          if (added && activePageIdRef.current === activePage.id) {
            selectTool('select');
            const id = images.at(-1)!.id;
            selectEmbedded(id, `embed-${id}`);
          }
        }).catch((error: { code?: EmbedErrorCode | 'too_many_notes' }) => onToast(t(`workspace.embedError.${error.code ?? 'decode_failed'}`)));
      },
    };
    embeddedDropRef.current = target;
    return () => { embeddedDropRef.current = null; };
  });

  const syncDesktopPageAfterUndoRedo = (snapshot: Map<string, GalleryPage>, affected: GalleryPage[]) => {
    if (!isDesktopWebView()) return;
    for (const current of affected) {
      const restored = snapshot.get(current.id)!;
      if (restored.imageUrl === current.imageUrl || !restored.imageUrl?.startsWith('data:image/png;base64,')) continue;
      const pngBase64 = restored.imageUrl.split(',')[1];
      const { blocks, annotations } = restored;
      void desktopRpc('image.updatePage', { pageId: restored.id, pngBase64, layoutPage: { blocks, annotations } })
        .catch((err) => onToast(err instanceof Error ? err.message : t("workspace.couldNotUpdateThePage")));
    }
  };

  const restoreHistory = (undo: boolean) => {
    if (pendingCropRef.current) return;
    const from = undo ? history.undo : history.redo;
    const to = undo ? history.redo : history.undo;
    const snapshot = from.pop();
    if (!snapshot) return;
    cancelAnnotationDrag();
    cancelEmbeddedDrag();
    const saved = new Map(snapshot.map((page) => [page.id, page]));
    updatePagesRef.current((prev) => {
      const affected = prev.filter((page) => saved.has(page.id));
      if (!affected.length) return prev;
      to.push(affected);
      const restored = restoreCanvasStates(prev, saved);
      syncDesktopPageAfterUndoRedo(saved, affected);
      onToast(undo ? t("workspace.undone") : t("workspace.redone"));
      return restored;
    });
  };

  const handleUndo = () => restoreHistory(true);
  const handleRedo = () => restoreHistory(false);

  useLayoutEffect(() => {
    let cancelled = false;
    sourceBitmapRef.current = null;
    if (!activePage) return;
    loadBitmapForPage(activePage, artboardMediaRef.current).then((img) => {
      if (cancelled) return;
      sourceBitmapRef.current = img;
      setBitmapReadyTick((t) => t + 1);
    });
    return () => {
      cancelled = true;
    };
  }, [activePage?.id, activePage?.imageUrl, activePage?.sceneId, activePage?.width, activePage?.height]);

  useLayoutEffect(() => {
    const canvas = resultCanvasRef.current;
    const bitmap = sourceBitmapRef.current;
    const media = artboardMediaRef.current;
    if (!canvas || !media || !activePage) return;
    const { width, height, mosaics = [], brushStrokes = [] } = activePage;
    const blocks = activePage.blocks.filter(isBlockTransformed);
    const hasComposition = Boolean(blocks.length || mosaics.length || brushStrokes.length);
    if (!bitmap || !hasComposition) {
      canvas.hidden = true;
      media.style.visibility = '';
      compositionRef.current = null;
      return;
    }

    const preMosaics = mosaics.filter((edit) => edit.layer !== 'post-explode');
    const preStrokes = brushStrokes.filter((edit) => edit.layer !== 'post-explode');
    const postMosaics = mosaics.filter((edit) => edit.layer === 'post-explode');
    const postStrokes = brushStrokes.filter((edit) => edit.layer === 'post-explode');
    const sameItems = <T,>(a: T[], b: T[]) => a.length === b.length && a.every((item, i) => item === b[i]);
    const cached = compositionRef.current;
    const sameBase = cached && cached.bitmap === bitmap && cached.source.width === width &&
      cached.source.height === height && sameItems(cached.preMosaics, preMosaics);
    if (!blocks.length && !postMosaics.length && !postStrokes.length) {
      // With no moved pieces, the visible canvas is the only layer we need.
      const appendStroke = sameBase && cached.source === canvas && preStrokes.length === cached.preStrokes.length + 1 &&
        cached.preStrokes.every((stroke, index) => preStrokes[index] === stroke);
      if (appendStroke) drawBrushStrokesOnContext(canvas.getContext('2d')!, [preStrokes.at(-1)!], width, height);
      else paintRedactedSource(canvas, bitmap, preMosaics, preStrokes);
      compositionRef.current = { bitmap, source: canvas, composite: canvas, blocks, preMosaics, preStrokes, postMosaics, postStrokes };
      media.style.visibility = 'hidden';
      canvas.hidden = false;
      return;
    }
    const reuseSource = sameBase && cached.source !== canvas && sameItems(cached.preStrokes, preStrokes);
    const source = reuseSource ? cached.source : createRedactedSource(bitmap, width, height, preMosaics, preStrokes);
    const composite = reuseSource ? cached.composite : document.createElement('canvas');
    if (!reuseSource) {
      composite.width = width;
      composite.height = height;
    }

    // A drag changes the destinations in place. When membership or source geometry
    // changes, repaint the cavities too (including holes left in a moved parent).
    const dirty = reuseSource ? movedDestinations(cached.blocks, blocks) : undefined;
    if (!dirty || dirty.length) paintExplodedComposite(composite, source, blocks, dirty);
    const samePostEdits = reuseSource && sameItems(cached.postMosaics, postMosaics) && sameItems(cached.postStrokes, postStrokes);
    if (!samePostEdits || !dirty) {
      paintResult(canvas, composite, postMosaics, postStrokes);
    } else if (dirty?.length) {
      const affected = postMosaics.filter((edit) => dirty.some((area) =>
        rectsIntersect(edit.rect, area, edit.style === 'blur' ? 16 : 0)));
      paintResult(canvas, composite, postMosaics, postStrokes, [...dirty, ...affected.map((edit) => edit.rect)]);
    }
    compositionRef.current = { bitmap, source, composite, blocks, preMosaics, preStrokes, postMosaics, postStrokes };
    media.style.visibility = 'hidden';
    canvas.hidden = false;
  }, [activePage?.id, activePage?.imageUrl, activePage?.sceneId, activePage?.blocks, activePage?.mosaics,
    activePage?.brushStrokes, activePage?.width, activePage?.height, bitmapReadyTick]);


  useEffect(() => {
    newEmptyRegion.current = null;
    setEditingNoteIndex(null);
    setSelectedNoteIndex(null);
    setSelectedNoteId(activePage?.annotations[0]?.id ?? '');
    setHoveredNoteId(null);
    setInlineEditNoteId(null);
    setSelectedMosaicId(null);
    setEditingNoteId(null);
    setHoverBlockId(null);
    smartLevelRef.current = 0;
    setSelectedBlockId(null);
    setLoupe(null);
    setCropRect(null);
    setCanvasView((view) => ({ ...view, panOffset: FIT_VIEW.panOffset }));
    setVideoMode(false);
    finishExplodeDrag();
    cancelAnnotationDrag();
    cancelBoxDraw();
    cancelBrushStroke();
    endPanDrag();
    if (toolRef.current === 'crop') returnToCanvasTool();
  }, [activePage?.id, activePage?.isVideo]);

  const focusPageId = pendingFocusTarget?.pageId;
  const focusIndex = pendingFocusTarget?.index;
  useEffect(() => {
    if (focusIndex === undefined || (focusPageId && focusPageId !== activePage?.id)) return;
    const note = (focusPageId ? activePage?.annotations : groupNotes)?.[focusIndex];
    if (!note) return;
    setInspectorOpen(true);
    setInspectorTab(focusPageId ? 'page' : 'group');
    setHideAnnotations(false);
    setEditingNoteId(note.id);
    setEditingNoteIndex(focusIndex);
    if (focusPageId) {
      selectNote(activePage.annotations[focusIndex], focusIndex);
    }
  }, [pendingFocusTarget, focusIndex, focusPageId, activePage?.id]);

  useEffect(() => {
    if (focusIndex === undefined || editingNoteIndex !== focusIndex || !inspectorOpen ||
        (focusPageId && focusPageId !== activePage?.id) || inspectorTab !== (focusPageId ? 'page' : 'group')) return;
    const textarea = inspectorRef.current?.querySelector<HTMLTextAreaElement>(
      `[data-validation-index="${focusIndex}"] textarea`);
    if (!textarea) return;
    textarea.closest('article')?.scrollIntoView({ block: 'nearest' });
    textarea.focus({ preventScroll: true });
    onValidationFocused();
  }, [pendingFocusTarget, focusIndex, focusPageId, editingNoteIndex, editingNoteId, inspectorTab, inspectorOpen, activePage?.id]);

  useLayoutEffect(() => {
    selectTool(DEFAULT_TOOLS[defaultTool] ?? 'smart');
  }, [defaultTool]);

  useLayoutEffect(() => {
    const artboard = artboardRef.current;
    const container = artboard?.parentElement;
    const width = activePage?.width;
    if (!artboard || !container || !width) return;

    const pageId = activePage.id;
    const changedPage = prevLayoutPageIdRef.current !== pageId;
    prevLayoutPageIdRef.current = pageId;
    const skip = skipViewResetRef.current;
    skipViewResetRef.current = null;
    let preservingView = !changedPage && skip?.pageId === pageId && skip.width === width && skip.height === activePage.height;
    if (!preservingView) {
      actualSizeRef.current = !fitImageOnOpen;
      setCanvasView(FIT_VIEW);
    }
    const metrics = () => ({ width: container.clientWidth, height: container.clientHeight, dpr: window.devicePixelRatio });
    let lastMetric = metrics();
    const measureFit = (preserve: boolean) => {
      // CSS pixels times DPR give the physical size before the canvas transform.
      const scale = Number.parseFloat(getComputedStyle(artboard).width) * window.devicePixelRatio / width;
      if (!(scale > 0)) return;
      setPixelFitScale(scale);
      if (actualSizeRef.current && !preserve) setCanvasView((view) => ({ ...view, zoom: 100 / scale }));
    };
    const onResize = () => {
      const next = metrics();
      if (next.width !== lastMetric.width || next.height !== lastMetric.height || next.dpr !== lastMetric.dpr) {
        lastMetric = next;
        preservingView = false;
      }
      measureFit(preservingView);
    };
    measureFit(preservingView);
    const resize = new ResizeObserver(onResize);
    resize.observe(container);
    window.addEventListener('resize', onResize);
    return () => {
      resize.disconnect();
      window.removeEventListener('resize', onResize);
    };
  }, [activePage?.id, activePage?.width, activePage?.height, fitImageOnOpen]);

  const enterCropMode = () => {
    if (!activePage || isCropLocked(activePage.id)) return;
    cropSessionIdRef.current += 1;
    const padX = Math.max(0, Math.round(activePage.width * 0.08));
    const padY = Math.max(0, Math.round(activePage.height * 0.08));
    const w = activePage.width;
    const h = activePage.height;
    setCropRatio('free');
    setCropRect(
      w > 96 && h > 96
        ? { x1: padX, y1: padY, x2: w - padX, y2: h - padY }
        : { x1: 0, y1: 0, x2: w, y2: h }
    );
    selectTool('crop');
  };

  const applyCropRatioPreset = (ratio: CropRatio) => {
    if (!activePage || !cropRect || isCropLocked(activePage.id)) return;
    setCropRatio(ratio);
    const targetRatio = ratioValue(ratio);
    if (!targetRatio) return;
    const cx = (cropRect.x1 + cropRect.x2) / 2;
    const cy = (cropRect.y1 + cropRect.y2) / 2;
    let cw = Math.max(32, cropRect.x2 - cropRect.x1);
    let ch = Math.round(cw / targetRatio);
    if (ch > activePage.height) {
      ch = activePage.height;
      cw = Math.round(ch * targetRatio);
    }
    if (cw > activePage.width) {
      cw = activePage.width;
      ch = Math.round(cw / targetRatio);
    }
    const x1 = Math.round(Math.max(0, Math.min(activePage.width - cw, cx - cw / 2)));
    const y1 = Math.round(Math.max(0, Math.min(activePage.height - ch, cy - ch / 2)));
    setCropRect({ x1, y1, x2: x1 + cw, y2: y1 + ch });
  };

  const confirmCrop = async () => {
    if (!activePage || !cropRect || pendingCropRef.current) return;
    const target = activePage;
    const crop = cropRect;
    const generation = getWorkspaceGeneration();
    const session = { pageId: target.id, sessionId: cropSessionIdRef.current };
    const sameWorkspace = () => mountedRef.current && getWorkspaceGeneration() === generation;
    const sameCropSession = () => activePageIdRef.current === target.id &&
      toolRef.current === 'crop' && cropSessionIdRef.current === session.sessionId;
    const preBaked = target.blocks.some(isBlockTransformed) ||
      target.mosaics?.some((edit) => edit.layer === 'post-explode') ||
      target.brushStrokes?.some((edit) => edit.layer === 'post-explode');
    const bakedMosaicIds = new Set(preBaked ? target.mosaics?.filter((edit) => edit.layer !== 'post-explode').map(({ id }) => id) : []);
    const bakedStrokeIds = new Set(preBaked ? target.brushStrokes?.filter((edit) => edit.layer !== 'post-explode').map(({ id }) => id) : []);
    pendingCropRef.current = session;
    setPendingCropPageId(target.id);
    endCropDrag();

    try {
      const bmp = await loadBitmapForPage(target, artboardMediaRef.current);
      if (!sameWorkspace() || !sameCropSession()) return;
      if (!bmp) {
        onToast(t("workspace.thisImageIsStillLoadingTryAgain"));
        return;
      }
      const source = preBaked ? composePageLayers(target, bmp).composite : bmp;
      const cropped = cropPageBitmap(source, target.width, target.height, crop);
      // The native server replaces the bytes for the same page and media URL.
      const previousImageUrl = target.imageUrl?.startsWith('data:image/png;base64,') || target.sceneId
        ? target.imageUrl : cropPageBitmap(bmp, target.width, target.height,
          { x1: 0, y1: 0, x2: target.width, y2: target.height }).dataUrl;
      if (!cropped.pngBase64 || (!previousImageUrl && !target.sceneId))
        throw new Error(t("workspace.thisCanvasImageCouldnTBeEncoded"));
      let blocks: ExplodeBlock[] = [];
      if (isDesktopWebView() && !target.sceneId) {
        const result = await desktopRpc<{ blocks?: ExplodeBlock[] }>(
          'image.updatePage', { pageId: target.id, pngBase64: cropped.pngBase64 });
        if (Array.isArray(result?.blocks)) blocks = result.blocks;
      } else {
        const image = new Image();
        image.src = cropped.dataUrl;
        await image.decode();
        blocks = detectImageRegions(image, cropped.width, cropped.height);
      }
      if (!sameWorkspace()) return;

      const annotationDrag = takeAnnotationDrag(undefined, target.id);
      if (drawSessionRef.current?.pageId === target.id) cancelBoxDraw();
      if (brushSessionRef.current?.pageId === target.id) cancelBrushStroke();
      if (explodeDragRef.current?.pageId === target.id) cancelExplodeDrag();
      if (cropDragRef.current?.sessionId === session.sessionId) endCropDrag();

      const stillSameCropSession = sameCropSession();
      let committed = false;
      if (!sameWorkspace()) return;
      updatePagesRef.current((prev) => {
        const page = prev.find(({ id }) => id === target.id);
        if (!page) return prev;
        const base = annotationDrag?.moved && !annotationDrag.resize ? restoreAnnotationGeometry(page, annotationDrag) : page;
        const annotations = base.annotations
          .map((note): AnnotationItem | null => {
            if (note.embeddedImageId) return note;
            if (note.movement && !note.text.trim()) return null;
            if (note.kind === 'point' && note.point) {
              const x = note.point.x - crop.x1;
              const y = note.point.y - crop.y1;
              if (x < 0 || y < 0 || x >= cropped.width || y >= cropped.height) return null;
              return { ...note, point: { x: Math.round(x), y: Math.round(y) } };
            }
            const rect = note.kind === 'region' && resolveAnnotationRect(note, base.blocks);
            if (!rect) return note;
            const shifted = shiftRectAfterCrop(rect, crop);
            return shifted ? { ...note, rect: shifted, blockId: undefined, movement: undefined, parent: null } : null;
          })
          .filter((note): note is AnnotationItem => note !== null)
          .map((note, i) => ({ ...note, number: i + 1 }));
        const mosaics = (base.mosaics ?? []).flatMap((edit): MosaicRegion[] => {
          if (bakedMosaicIds.has(edit.id)) return [];
          const rect = shiftRectAfterCrop(edit.rect, crop);
          return rect ? [{ ...edit, rect, layer: 'pre-explode' }] : [];
        });
        const brushStrokes = (base.brushStrokes ?? []).filter((stroke) => {
          if (bakedStrokeIds.has(stroke.id)) return false;
          const xs = stroke.points.map(({ x }) => x);
          const ys = stroke.points.map(({ y }) => y);
          return rectsIntersect({ x1: Math.min(...xs), y1: Math.min(...ys),
            x2: Math.max(...xs), y2: Math.max(...ys) }, crop, stroke.width / 2);
        }).map((stroke): BrushStroke => ({
          ...stroke, layer: 'pre-explode',
          points: stroke.points.map(({ x, y }) => ({ x: x - crop.x1, y: y - crop.y1 })),
        }));
        if (!stillSameCropSession && activePageIdRef.current === target.id &&
            (base.width !== cropped.width || base.height !== cropped.height)) {
          skipViewResetRef.current = { pageId: target.id, width: cropped.width, height: cropped.height };
        }
        committed = true;
        pushUndoSnapshot([{ ...base, imageUrl: previousImageUrl }]);
        return prev.map((item) => {
          if (item !== page) return item;
          const next = { ...base, width: cropped.width, height: cropped.height, imageUrl: cropped.dataUrl,
            sceneId: undefined, blocks, blocksDetected: true, annotations, mosaics, brushStrokes };
          return base.embeddedImages?.length
            ? withEmbeddedImages(next, base.embeddedImages.flatMap((image) => embeddedImages.cropImage(image, crop)))
            : next;
        });
      });
      if (!committed) return;
      if (stillSameCropSession) {
        setCanvasView((view) => ({ ...view, panOffset: FIT_VIEW.panOffset }));
        returnToCanvasTool();
      }
      onToast(t("workspace.canvasCroppedTo", { width: cropped.width, height: cropped.height }));
    } catch (err) {
      if (sameWorkspace()) onToast(err instanceof Error ? err.message : t("workspace.couldNotUpdateThePage"));
    } finally {
      if (pendingCropRef.current === session) {
        pendingCropRef.current = null;
        if (mountedRef.current) setPendingCropPageId(null);
      }
    }
  };

  const stepZoom = (factor: number) => {
    actualSizeRef.current = false;
    setCanvasView((view) => ({ ...view, zoom: clampZoom(view.zoom * factor) }));
  };

  const resetCanvasView = () => {
    actualSizeRef.current = false;
    setCanvasView(FIT_VIEW);
  };

  const toggleActualSize = () => {
    if (actualSizeRef.current) {
      resetCanvasView();
      return;
    }
    actualSizeRef.current = true;
    setCanvasView({ ...FIT_VIEW, zoom: 100 / pixelFitScale });
  };

  const clientToPixel = (clientX: number, clientY: number) => {
    const el = artboardRef.current;
    if (!el || !activePage) return { x: 0, y: 0 };
    const rect = el.getBoundingClientRect();
    const x = Math.round(
      Math.max(0, Math.min(activePage.width, ((clientX - rect.left) / rect.width) * activePage.width))
    );
    const y = Math.round(
      Math.max(0, Math.min(activePage.height, ((clientY - rect.top) / rect.height) * activePage.height))
    );
    return { x, y };
  };

  const blocks = activePage?.blocks;
  const notesByBlock = useMemo(() => {
    const linked = new Map<string, AnnotationItem>();
    if (explodeActive) {
      for (const note of activePage.annotations)
        if (note.blockId && !linked.has(note.blockId)) linked.set(note.blockId, note);
    }
    return linked;
  }, [activePage.annotations, explodeActive]);
  const selectedBlock = explodeInteractive ? blocks?.find((block) => block.id === selectedBlockId) : undefined;
  const selectedOutlineRef = useRef<HTMLDivElement>(null);
  const removeOutlineRef = useRef<HTMLButtonElement>(null);
  const positionOutlineRef = useRef<(() => void) | null>(null);
  useLayoutEffect(() => {
    const col = canvasColRef.current, stage = stageRef.current, board = artboardRef.current;
    const anchor = selectedOutlineRef.current, button = removeOutlineRef.current;
    if (!col || !stage || !board || !anchor || !button) return;
    const hud = col.querySelector('.canvas-top-hud');
    const dock = col.querySelector('.floating-dock');
    const subbar = col.querySelector('.dock-subbar');
    const place = () => {
      const frame = col.getBoundingClientRect(), box = anchor.getBoundingClientRect();
      const bar = subbar?.getBoundingClientRect();
      const top = (hud?.getBoundingClientRect().bottom ?? frame.top) + 6;
      const bottom = (bar?.height ? bar.top : dock?.getBoundingClientRect().top ?? frame.bottom) - 6;
      const left = Math.max(frame.left, box.left), right = Math.min(frame.right, box.right);
      const hidden = right <= left || box.bottom <= frame.top || box.top >= frame.bottom;
      button.style.visibility = hidden ? 'hidden' : 'visible';
      if (hidden) return;
      const w = button.offsetWidth, h = button.offsetHeight;
      const x = Math.max(frame.left + 8, Math.min((left + right - w) / 2, frame.right - w - 8));
      // A numbered annotation pushes its upper-left handle outside the box.
      const corner = anchor.querySelector('.handle-nw')?.getBoundingClientRect();
      const edge = corner && corner.right > x ? Math.min(box.top, corner.top + 4) : box.top;
      const above = edge - h - 10;
      const popover = board.querySelector('.inline-note-popover')?.getBoundingClientRect();
      const covered = popover && popover.right > x && popover.left < x + w &&
        popover.bottom > above && popover.top < above + h;
      const below = box.bottom + 10;
      const y = above >= top && !covered ? Math.min(above, bottom - h)
        : below + h <= bottom ? Math.max(top, below)
        : Math.max(top, Math.min(box.top + 10, bottom - h));
      button.style.left = Math.round(x - frame.left) + 'px';
      button.style.top = Math.round(y - frame.top) + 'px';
    };
    // Follow the artboard's animated zoom only while the transform is running.
    let frameId = 0;
    const follow = () => {
      place();
      frameId = requestAnimationFrame(follow);
    };
    const transition = (event: TransitionEvent) => {
      if (event.target !== board || event.propertyName !== 'transform') return;
      cancelAnimationFrame(frameId);
      if (event.type === 'transitionrun') follow();
      else place();
    };
    positionOutlineRef.current = place;
    const observer = new ResizeObserver(place);
    for (const el of [col, board, button, hud, subbar, dock]) if (el) observer.observe(el);
    stage.addEventListener('scroll', place);
    board.addEventListener('transitionrun', transition);
    board.addEventListener('transitionend', transition);
    board.addEventListener('transitioncancel', transition);
    return () => {
      positionOutlineRef.current = null;
      observer.disconnect();
      cancelAnimationFrame(frameId);
      stage.removeEventListener('scroll', place);
      board.removeEventListener('transitionrun', transition);
      board.removeEventListener('transitionend', transition);
      board.removeEventListener('transitioncancel', transition);
    };
  }, [selectedBlock?.id, cropLocked, activePage.id]);
  useLayoutEffect(() => {
    positionOutlineRef.current?.();
  }, [selectedBlock, cropLocked, zoom, panOffset, hideAnnotations, inspectorOpen, inlineEditNoteId, hoveredNoteId]);
  const smartBlocks = useMemo(() => tool === 'smart' && blocks ? smartSelectionBlocks(blocks) : [], [tool, blocks]);
  const explodeStack = useMemo(() => new Map(explodeActive ? [...(blocks ?? [])]
    .sort((a, b) => rectArea(b.dest) - rectArea(a.dest))
    .map(({ id }, index) => [id, index]) : []), [blocks, explodeActive]);
  const smartCandidatesAt = (pt: PixelPoint) => blocksAtPoint(smartBlocks, pt);
  const smartCandidate = (candidates: ExplodeBlock[]) =>
    candidates[Math.min(smartLevelRef.current, candidates.length - 1)];
  const updateSmartHover = (candidates: ExplodeBlock[], index: number) => {
    const count = candidates.length;
    const level = Math.max(0, Math.min(count - 1, index));
    smartLevelRef.current = level;
    setHoverBlockId(candidates[level]?.id ?? null);
    setSmartHoverLevel((prev) => prev.index === level && prev.count === count ? prev : { index: level, count });
  };

  useEffect(() => {
    const stage = stageRef.current;
    const artboard = artboardRef.current;
    const inner = artboard?.parentElement;
    if (!activePage || !stage || !artboard || !inner) return;

    const onWheel = (event: WheelEvent) => {
      if (!event.ctrlKey && !event.metaKey) {
        if (tool !== 'smart' || spacePressed || drawSessionRef.current || panDragRef.current ||
            !event.deltaY || !(event.target instanceof Element) || !artboard.contains(event.target) ||
            event.target.closest('.inline-note-popover')) return;
        const candidates = smartCandidatesAt(clientToPixel(event.clientX, event.clientY));
        if (candidates.length < 2) return;
        event.preventDefault();
        const currentLevel = Math.min(smartLevelRef.current, candidates.length - 1);
        updateSmartHover(candidates, currentLevel - Math.sign(event.deltaY));
        return;
      }
      event.preventDefault();

      const bounds = inner.getBoundingClientRect();
      const x = event.clientX - (bounds.left + bounds.width / 2);
      const y = event.clientY - (bounds.top + bounds.height / 2);
      const deltaUnit = event.deltaMode;
      const deltaY = event.deltaY * (deltaUnit === WheelEvent.DOM_DELTA_LINE ? 16 :
        deltaUnit === WheelEvent.DOM_DELTA_PAGE ? stage.clientHeight : 1);
      const factor = ZOOM_STEP ** (-deltaY / 100);
      actualSizeRef.current = false;

      setCanvasView((view) => {
        const nextZoom = clampZoom(view.zoom * factor);
        if (nextZoom === view.zoom) return view;
        const ratio = nextZoom / view.zoom;
        return {
          zoom: nextZoom,
          panOffset: {
            x: x - (x - view.panOffset.x) * ratio,
            y: y - (y - view.panOffset.y) * ratio,
          },
        };
      });
    };

    stage.addEventListener('wheel', onWheel, { passive: false });
    return () => stage.removeEventListener('wheel', onWheel);
  }, [activePage, tool, spacePressed, smartBlocks]);

  useEffect(() => {
    if (!videoMode || !videoPlaying) return;
    const id = setInterval(() => {
      setVideoTimeMs((prev) => (prev + 120 >= 12000 ? 0 : prev + 120));
    }, 120);
    return () => clearInterval(id);
  }, [videoMode, videoPlaying]);

  const nextNoteNumber = (annotations: AnnotationItem[]) =>
    annotations.reduce((max, item) => Math.max(max, item.number), 0) + 1;

  const restoreAnnotationGeometry = (page: GalleryPage, drag: AnnotationDragSession) => ({
    ...page,
    annotations: page.annotations.map((note) => {
      if (note.id !== drag.noteId) return note;
      return drag.origRect ? { ...note, rect: drag.origRect } : { ...note, point: drag.origPoint };
    }),
  });

  const takeAnnotationDrag = (pointerId?: number, pageId?: string) => {
    const drag = annDragRef.current;
    if (!drag || (pointerId !== undefined && drag.pointerId !== pointerId) ||
        (pageId !== undefined && drag.pageId !== pageId)) return null;
    annDragRef.current = null;
    setAnnotationResizePreview(null);
    releasePointer(drag);
    return drag;
  };

  const cancelAnnotationDrag = (pointerId?: number) => {
    const drag = takeAnnotationDrag(pointerId);
    if (!drag) return false;
    if (!drag.resize && drag.moved) {
      updatePagesRef.current((prev) => prev.map((page) => page.id === drag.pageId ? restoreAnnotationGeometry(page, drag) : page));
    }
    return true;
  };

  // Window-level pointermove / pointerup for Explode, Select/Move, Crop, and Canvas Pan drags
  useEffect(() => {
    const computeResizeRect = (
      o: PixelRect,
      handle: ResizeHandle,
      dxRaw: number,
      dyRaw: number,
      pageW: number,
      pageH: number,
      minSize: number,
      lockedRatio: number | null = null
    ): PixelRect => {
      let { x1, y1, x2, y2 } = o;
      const dx = Math.round(dxRaw);
      const dy = Math.round(dyRaw);
      if (handle.includes('w')) x1 = Math.max(0, Math.min(x2 - minSize, o.x1 + dx));
      if (handle.includes('e')) x2 = Math.min(pageW, Math.max(x1 + minSize, o.x2 + dx));
      if (handle.includes('n')) y1 = Math.max(0, Math.min(y2 - minSize, o.y1 + dy));
      if (handle.includes('s')) y2 = Math.min(pageH, Math.max(y1 + minSize, o.y2 + dy));

      if (lockedRatio) {
        let w = Math.max(minSize, x2 - x1);
        let h = Math.round(w / lockedRatio);
        if (handle.includes('n') && !handle.includes('s')) {
          y1 = Math.max(0, y2 - h);
          h = y2 - y1;
          w = Math.round(h * lockedRatio);
          if (handle.includes('w')) x1 = Math.max(0, x2 - w);
          else x2 = Math.min(pageW, x1 + w);
        } else {
          if (y1 + h > pageH) {
            h = pageH - y1;
            w = Math.round(h * lockedRatio);
          }
          if (handle.includes('w') && !handle.includes('e')) x1 = Math.max(0, x2 - w);
          else x2 = Math.min(pageW, x1 + w);
          y2 = Math.min(pageH, y1 + h);
        }
      }
      return { x1, y1, x2, y2 };
    };

    const onWindowPointerMove = (event: PointerEvent) => {
      const pd = panDragRef.current;
      if (pd?.pointerId === event.pointerId) {
        setCanvasView((view) => ({
          ...view,
          panOffset: {
            x: pd.origX + event.clientX - pd.startClientX,
            y: pd.origY + event.clientY - pd.startClientY,
          },
        }));
        return;
      }

      const ex = explodeDragRef.current;
      if (ex && ex.pointerId === event.pointerId) {
        const dxRaw = (event.clientX - ex.startClientX) * ex.scaleX;
        const dyRaw = (event.clientY - ex.startClientY) * ex.scaleY;
        let nextDest: PixelRect;
        if (ex.kind === 'move') {
          const w = ex.origDest.x2 - ex.origDest.x1;
          const h = ex.origDest.y2 - ex.origDest.y1;
          const x1 = Math.max(0, Math.min(ex.pageW - w, ex.origDest.x1 + Math.round(dxRaw)));
          const y1 = Math.max(0, Math.min(ex.pageH - h, ex.origDest.y1 + Math.round(dyRaw)));
          nextDest = { x1, y1, x2: x1 + w, y2: y1 + h };
        } else {
          const minimum = Math.min(18, ex.origDest.x2 - ex.origDest.x1, ex.origDest.y2 - ex.origDest.y1);
          nextDest = computeResizeRect(ex.origDest, ex.handle ?? 'se', dxRaw, dyRaw, ex.pageW, ex.pageH, minimum);
        }
        if (!hasBlockTransform(ex.origDest, nextDest)) nextDest = ex.origDest;
        if (!hasBlockTransform(ex.source, nextDest) && hasBlockTransform(ex.source, ex.origDest)) nextDest = ex.source;
        if (sameRect(nextDest, ex.dest)) return;
        ex.dest = nextDest;
        ex.touched = true;
        const original = ex.snapshot;
        const block = original.blocks.find((candidate) => candidate.id === ex.blockId);
        if (!block) return;
        const moving = nextDest === ex.origDest ? block : { ...block, source: ex.source };
        updatePagesRef.current((prev) => prev.map((page) =>
          page.id === ex.pageId ? moveBlock(page, moving, nextDest, original.annotations) : page));
        if (hasBlockTransform(ex.source, nextDest)) {
          setSelectedNoteId(original.annotations.find((note) => note.blockId === ex.blockId)?.id ?? 'move-' + ex.blockId);
        }
        return;
      }

      const ad = annDragRef.current;
      if (ad) {
        if (event.pointerId !== ad.pointerId) return;
        const dx = Math.round((event.clientX - ad.startClientX) * ad.scaleX);
        const dy = Math.round((event.clientY - ad.startClientY) * ad.scaleY);
        if (ad.resize && ad.origRect) {
          const original = ad.origRect;
          const rect = computeResizeRect(original, ad.resize.handle, dx, dy, ad.pageW, ad.pageH, 1);
          const previous = ad.resize.rect;
          if (rect.x1 === previous.x1 && rect.y1 === previous.y1 && rect.x2 === previous.x2 && rect.y2 === previous.y2) return;
          ad.resize.rect = rect;
          ad.moved = rect.x1 !== original.x1 || rect.y1 !== original.y1 || rect.x2 !== original.x2 || rect.y2 !== original.y2;
          setAnnotationResizePreview({ pageId: ad.pageId, noteId: ad.noteId, rect });
          return;
        }
        if (dx === 0 && dy === 0 && !ad.moved) return;
        ad.moved = true;

        updatePagesRef.current((prev) =>
          prev.map((page) => {
            if (page.id !== ad.pageId) return page;
            return {
              ...page,
              annotations: page.annotations.map((note) => {
                if (note.id !== ad.noteId) return note;
                if (ad.kind === 'region' && ad.origRect) {
                  const w = ad.origRect.x2 - ad.origRect.x1;
                  const h = ad.origRect.y2 - ad.origRect.y1;
                  const nx1 = Math.max(0, Math.min(ad.pageW - w, ad.origRect.x1 + dx));
                  const ny1 = Math.max(0, Math.min(ad.pageH - h, ad.origRect.y1 + dy));
                  return { ...note, rect: { x1: nx1, y1: ny1, x2: nx1 + w, y2: ny1 + h } };
                }
                if (ad.kind === 'point' && ad.origPoint) {
                  const nx = Math.max(0, Math.min(ad.pageW, ad.origPoint.x + dx));
                  const ny = Math.max(0, Math.min(ad.pageH, ad.origPoint.y + dy));
                  return { ...note, point: { x: nx, y: ny } };
                }
                return note;
              }),
            };
          })
        );
        return;
      }

      const cd = cropDragRef.current;
      if (cd?.pointerId === event.pointerId) {
        const dxRaw = (event.clientX - cd.startClientX) * cd.scaleX;
        const dyRaw = (event.clientY - cd.startClientY) * cd.scaleY;
        if (cd.kind === 'move') {
          const w = cd.origRect.x2 - cd.origRect.x1;
          const h = cd.origRect.y2 - cd.origRect.y1;
          const x1 = Math.round(Math.max(0, Math.min(cd.pageW - w, cd.origRect.x1 + dxRaw)));
          const y1 = Math.round(Math.max(0, Math.min(cd.pageH - h, cd.origRect.y1 + dyRaw)));
          setCropRect({ x1, y1, x2: x1 + w, y2: y1 + h });
        } else {
          setCropRect(
            computeResizeRect(
              cd.origRect,
              cd.handle ?? 'se',
              dxRaw,
              dyRaw,
              cd.pageW,
              cd.pageH,
              32,
              ratioValue(cropRatioRef.current)
            )
          );
        }
      }
    };

    const onWindowPointerUp = (event: PointerEvent) => {
      endPanDrag(event.pointerId);
      finishExplodeDrag(event.pointerId);
      const drag = takeAnnotationDrag(event.pointerId);
      if (drag?.moved) {
        if (drag.resize) {
          const rect = drag.resize.rect;
          commitPages((prev) => prev.map((page) => page.id !== drag.pageId ? page : {
            ...page,
            annotations: page.annotations.map((note) => note.id === drag.noteId ? { ...note, rect } : note),
          }));
        } else {
          pushUndoSnapshot([drag.snapshot]);
        }
      }
      endCropDrag(event.pointerId);
    };

    const onPointerInterrupted = (event: PointerEvent) => {
      const matches = (session: Pick<CanvasPointer, 'capture'> | null) =>
        event.type !== 'lostpointercapture' || session?.capture === event.target;
      if (matches(annDragRef.current)) cancelAnnotationDrag(event.pointerId);
      if (matches(explodeDragRef.current)) finishExplodeDrag(event.pointerId);
      if (matches(panDragRef.current)) endPanDrag(event.pointerId);
      if (matches(cropDragRef.current)) endCropDrag(event.pointerId);
    };
    window.addEventListener('pointermove', onWindowPointerMove);
    window.addEventListener('pointerup', onWindowPointerUp);
    window.addEventListener('pointercancel', onPointerInterrupted);
    window.addEventListener('lostpointercapture', onPointerInterrupted);
    return () => {
      window.removeEventListener('pointermove', onWindowPointerMove);
      window.removeEventListener('pointerup', onWindowPointerUp);
      window.removeEventListener('pointercancel', onPointerInterrupted);
      window.removeEventListener('lostpointercapture', onPointerInterrupted);
    };
  }, []);

  const selectNote = (note: AnnotationItem, index: number) => {
    setSelectedNoteId(note.id);
    setSelectedNoteIndex(index);
    if (explodeInteractive) setSelectedBlockId(note.blockId ?? null);
  };

  const clearBlockSelection = () => {
    setSelectedBlockId(null);
    setSelectedNoteId('');
    setSelectedNoteIndex(null);
  };

  const appendAnnotation = (partial: Omit<AnnotationItem, 'id' | 'number'>) => {
    const targetPageId = activePage.id;
    const newId = `n-${Date.now()}-${Math.random().toString(36).slice(2, 6)}`;
    commitPages((prev) =>
      prev.map((page) => {
        if (page.id !== targetPageId) return page;
        const number = nextNoteNumber(page.annotations);
        const parent = partial.rect && !partial.blockId ? noteParent(partial.rect, page.blocks) : null;
        const created: AnnotationItem = { id: newId, number, ...partial, parent };
        return { ...page, annotations: [...page.annotations, created] };
      })
    );
    newEmptyRegion.current = partial.kind === 'region' && !partial.text.trim() ? newId : null;
    setEditingNoteIndex(null);
    setSelectedNoteIndex(null);
    setInspectorTab('page');
    setSelectedNoteId(newId);
    if (explodeInteractive) setSelectedBlockId(partial.blockId ?? null);
    if (inspectorOpen) {
      setEditingNoteId(newId);
    } else if (partial.kind !== 'global') {
      setHoveredNoteId(newId);
      setInlineEditNoteId(newId);
    }
  };

  const startPan = (event: React.PointerEvent<HTMLDivElement>) => {
    if (!event.isPrimary || panDragRef.current) return;
    event.currentTarget.setPointerCapture(event.pointerId);
    panDragRef.current = {
      pointerId: event.pointerId,
      capture: event.currentTarget,
      startClientX: event.clientX,
      startClientY: event.clientY,
      origX: panOffset.x,
      origY: panOffset.y,
    };
    setIsPanning(true);
  };

  const handleStagePointerDownCapture = (event: React.PointerEvent<HTMLDivElement>) => {
    if (event.button !== 1) return;
    if ((event.target as Element).closest(`${TEXT_INPUT_SELECTOR}, .inline-note-popover:has(textarea)`)) return;
    event.preventDefault();
    event.stopPropagation();
    startPan(event);
  };

  const preventMiddleClickDefault = (event: React.MouseEvent<HTMLDivElement>) => {
    if (event.button === 1) event.preventDefault();
  };

  const handleStagePointerDown = (event: React.PointerEvent<HTMLDivElement>) => {
    if (event.button !== 0) return;
    if (tool === 'pan' || spacePressed) {
      event.preventDefault();
      startPan(event);
      return;
    }
    if (event.target === event.currentTarget || (event.target as HTMLElement).classList.contains('canvas-stage-inner')) {
      if (explodeInteractive) clearBlockSelection();
      if (tool === 'select') {
        setSelectedNoteId('');
        setSelectedEmbed(null);
      }
      setInlineEditNoteId(null);
      setHoveredNoteId(null);
    }
  };

  const handleArtboardPointerDown = (event: React.PointerEvent<HTMLDivElement>) => {
    if (!activePage || tool === 'crop' || !event.isPrimary) return;
    if (tool === 'pan' || spacePressed || event.button === 1) {
      return; // handled by parent stage-wrap pan handler
    }
    if (event.button !== 0) return;
    event.currentTarget.focus({ preventScroll: true });
    const pt = clientToPixel(event.clientX, event.clientY);
    const pointer = { pageId: activePage.id, pointerId: event.pointerId, capture: event.currentTarget };

    if (tool === 'select') {
      if (startEmbeddedDrag(event, pt)) return;
      setSelectedMosaicId(null);
      setSelectedNoteId('');
      setInlineEditNoteId(null);
      setHoveredNoteId(null);
      setSelectedEmbed(null);
      return;
    }

    if (tool === 'brush') {
      if (brushSessionRef.current) return;
      event.currentTarget.setPointerCapture(event.pointerId);
      const stroke: BrushStroke = {
        id: `b-${Date.now()}-${Math.random().toString(36).slice(2, 6)}`,
        points: [pt],
        color: brushColor,
        width: brushMode === 'highlighter' ? brushWidth * 2.6 : brushWidth,
        opacity: brushMode === 'highlighter' ? 0.38 : 1,
        layer: hasTransformedBlocks ? 'post-explode' : 'pre-explode',
      };
      const path = `M ${pt.x} ${pt.y}`;
      brushSessionRef.current = { ...pointer, stroke, path };
      setActiveStroke({ color: stroke.color, width: stroke.width, opacity: stroke.opacity,
        initialPath: `${path} L ${pt.x + 0.1} ${pt.y + 0.1}` });
      return;
    }

    if (tool === 'point') {
      appendAnnotation({ kind: 'point', text: '', point: pt });
      return;
    }

    if (tool === 'box' || tool === 'mosaic' || tool === 'smart' || tool === 'explode') {
      if (drawSessionRef.current || explodeDragRef.current) return;
      const mode = tool === 'explode' || drawingSlice ? 'cut' : tool;
      if (mode === 'cut') {
        if (isCropLocked(activePage.id)) return;
        clearBlockSelection();
        setInlineEditNoteId(null);
        setHoveredNoteId(null);
      }
      setSelectedMosaicId(null);
      event.currentTarget.setPointerCapture(event.pointerId);
      const dragging = tool !== 'smart';
      drawSessionRef.current = {
        ...pointer, mode, startPt: pt, startClientX: event.clientX, startClientY: event.clientY, dragging,
      };
      if (dragging) setDraftBox(rectBetween(pt, pt));
    }
  };

  const exceedsDragThreshold = (draw: DrawSession, event: React.PointerEvent) =>
    Math.hypot(event.clientX - draw.startClientX, event.clientY - draw.startClientY) >= ANNOTATION_DRAG_THRESHOLD_PX;

  const hideLoupe = () => {
    if (loupeRafRef.current !== null) cancelAnimationFrame(loupeRafRef.current);
    loupeRafRef.current = null;
    setLoupe(null);
  };

  useEffect(() => () => {
    if (loupeRafRef.current !== null) cancelAnimationFrame(loupeRafRef.current);
    clearTimeout(explosionWaveTimerRef.current);
  }, []);

  const updateLoupeAtPoint = (pt: PixelPoint, x: number, y: number) => {
    const artboard = artboardRef.current;
    if (!magnifierEnabled || !activePage || !artboard || !sourceBitmapRef.current || tool === 'explode') return;
    if (loupeRafRef.current !== null) cancelAnimationFrame(loupeRafRef.current);
    loupeRafRef.current = requestAnimationFrame(() => {
      loupeRafRef.current = null;
      const bmp = compositionRef.current ? resultCanvasRef.current : sourceBitmapRef.current;
      const stage = stageRef.current;
      if (!bmp || !stage) return;
      const position = placeLoupe(
        artboard.getBoundingClientRect(), stage.getBoundingClientRect(), x, y,
        inspectorRef.current?.getBoundingClientRect().left,
      );
      const sampled = position && sampleLoupeGrid(bmp, activePage.width, activePage.height, pt.x, pt.y, 6);
      setLoupe(sampled && position ? { px: pt.x, py: pt.y, ...position, ...sampled } : null);
    });
  };

  const handleArtboardPointerMove = (event: React.PointerEvent<HTMLDivElement>) => {
    if (!activePage || panDragRef.current) return;
    const embed = embedDragRef.current;
    if (embed?.pointerId === event.pointerId) {
      if (embed.pageId === activePage.id) setEmbedPreview(previewEmbeddedDrag(embed, event));
      return;
    }
    const pt = clientToPixel(event.clientX, event.clientY);

    if (magnifierEnabled) {
      updateLoupeAtPoint(pt, event.clientX, event.clientY);
    }

    const brush = brushSessionRef.current;
    if (brush?.pointerId === event.pointerId) {
      const points = brush.stroke.points;
      const last = points[points.length - 1];
      if (Math.hypot(pt.x - last.x, pt.y - last.y) >= 2) {
        // Only the last straight segment is provisional. Earlier curves never change.
        if (points.length > 1)
          brush.path += ` Q ${last.x} ${last.y} ${(last.x + pt.x) / 2} ${(last.y + pt.y) / 2}`;
        points.push(pt);
        previewPathRef.current?.setAttribute('d', `${brush.path} L ${pt.x} ${pt.y}`);
      }
      return;
    }

    const draw = drawSessionRef.current;
    if (draw?.pointerId === event.pointerId) {
      if (!draw.dragging && exceedsDragThreshold(draw, event)) {
        draw.dragging = true;
        setHoverBlockId(null);
      }
      if (draw.dragging) {
        setDraftBox(rectBetween(draw.startPt, pt));
        return;
      }
    }

    if (tool === 'smart' && !draw?.dragging) {
      updateSmartHover(smartCandidatesAt(pt), smartLevelRef.current);
    }
  };

  const commitBoxAnnotation = (rect: PixelRect, draw: DrawSession, event: React.PointerEvent) => {
    if (rect.x2 > rect.x1 && rect.y2 > rect.y1 && exceedsDragThreshold(draw, event)) {
      appendAnnotation({ kind: 'region', text: '', rect: clampRect(rect, activePage.width, activePage.height) });
    }
  };

  const handleArtboardPointerUp = (event: React.PointerEvent<HTMLDivElement>) => {
    const embed = embedDragRef.current;
    if (embed?.pointerId === event.pointerId) {
      cancelEmbeddedDrag(event.pointerId);
      if (embed.pageId !== activePage?.id || isCropLocked(embed.pageId)) return;
      const updated = previewEmbeddedDrag(embed, event);
      if (!sameRect(updated.rect, embed.image.rect) || (updated.rotation ?? 0) !== (embed.image.rotation ?? 0)) {
        commitPages((prev) => prev.map((page) => page.id !== embed.pageId || !page.embeddedImages ? page :
          withEmbeddedImages(page, page.embeddedImages.map((image) => image.id === embed.image.id ? updated : image))));
      }
      return;
    }
    const brush = brushSessionRef.current;
    if (brush?.pointerId === event.pointerId) {
      cancelBrushStroke(event.pointerId);
      if (brush.pageId === activePage?.id) {
        const end = clientToPixel(event.clientX, event.clientY);
        const last = brush.stroke.points.at(-1)!;
        if (Math.hypot(end.x - last.x, end.y - last.y) >= 2) brush.stroke.points.push(end);
        commitPages((prev) => prev.map((page) => page.id !== brush.pageId ? page :
          { ...page, brushStrokes: [...(page.brushStrokes ?? []), brush.stroke] }));
      }
      return;
    }

    const pt = clientToPixel(event.clientX, event.clientY);
    const draw = drawSessionRef.current;
    if (!draw || draw.pointerId !== event.pointerId) return;
    cancelBoxDraw(event.pointerId);
    if (draw.pageId !== activePage?.id) return;
    const rect = rectBetween(draw.startPt, pt);
    if (draw.mode === 'cut') {
      if (isCropLocked(draw.pageId)) return;
      if (!exceedsDragThreshold(draw, event)) {
        // A click can still select a suggestion. Only a drag creates a new slice.
        const hit = blocksAtPoint(activePage.blocks, draw.startPt)[0];
        if (hit) {
          selectTool('explode');
          setSelectedBlockId(hit.id);
        }
        return;
      }
      if (rect.x2 - rect.x1 < 2 || rect.y2 - rect.y1 < 2) return;
      const existing = activePage.blocks.find((item) => sameRect(item.dest, rect) && (item.manual || isBlockTransformed(item)));
      if (existing) {
        selectTool('explode');
        setSelectedBlockId(existing.id);
        return;
      }
      const id = 'manual-' + Date.now();
      const block: ExplodeBlock = { id, source: rect, dest: { ...rect }, manual: true };
      commitPages((prev) => prev.map((page) => page.id !== draw.pageId ? page :
        { ...page, blocks: [...page.blocks, block] }));
      selectTool('explode');
      setSelectedBlockId(id);
      onToast(t("workspace.regionSplitDragItToMoveIt"));
      return;
    }
    if (draw.mode === 'smart') {
      if (draw.dragging || exceedsDragThreshold(draw, event)) {
        commitBoxAnnotation(rect, draw, event);
      } else {
        const hit = smartCandidate(smartCandidatesAt(draw.startPt));
        if (hit) appendAnnotation({ kind: 'region', text: '', rect: { ...hit.dest } });
        else onToast(t("workspace.noDetectedRegionHereSwitchToBox"));
      }
      return;
    }
    if (draw.mode === 'box') {
      commitBoxAnnotation(rect, draw, event);
      return;
    }
    if (rect.x2 - rect.x1 >= 10 && rect.y2 - rect.y1 >= 10) {
      const id = 'm-' + Date.now() + '-' + Math.random().toString(36).slice(2, 6);
      const region: MosaicRegion = {
        id, rect: clampRect(rect, activePage.width, activePage.height), style: mosaicStyle, strength: mosaicStrength,
        layer: hasTransformedBlocks ? 'post-explode' : 'pre-explode',
      };
      commitPages((prev) => prev.map((page) => page.id !== draw.pageId ? page :
        { ...page, mosaics: [...(page.mosaics ?? []), region] }));
      setSelectedMosaicId(id);
    } else {
      const { x, y } = draw.startPt;
      const hit = [...(activePage.mosaics ?? [])].reverse().find(({ rect: r }) =>
        x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2);
      setSelectedMosaicId(hit?.id ?? null);
    }
  };

  const handleArtboardPointerInterrupted = (event: React.PointerEvent<HTMLDivElement>) => {
    if (event.type === 'lostpointercapture' && event.target !== event.currentTarget) return;
    cancelEmbeddedDrag(event.pointerId);
    cancelBoxDraw(event.pointerId);
    cancelBrushStroke(event.pointerId);
  };

  const startExplodeSession = (
    event: React.PointerEvent<HTMLElement>,
    block: ExplodeBlock,
    kind: 'move' | 'resize',
    handle?: ResizeHandle
  ) => {
    if (!explodeInteractive || spacePressed || event.button !== 0 || !event.isPrimary ||
        explodeDragRef.current || !activePage || isCropLocked(activePage.id)) return;
    event.stopPropagation();
    const el = artboardRef.current;
    if (!el || !activePage) return;
    const rect = el.getBoundingClientRect();
    setSelectedBlockId(block.id);
    setSelectedMosaicId(null);
    setSelectedNoteId(notesByBlock.get(block.id)?.id ?? '');
    setSelectedNoteIndex(null);

    event.currentTarget.setPointerCapture(event.pointerId);
    explodeDragRef.current = {
      pointerId: event.pointerId,
      capture: event.currentTarget,
      kind,
      handle,
      blockId: block.id,
      pageId: activePage.id,
      startClientX: event.clientX,
      startClientY: event.clientY,
      origDest: block.dest,
      dest: block.dest,
      source: sliceSource(block, activePage.blocks),
      pageW: activePage.width,
      pageH: activePage.height,
      scaleX: activePage.width / rect.width,
      scaleY: activePage.height / rect.height,
      snapshot: activePage,
      origSelectedNoteId: selectedNoteId,
      touched: false,
    };
  };

  const startAnnotationDrag = (event: React.PointerEvent<HTMLElement>, note: AnnotationItem, handle?: ResizeHandle) => {
    if (tool !== 'select' || spacePressed || event.button !== 0 || !event.isPrimary || annDragRef.current) return;
    event.stopPropagation();
    const el = artboardRef.current;
    if (!el || !activePage) return;
    const rect = el.getBoundingClientRect();
    setSelectedNoteId(note.id);
    setSelectedEmbed(null);
    setSelectedMosaicId(null);
    setInspectorTab('page');
    if (note.blockId || note.movement) return;
    if (note.kind === 'region' && note.rect) {
      clearTimeout(hoverCloseTimerRef.current);
      setHoveredNoteId(null);
      setInlineEditNoteId(null);
      event.currentTarget.setPointerCapture(event.pointerId);
      annDragRef.current = {
        kind: 'region',
        noteId: note.id,
        pageId: activePage.id,
        pointerId: event.pointerId,
        capture: event.currentTarget,
        startClientX: event.clientX,
        startClientY: event.clientY,
        origRect: { ...note.rect },
        resize: handle ? { handle, rect: note.rect } : undefined,
        pageW: activePage.width,
        pageH: activePage.height,
        scaleX: activePage.width / rect.width,
        scaleY: activePage.height / rect.height,
        snapshot: activePage,
        moved: false,
      };
    } else if (note.kind === 'point' && note.point) {
      event.currentTarget.setPointerCapture(event.pointerId);
      annDragRef.current = {
        kind: 'point',
        noteId: note.id,
        pageId: activePage.id,
        pointerId: event.pointerId,
        capture: event.currentTarget,
        startClientX: event.clientX,
        startClientY: event.clientY,
        origPoint: { ...note.point },
        pageW: activePage.width,
        pageH: activePage.height,
        scaleX: activePage.width / rect.width,
        scaleY: activePage.height / rect.height,
        snapshot: activePage,
        moved: false,
      };
    }
  };

  const startCropSession = (event: React.PointerEvent<HTMLElement>, kind: 'move' | 'resize', handle?: ResizeHandle) => {
    if (spacePressed || event.button !== 0 || !event.isPrimary || cropDragRef.current ||
        !activePage || isCropLocked(activePage.id)) return;
    event.stopPropagation();
    const el = artboardRef.current;
    if (!el || !activePage || !cropRect) return;
    const rect = el.getBoundingClientRect();
    event.currentTarget.setPointerCapture(event.pointerId);
    cropDragRef.current = {
      pointerId: event.pointerId,
      capture: event.currentTarget,
      pageId: activePage.id,
      sessionId: cropSessionIdRef.current,
      kind,
      handle,
      startClientX: event.clientX,
      startClientY: event.clientY,
      origRect: { ...cropRect },
      pageW: activePage.width,
      pageH: activePage.height,
      scaleX: activePage.width / rect.width,
      scaleY: activePage.height / rect.height,
    };
  };

  const dismissSelectedBlock = () => {
    if (!selectedBlock || isCropLocked(activePage.id) || explodeDragRef.current) return;
    commitPages((prev) => prev.map((page) => page.id === activePage.id ? removeOutline(page, selectedBlock) : page));
    clearBlockSelection();
    setHoverBlockId(null);
    setInlineEditNoteId(null);
    setHoveredNoteId(null);
    setEditingNoteId(null);
    setEditingNoteIndex(null);
  };

  const resetBlockMovement = (blockId: string) => {
    if (isCropLocked(activePage.id)) return;
    commitPages((prev) => prev.map((page) => {
      if (page.id !== activePage.id) return page;
      const block = page.blocks.find((item) => item.id === blockId);
      return block ? moveBlock(page, block, block.source, page.annotations) : page;
    }));
    onToast(t("workspace.componentPositionReset"));
  };

  const resetAllExplodeBlocks = () => {
    if (isCropLocked(activePage.id)) return;
    commitPages((prev) => prev.map((page) => page.id !== activePage.id ? page :
      page.blocks.filter(isBlockTransformed).reduce((current, block) =>
        moveBlock(current, block, block.source, current.annotations), page)));
    onToast(t("workspace.allComponentsOnThisPageReset"));
  };

  const deleteNote = (note: AnnotationItem) => {
    if (isCropLocked(activePage.id) && (note.embeddedImageId || note.blockId || note.movement || note.parent?.confirmed)) return;
    if (note.embeddedImageId) {
      cancelEmbeddedDrag();
      setSelectedEmbed(null);
      setSelectedNoteId('');
    }
    if (inlineEditNoteId === note.id) setInlineEditNoteId(null);
    if (hoveredNoteId === note.id) setHoveredNoteId(null);
    commitPages((prev) => prev.map((page) => {
      if (page.id !== activePage.id) return page;
      if (note.embeddedImageId) return withEmbeddedImages(page,
        (page.embeddedImages ?? []).filter((image) => image.id !== note.embeddedImageId));
      const remaining = page.annotations.filter((item) => item !== note);
      const annotations = page.embeddedImages?.length ? reindexNotes(remaining) : remaining;
      const next = { ...page, annotations };
      const block = page.blocks.find((item) => item.id === note.blockId);
      if (block && !annotations.some((item) => item.blockId === block.id))
        return moveBlock(next, block, block.source, page.annotations);
      return next;
    }));
  };

  const updateNoteText = (note: AnnotationItem, val: string) => {
    const index = activePage.annotations.indexOf(note);
    if (index < 0) return;
    onUpdatePages((prev) => prev.map((page) => {
      if (page.id !== activePage.id || page.annotations[index]?.id !== note.id) return page;
      const annotations = page.annotations.slice();
      annotations[index] = { ...annotations[index], text: val };
      return { ...page, annotations };
    }));
  };

  const closeNoteEditor = (note: AnnotationItem, cancel = false) => {
    if (newEmptyRegion.current === note.id) {
      newEmptyRegion.current = null;
      if (cancel && !note.text.trim()) deleteNote(note);
    }
    setInlineEditNoteId(null);
    setEditingNoteId(null);
    setEditingNoteIndex(null);
  };

  const addGlobalGroupNote = () => {
    const id = `g-${Date.now()}`;
    const nextNum = groupNotes.reduce((m, g) => Math.max(m, g.number), 0) + 1;
    onUpdateGroupNotes((prev) => [...prev, { id, number: nextNum, text: '' }]);
    setInspectorTab('group');
    setEditingNoteIndex(null);
    setEditingNoteId(id);
  };

  const toggleExplodeMode = () => {
    setHoverBlockId(null);
    clearTimeout(explosionWaveTimerRef.current);
    if (!explodeActiveRef.current) {
      const previous = toolRef.current;
      if (previous !== 'explode') toolBeforeExplodeRef.current = previous === 'crop' ? 'box' : previous;
      explodeActiveRef.current = true;
      setExplodeActive(true);
      selectTool('explode');
      setExplosionWaveKey((key) => key + 1);
      setShowExplosionWave(true);
      explosionWaveTimerRef.current = setTimeout(() => setShowExplosionWave(false), 950);
      onToast(t("workspace.explodedViewEnabled"));
      return;
    }
    finishExplodeDrag();
    if (drawSessionRef.current?.mode === 'cut') cancelBoxDraw();
    explodeActiveRef.current = false;
    setExplodeActive(false);
    setShowExplosionWave(false);
    setSelectedBlockId(null);
    if (toolRef.current === 'explode') selectTool(toolBeforeExplodeRef.current);
  };

  const buildRenderedPngForActivePage = async (includeAnnotations = !hideAnnotations): Promise<{ dataUrl: string; pngBase64: string } | null> => {
    if (!activePage) return null;
    const bmp = sourceBitmapRef.current ?? (await loadBitmapForPage(activePage, artboardMediaRef.current));
    if (!bmp) return null;
    return composePageToPng(activePage, bmp, includeAnnotations).catch(() => null);
  };

  const handleCopyAnnotatedImage = async (includeNotesPanel = false) => {
    if (includeNotesPanel && isDesktopWebView()) {
      try {
        const { pages: [page] } = await attachRedactedPagesToPayload([activePage], [], t, artboardMediaRef.current);
        await desktopRpc('clipboard.copyImage', { page });
        onToast(t("workspace.annotatedImageCopied"));
      } catch (err) {
        onToast(err instanceof Error ? err.message : t("workspace.couldNotCopyTheImage"));
      }
      return;
    }
    const rendered = await buildRenderedPngForActivePage(includeNotesPanel || !hideAnnotations);
    if (!rendered || !rendered.pngBase64) {
      onToast(t("workspace.thisCanvasImageCouldnTBeEncoded"));
      return;
    }
    if (isDesktopWebView()) {
      try {
        await desktopRpc('clipboard.copyImage', { pngBase64: rendered.pngBase64 });
        onToast(t("workspace.annotatedImageCopied"));
      } catch (err) {
        onToast(err instanceof Error ? err.message : t("workspace.couldNotCopyTheImage"));
      }
      return;
    }
    try {
      const res = await fetch(rendered.dataUrl);
      const blob = await res.blob();
      await navigator.clipboard.write([new ClipboardItem({ 'image/png': blob })]);
      onToast(t("workspace.compositedImageCopiedToTheClipboard"));
    } catch {
      const a = document.createElement('a');
      a.href = rendered.dataUrl;
      a.download = `${activePage.name || 'edithere'}-annotated.png`;
      a.click();
      onToast(t("workspace.compositedPngDownloaded"));
    }
  };

  const handleSaveAnnotatedImage = async () => {
    const rendered = await buildRenderedPngForActivePage();
    if (!rendered || !rendered.pngBase64) {
      onToast(t("workspace.noImageToSave"));
      return;
    }
    const defaultName = `${activePage.name || 'edithere'}-annotated.png`;
    if (isDesktopWebView()) {
      try {
        const res = await desktopRpc<{ saved?: boolean }>(
          'file.saveImage',
          { defaultName, pngBase64: rendered.pngBase64 },
          0
        );
        if (res.saved) onToast(t("workspace.annotatedPngSaved"));
      } catch (err) {
        onToast(err instanceof Error ? err.message : t("workspace.couldNotSaveTheImage"));
      }
      return;
    }
    const a = document.createElement('a');
    a.href = rendered.dataUrl;
    a.download = defaultName;
    a.click();
    onToast(t("workspace.compositedPngExported"));
  };

  const handlePinCurrentPage = async () => {
    if (!isDesktopWebView()) {
      onToast(t("workspace.pinningImagesIsAvailableInTheWindows"));
      return;
    }
    try {
      const rendered = await buildRenderedPngForActivePage();
      if (!rendered?.pngBase64) throw new Error(t("workspace.thisCanvasImageCouldnTBeEncoded"));
      await desktopRpc('pin.page', { pageId: activePage.id, pngBase64: rendered.pngBase64 });
      onToast(t("workspace.imagePinnedInAFloatingWindow"));
    } catch (err) {
      onToast(err instanceof Error ? err.message : t("workspace.couldNotPinThisPage"));
    }
  };

  const handleSaveProject = async () => {
    if (checkPreviewValidation(false)) return;
    const handleValidation = captureValidationContext();
    const defaultName = `${activePage?.name || 'edithere-project'}.edithere`;
    if (isDesktopWebView()) {
      try {
        const payload = await prepareWorkspaceSnapshot(artboardMediaRef.current);
        const res = await desktopRpc<{ saved?: boolean }>(
          'file.saveProject',
          { defaultName, payload },
          0
        );
        if (res.saved) onToast(t("workspace.edithereProjectSaved"));
      } catch (err) {
        if (handleValidation(err)) return;
        onToast(err instanceof Error ? err.message : t("workspace.couldNotSaveTheProject"));
      }
      return;
    }
    downloadFeedbackJson(`${activePage?.name || 'edithere-project'}.json`);
    onToast(t("workspace.projectJsonExported"));
  };

  // Pointer events should never serialize a gallery. Reuse exactly what the open preview shows.
  const formatJson = () => JSON.stringify(buildFeedbackPayload(pages, groupNotes), null, 2);
  const previewJson = useMemo(() => jsonOpen ? formatJson() : undefined, [jsonOpen, pages, groupNotes]);
  const feedbackJson = () => previewJson ?? formatJson();

  const copyJson = async () => {
    if (checkPreviewValidation()) return;
    const handleValidation = captureValidationContext();
    try {
      if (isDesktopWebView()) {
        const payload = await prepareWorkspaceSnapshot(artboardMediaRef.current);
        await desktopRpc('clipboard.copyJsonText', { payload });
      } else {
        await navigator.clipboard.writeText(feedbackJson());
      }
      onToast(t("workspace.feedbackJsonCopied"));
    } catch (err) {
      if (handleValidation(err)) return;
      onToast(isDesktopWebView()
        ? (err instanceof Error ? err.message : t("workspace.copyJsonTextFailed"))
        : t("workspace.clipboardAccessWasBlockedUseExportTo"));
    }
  };

  const handleCopyFeedbackBundle = async () => {
    if (checkPreviewValidation()) return;
    const handleValidation = captureValidationContext();
    if (!isDesktopWebView()) {
      try {
        const bmp = sourceBitmapRef.current ?? (await loadBitmapForPage(activePage, artboardMediaRef.current));
        if (!bmp) throw new Error(t("workspace.thisCanvasImageCouldnTBeEncoded"));
        const { dataUrl } = await composePageToPng(activePage, bmp, false);
        const png = await (await fetch(dataUrl)).blob();
        await navigator.clipboard.write([new ClipboardItem({
          'image/png': png,
          'text/plain': new Blob([feedbackJson()], { type: 'text/plain' }),
        })]);
        onToast(t("workspace.copiedJsonImageItems", { count: 2 }));
      } catch (err) {
        if (handleValidation(err)) return;
        onToast(err instanceof Error ? err.message : t("workspace.couldNotCopyTheJsonBundle"));
      }
      return;
    }
    try {
      const redactedPayload = await attachRedactedPagesToPayload(pages, groupNotes, t, artboardMediaRef.current);
      const res = await desktopRpc<{ files?: number }>(
        'clipboard.copyFeedbackBundle',
        { payload: redactedPayload }
      );
      onToast(t("workspace.copiedJsonImageItems", { count: res.files ?? 2 }));
    } catch (err) {
      if (handleValidation(err)) return;
      onToast(err instanceof Error ? err.message : t("workspace.couldNotCopyTheJsonBundle"));
    }
  };

  const downloadJson = async () => {
    if (checkPreviewValidation()) return;
    const handleValidation = captureValidationContext();
    if (isDesktopWebView()) {
      try {
        const payload = await prepareWorkspaceSnapshot(artboardMediaRef.current);
        const res = await desktopRpc<{ saved?: boolean }>(
          'file.saveText',
          { payload, defaultName: 'feedback.json' },
          0
        );
        if (res.saved) onToast(t("workspace.feedbackJsonExported"));
      } catch (err) {
        if (handleValidation(err)) return;
        onToast(err instanceof Error ? err.message : t("workspace.exportFailed"));
      }
      return;
    }
    downloadFeedbackJson('edithere-gallery-feedback.json');
    onToast(t("workspace.feedbackJsonDownloaded"));
  };

  const downloadFeedbackJson = (name: string) => {
    const url = URL.createObjectURL(new Blob([feedbackJson()], { type: 'application/json' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = name;
    a.click();
    URL.revokeObjectURL(url);
  };

  const exportActions = {
    annotated: { label: t("preview.copyAnnotatedImage"), Icon: CopyImageIcon, run: () => void handleCopyAnnotatedImage(true) },
    original: { label: t("workspace.copyJsonImage"), Icon: CopyBundleIcon, run: () => void handleCopyFeedbackBundle() },
    text: { label: t("workspace.copyJsonText"), Icon: CopyTextIcon, run: () => void copyJson() },
    project: { label: t("preview.saveProject"), Icon: SaveProjectIcon, run: () => void handleSaveProject() },
  };
  const exportChoices = Object.entries(exportActions);
  const renderWorkspaceActions = (dock: boolean) => {
    const { label, Icon, run } = exportActions[exportAction];
    return <>
      <div className="workspace-export">
        <button className={dock ? 'dock-tool copy-cta' : 'button secondary'} onClick={run} title={label}>
          <Icon size={15} /><span>{label}</span>
        </button>
        <DropdownMenu.Root>
          <DropdownMenu.Trigger asChild>
            <button className={dock ? 'dock-tool icon-only' : 'button secondary icon-only'}
              aria-label={t("workspace.moreActions")} title={t("workspace.moreActions")}>
              <MoreIcon size={16} className="workspace-export-more" />
            </button>
          </DropdownMenu.Trigger>
          <DropdownMenu.Portal>
            <DropdownMenu.Content className="dropdown-menu" side="top" sideOffset={8} align="end">
              {exportChoices.map(([id, { label: itemLabel, Icon: ItemIcon, run: itemRun }]) => (
                <DropdownMenu.Item key={id} className="dropdown-item" onSelect={itemRun}>
                  <ItemIcon size={14} />{itemLabel}
                </DropdownMenu.Item>
              ))}
              <DropdownMenu.Separator className="dropdown-separator" />
              <DropdownMenu.Label className="workspace-export-label">{t("workspace.setDefaultExportAction")}</DropdownMenu.Label>
              <DropdownMenu.RadioGroup value={exportAction}
                onValueChange={(action) => onChangeExportAction(action as WorkspaceExportAction)}>
                {exportChoices.map(([id, { label: itemLabel }]) => (
                  <DropdownMenu.RadioItem key={id} value={id} className="dropdown-item">
                    <span aria-hidden="true">{id === exportAction ? '●' : '○'}</span>{itemLabel}
                  </DropdownMenu.RadioItem>
                ))}
              </DropdownMenu.RadioGroup>
              <DropdownMenu.Separator className="dropdown-separator" />
              <DropdownMenu.Item className="dropdown-item" onSelect={() => setJsonOpen(true)}>
                <JsonFileIcon size={14} />{t("workspace.viewOrExportJson")}
              </DropdownMenu.Item>
              <DropdownMenu.Item className="dropdown-item" onSelect={resetCanvasView}>
                <FitCanvasIcon size={14} />{t("workspace.fitAndCenterCanvasTooltip")}
              </DropdownMenu.Item>
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu.Root>
      </div>
      {onAnalyze && (
        <button className={dock ? 'dock-tool analyze-cta' : 'button primary'} onClick={onAnalyze}
          {...(dock ? tipProps(t("workspace.openAiAnalysis")) : {})}>
          <AiSparkleIcon size={15} /><span>{t("app.aiAnalysis")}</span>
        </button>
      )}
    </>;
  };

  const shortcutActions: Record<(typeof WORKSPACE_SHORTCUT_IDS)[number], () => void> = {
    open: onOpenFiles,
    paste: onPasteImage,
    save: () => void handleSaveProject(),
    export: () => setJsonOpen(true),
    copy: () => void handleCopyAnnotatedImage(),
    copyJson: () => void handleCopyFeedbackBundle(),
    saveImage: () => void handleSaveAnnotatedImage(),
    pinImage: () => void handlePinCurrentPage(),
    hideAnnotations: () => setHideAnnotations((hidden) => !hidden),
    addGlobalNote: addGlobalGroupNote,
    undo: handleUndo,
    redo: handleRedo,
    fit: resetCanvasView,
    delete: () => {
      if (selectedBlock) return dismissSelectedBlock();
      if (selectedMosaicId) {
        if (isCropLocked(activePage.id)) return;
        commitPages((prev) => prev.map((page) => page.id === activePage.id
          ? { ...page, mosaics: (page.mosaics ?? []).filter((mosaic) => mosaic.id !== selectedMosaicId) }
          : page));
        setSelectedMosaicId(null);
        return;
      }
      const note = activePage.annotations.find((item) => item.id === selectedNoteId);
      if (note) deleteNote(note);
    },
    close: () => {
      if (cancelEmbeddedDrag()) return;
      if (selectedImage && !inlineEditNoteId && !editingNoteId) {
        setSelectedEmbed(null);
        return;
      }
      if (cancelAnnotationDrag() || cancelExplodeDrag() ||
          cancelBoxDraw() || cancelBrushStroke() || endPanDrag(undefined, true)) return;
      if (jsonOpen) {
        setJsonOpen(false);
      } else if (inlineEditNoteId || hoveredNoteId || editingNoteId) {
        const draft = activePage.annotations.find(({ id }) => id === newEmptyRegion.current);
        if (draft && (draft.id === inlineEditNoteId || draft.id === editingNoteId)) closeNoteEditor(draft, true);
        setInlineEditNoteId(null);
        setHoveredNoteId(null);
        setEditingNoteId(null);
      } else if (tool === 'crop') {
        returnToCanvasTool();
      } else if (explodeActive && selectedBlockId) {
        clearBlockSelection();
      } else if (tool === 'select' && selectedNoteId) {
        setSelectedNoteId('');
      } else if (!explodeActive) {
        onClose();
      }
    },
    smart: () => selectTool('smart'),
    point: () => selectTool('point'),
    rectangle: () => selectTool('box'),
    adjust: () => {
      setHoveredNoteId(null);
      setInlineEditNoteId(null);
      selectTool('select');
    },
    explode: toggleExplodeMode,
    component: () => {
      if (!explodeActive) return;
      selectTool('explode');
      setSelectedBlockId(hoverBlockId ?? selectedBlockId ?? activePage.blocks[0]?.id ?? null);
    },
  };

  const shortcutActionsRef = useRef(shortcutActions);
  shortcutActionsRef.current = shortcutActions;
  const shortcutDialogOpenRef = useRef(jsonOpen);
  shortcutDialogOpenRef.current = jsonOpen;
  const galleryDialogOpenRef = useRef(false);
  galleryDialogOpenRef.current = addPageOpen || renamePageId !== null || removePageTarget !== undefined;
  const handleCanvasKeyRef = useRef<(event: KeyboardEvent) => void>(() => {});
  handleCanvasKeyRef.current = (event) => {
    if (jsonOpen) return;
    onViewShortcut(event);
    if (event.defaultPrevented) return;
    const key = event.key.toLowerCase();
    if (selectedImage && tool === 'select' && ['delete', 'backspace'].includes(key)) {
      event.preventDefault();
      shortcutActions.delete();
    } else if ((event.ctrlKey || event.metaKey) && !event.altKey && ['z', 'y'].includes(key)) {
      event.preventDefault();
      restoreHistory(key === 'z' && !event.shiftKey);
    } else if (event.code === 'Space' && !event.ctrlKey && !event.altKey && !event.metaKey && !event.shiftKey) {
      event.preventDefault();
      setSpacePressed(true);
    } else if ((event.ctrlKey || event.metaKey) && ['+', '=', '-'].includes(event.key)) {
      event.preventDefault();
      stepZoom(event.key === '-' ? 1 / ZOOM_STEP : ZOOM_STEP);
    } else if (event.key === 'Enter' && tool === 'crop' && cropRect) {
      event.preventDefault();
      void confirmCrop();
    }
  };

  useEffect(() => {
    const matchShortcut = createShortcutMatcher(shortcuts, WORKSPACE_SHORTCUT_IDS);
    const matchDialogShortcut = createShortcutMatcher(shortcuts, ['close']);
    const onKeyDown = (event: KeyboardEvent) => {
      if (galleryDialogOpenRef.current || event.repeat) return;
      if (!canHandleShortcut(event)) {
        if (!event.defaultPrevented && !event.isComposing && matchDialogShortcut(event) &&
            event.target instanceof Element && event.target.closest('.note-textarea')) {
          event.preventDefault();
          shortcutActionsRef.current.close();
        }
        return;
      }
      if (event.target instanceof Element && (event.target.closest('[role="menu"]') ||
          ((event.key === 'Enter' || event.code === 'Space') && event.target.closest('.gallery-strip button')))) return;
      const action = shortcutDialogOpenRef.current ? matchDialogShortcut(event) : matchShortcut(event);
      if (action) {
        if (action === 'paste') event.preventDefault();
        shortcutActionsRef.current[action]();
      }
      else if (!event.defaultPrevented) handleCanvasKeyRef.current(event);
    };
    const onKeyUp = (event: KeyboardEvent) => {
      if (event.code === 'Space') setSpacePressed(false);
    };
    const onBlur = () => {
      cancelAnnotationDrag();
      cancelEmbeddedDrag();
      finishExplodeDrag();
      cancelBoxDraw();
      cancelBrushStroke();
      endPanDrag();
      endCropDrag();
      setSpacePressed(false);
    };
    window.addEventListener('keydown', onKeyDown, true);
    window.addEventListener('keyup', onKeyUp);
    window.addEventListener('blur', onBlur);
    return () => {
      window.removeEventListener('keydown', onKeyDown, true);
      window.removeEventListener('keyup', onKeyUp);
      window.removeEventListener('blur', onBlur);
    };
  }, [shortcuts]);

  const pctX = (px: number) => `${(px / activePage.width) * 100}%`;
  const pctY = (px: number) => `${(px / activePage.height) * 100}%`;
  const rectStyle = (r: PixelRect) => ({
    left: pctX(r.x1),
    top: pctY(r.y1),
    width: pctX(r.x2 - r.x1),
    height: pctY(r.y2 - r.y1),
  });

  const parentControls = (note: AnnotationItem) => {
    if (!note.parent || note.parent.confirmed) return null;
    const update = (keep: boolean) => commitPages((previous) => previous.map((page) => page.id !== activePage.id
      ? page
      : { ...page, annotations: page.annotations.map((item) => item.id === note.id
        ? { ...item, parent: keep && note.parent ? { ...note.parent, confirmed: true } : null }
        : item) }));
    return <div className="note-parent-choice">
      <span>{t("workspace.confirmParentNote")}</span>
      <button className="button secondary sm" onMouseDown={(e) => e.preventDefault()} onClick={() => update(true)}>{t("workspace.keepChildNote")}</button>
      <button className="button secondary sm" onMouseDown={(e) => e.preventDefault()} onClick={() => update(false)}>{t("workspace.keepStandaloneNote")}</button>
    </div>;
  };

  const notePlaceholder = (note: AnnotationItem) =>
    t(note.embeddedImageId ? 'workspace.embeddedImageNotePlaceholder' :
      note.movement ? 'workspace.clickToAddANoteAPosition' : 'validation.requiredText');
  const localIssues = useMemo(
    () => collectPreviewIssues([activePage], groupNotes, false),
    [activePage.annotations, activePage.embeddedImages, activePage.id, activePage.width, activePage.height, groupNotes],
  );
  const { pageIssues, groupIssues } = useMemo(() => {
    const pageIssues = new Map<number, ValidationIssue>();
    const groupIssues = new Map<number, ValidationIssue>();
    for (const issue of validationIssues) {
      const target = resolveValidationTarget(issue, pages, groupNotes);
      if (!target || (target.pageId && target.pageId !== activePage.id)) continue;
      const index = target.pageId ? pageIssues : groupIssues;
      if (!index.has(target.index)) index.set(target.index, issue);
    }
    // Preview issues were collected from these exact arrays, including duplicate IDs.
    for (const issue of localIssues) {
      const index = issue.noteIndex ?? issue.groupNoteIndex;
      const target = issue.pageId ? pageIssues : groupIssues;
      if (index && !target.has(index - 1)) target.set(index - 1, issue);
    }
    return { pageIssues, groupIssues };
  }, [validationIssues, pages, groupNotes, activePage.id, localIssues]);

  const renderInlinePopover = (note: AnnotationItem, anchorX: number) => {
    const placeLeft = anchorX > activePage.width * 0.58;
    const isEditing = inlineEditNoteId === note.id;

    return (
      <div
        className={`inline-note-popover ${placeLeft ? 'place-left' : ''}`}
        onPointerDown={(e) => e.stopPropagation()}
        onClick={(e) => e.stopPropagation()}
        onPointerEnter={() => scheduleHoverOpen(note.id)}
        onPointerLeave={() => {
          if (!isEditing) scheduleHoverClose(note.id);
        }}
      >
        <div className="inline-note-head">
          <span className={`note-num ${note.movement ? 'explode' : ''}`} style={{ width: 18, height: 18, fontSize: 10 }}>
            {note.number}
          </span>
          <span className="badge neutral">
            {note.movement
              ? t("workspace.offset", { xSign: note.movement.dx >= 0 ? '+' : '', x: note.movement.dx, ySign: note.movement.dy >= 0 ? '+' : '', y: note.movement.dy })
              : note.kind === 'point'
                ? t("workspace.point")
                : t("settings.boxAnnotation")}
          </span>
          <div className="inline-note-actions">
            <button
              className="icon-button"
              title={t("workspace.editAnnotation")}
              onMouseDown={(e) => e.preventDefault()}
              onClick={() => setInlineEditNoteId(isEditing ? null : note.id)}
            >
              <EditIcon size={12} />
            </button>
            {note.movement && note.blockId && (
              <button
                className="icon-button"
                title={t("workspace.resetComponentPosition")}
                disabled={cropLocked}
                onMouseDown={(e) => e.preventDefault()}
                onClick={() => resetBlockMovement(note.blockId!)}
              >
                <ResetIcon size={12} />
              </button>
            )}
            <button
              className="icon-button"
              title={t("workspace.deleteAnnotation")}
              onMouseDown={(e) => e.preventDefault()}
              disabled={cropLocked && Boolean(note.blockId || note.movement || note.parent?.confirmed)}
              onClick={() => deleteNote(note)}
            >
              <DeleteIcon size={12} />
            </button>
          </div>
        </div>

        {isEditing ? (
          <textarea
            autoFocus
            className="note-textarea"
            style={{ minHeight: 58 }}
            placeholder={notePlaceholder(note)}
            value={note.text}
            onChange={(e) => updateNoteText(note, e.target.value)}
            onKeyDown={(e) => {
              if (e.key === 'Enter' && !e.shiftKey) {
                e.preventDefault();
                closeNoteEditor(note);
              } else if (e.key === 'Escape') {
                e.stopPropagation();
                closeNoteEditor(note, true);
              }
            }}
            onBlur={() => closeNoteEditor(note)}
          />
        ) : (
          <button
            className={`inline-note-body ${!note.text ? 'placeholder' : ''}`}
            onClick={() => setInlineEditNoteId(note.id)}
          >
            {note.text || notePlaceholder(note)}
          </button>
        )}

        {parentControls(note)}
      </div>
    );
  };

  const hoveredBlock = smartBlocks.find((block) => block.id === hoverBlockId);
  const pageMosaics = activePage?.mosaics ?? [];
  const pageStrokes = activePage?.brushStrokes ?? [];
  const hasTransformedBlocks = Boolean(activePage?.blocks.some(isBlockTransformed));
  const orderedGalleryPages = pages.map((page, originalIndex) => ({ page, originalIndex }));
  const handleScale = 100 / zoom;
  const selectedLayer = embedPreview ?? selectedImage;
  const rotatingLayer = embedDragRef.current?.handle === 'rotate';
  const nwBadgeOffset = (number: number) => {
    const width = inspectorOpen ? 22 : 28;
    const digitWidth = inspectorOpen ? 7 : 8;
    const radius = Math.max(width, String(number).length * digitWidth + (inspectorOpen ? 14 : 16)) / 2;
    return -(radius * 1.12 + 7 * handleScale);
  };
  const canUndo = !pendingCropPageId && history.undo.length > 0;
  const canRedo = !pendingCropPageId && history.redo.length > 0;
  const componentButton = (
    <button className="button ghost sm" onClick={() => selectTool('explode')}
      {...tipProps(shortcutLabel(t("workspace.adjustOrSplitComponents"), 'component'))}>
      {t("workspace.adjustOrSplitComponents")}
    </button>
  );
  const componentButtonInToolBar = explodeActive && <><span className="dock-subbar-sep" />{componentButton}</>;
  const canPanActive = tool === 'pan' || spacePressed;
  const isDrawingTool =
    !canPanActive && (tool === 'box' || tool === 'point' || tool === 'mosaic' || tool === 'brush');
  const isVideoPage = Boolean(activePage?.isVideo);

  return (
    <div className={`workspace-root ${!inspectorOpen ? 'inspector-collapsed' : ''}`}>
      {/* Main Canvas Architecture */}
      <section className="canvas-surface">
        <div className="canvas-column" ref={canvasColRef}>
          <div className="canvas-top-hud">
            <div className="canvas-meta-chip">
              <span className="canvas-meta-dot" />
              <strong>{activePage.name}</strong>
              <code>{activePage.width} × {activePage.height}</code>
              <span>·</span>
              <span>{activePage.routeHint}</span>
            </div>

            <div className="canvas-top-right-hud">
              <div className="canvas-zoom-pill">
                <button
                  className="icon-button"
                  disabled={!canUndo}
                  onClick={handleUndo}
                  aria-label={t("workspace.undo")}
                  {...tipProps(shortcutLabel(t("workspace.undoTooltip"), 'undo'), 'below')}
                >
                  <UndoIcon size={14} />
                </button>
                <button
                  className="icon-button"
                  disabled={!canRedo}
                  onClick={handleRedo}
                  aria-label={t("workspace.redo")}
                  {...tipProps(shortcutLabel(t("workspace.redoTooltip"), 'redo'), 'below')}
                >
                  <RedoIcon size={14} />
                </button>
                <button
                  className={`icon-button ${hideAnnotations ? 'is-active' : ''}`}
                  onClick={() => setHideAnnotations((h) => !h)}
                  aria-label={hideAnnotations ? t("workspace.showAnnotations") : t("workspace.hideAnnotations")}
                  {...tipProps(shortcutLabel(hideAnnotations ? t("workspace.showAnnotationMarkers") : t("workspace.hideAnnotationMarkers"), 'hideAnnotations'), 'below')}
                >
                  {hideAnnotations ? <HideIcon size={14} /> : <ShowIcon size={14} />}
                </button>
              </div>

              <div className="canvas-zoom-pill">
                <button
                  className="icon-button"
                  aria-label={t("workspace.zoomOut")}
                  onClick={() => stepZoom(1 / ZOOM_STEP)}
                  {...tipProps(t("workspace.zoomOut"), 'below')}
                >
                  <MinusIcon size={14} />
                </button>
                <button className="button ghost sm" onClick={toggleActualSize}
                  aria-label={t("workspace.toggleActualPixelSize")}>
                  {Math.round(zoom * pixelFitScale)}%
                </button>
                <button
                  className="icon-button"
                  aria-label={t("workspace.zoomIn")}
                  onClick={() => stepZoom(ZOOM_STEP)}
                  {...tipProps(t("workspace.zoomIn"), 'below')}
                >
                  <PlusIcon size={14} />
                </button>
                <button
                  className="button ghost sm"
                  onClick={resetCanvasView}
                  {...tipProps(shortcutLabel(t("workspace.fitAndCenterCanvas"), 'fit'), 'below')}
                >{t("workspace.fit")}</button>
              </div>

              <div className="canvas-zoom-pill">
                <button
                  className={`inspector-toggle-btn ${inspectorOpen ? 'is-open' : ''}`}
                  aria-label={inspectorOpen ? t("workspace.collapseAnnotationPanel") : t("workspace.expandAnnotationPanel")}
                  onClick={() => {
                    setInspectorOpen((o) => !o);
                    setInlineEditNoteId(null);
                  }}
                  {...tipProps(inspectorOpen ? t("workspace.collapseAnnotationPanel") : t("workspace.expandAnnotationPanel"), 'below')}
                >
                  {inspectorOpen ? <InspectorCloseIcon size={14} /> : <InspectorOpenIcon size={14} />}
                  <span>{t("workspace.annotationPanel")}</span>
                  <span className="inspector-toggle-count">{activePage.annotations.length}</span>
                </button>
              </div>
            </div>
          </div>

          <div
            ref={stageRef}
            className={`canvas-stage-wrap ${canPanActive ? 'can-pan' : ''} ${isPanning ? 'is-panning' : ''}`}
            onPointerDownCapture={handleStagePointerDownCapture}
            onPointerDown={handleStagePointerDown}
            onMouseDownCapture={preventMiddleClickDefault}
            onAuxClickCapture={preventMiddleClickDefault}
          >
            <div className="canvas-stage-inner">
              <div
                ref={artboardRef}
                tabIndex={-1}
                className={`artboard ${isPanning ? 'is-panning' : ''} ${
                  isDrawingTool ? 'cursor-crosshair drawing-tool-active' : ''
                } ${drawingSlice ? 'drawing-slice' : ''
                } ${tool === 'smart' && draftBox ? 'cursor-crosshair' : ''
                } ${explodeInteractive || tool === 'smart' ? 'component-hit-testing' : ''
                }`}
                style={{
                  aspectRatio: `${activePage.width} / ${activePage.height}`,
                  width: `min(100cqw, calc(100cqh * ${activePage.width} / ${activePage.height}))`,
                  transform: `translate(${panOffset.x}px, ${panOffset.y}px) scale(${zoom / 100})`,
                }}
                onPointerDownCapture={selectEmbeddedImageInsideNote}
                onPointerDown={handleArtboardPointerDown}
                onPointerMove={handleArtboardPointerMove}
                onPointerUp={handleArtboardPointerUp}
                onPointerCancel={handleArtboardPointerInterrupted}
                 onLostPointerCapture={handleArtboardPointerInterrupted}
                onPointerLeave={() => {
                  smartLevelRef.current = 0;
                  setHoverBlockId(null);
                  hideLoupe();
                }}
              >
                <div className="artboard-media" ref={artboardMediaRef}>
                  <SceneArtwork sceneId={activePage.sceneId} imageUrl={activePage.imageUrl} />
                </div>

                <canvas
                  hidden
                  ref={resultCanvasRef}
                  className="artboard-composite"
                  width={activePage.width}
                  height={activePage.height}
                />

                {!!activePage.embeddedImages?.length && (
                  <div className="artboard-embedded-layer">
                    {activePage.embeddedImages.map((image) => {
                      const layer = selectedImage === image ? selectedLayer ?? image : image;
                      const source = embeddedImages.sourceRect(image);
                      const scaleX = 100 / (source.x2 - source.x1), scaleY = 100 / (source.y2 - source.y1);
                      const mediaStyle = {
                        left: `${-source.x1 * scaleX}%`, top: `${-source.y1 * scaleY}%`,
                        width: `${image.naturalWidth * scaleX}%`, height: `${image.naturalHeight * scaleY}%`,
                      };
                      return (
                        <div key={image.id} className="artboard-embedded-image"
                          style={{ ...rectStyle(layer.rect), transform: `rotate(${layer.rotation ?? 0}deg)` }}>
                          {image.mimeType === 'image/gif' ? <EmbeddedGif image={image} style={mediaStyle} /> :
                            <img src={image.dataUrl} alt={image.name} draggable={false} style={mediaStyle} />}
                        </div>
                      );
                    })}
                  </div>
                )}

                {/* Freehand Vector Brush Layer */}
                {activeStroke && (
                  <svg
                    className="brush-svg-layer"
                    viewBox={`0 0 ${activePage.width} ${activePage.height}`}
                    preserveAspectRatio="none"
                    aria-hidden="true"
                  >
                    <path
                      ref={previewPathRef}
                      d={activeStroke.initialPath}
                      fill="none"
                      stroke={activeStroke.color}
                      strokeWidth={activeStroke.width}
                      strokeOpacity={activeStroke.opacity ?? 1}
                      strokeLinecap="round"
                      strokeLinejoin="round"
                    />
                  </svg>
                )}

                {/* Selectable Mosaic Outlines in Mosaic or Select tool */}
                {(tool === 'mosaic' || tool === 'select') &&
                  pageMosaics.map((m) => (
                    <div
                      key={m.id}
                      className={`mosaic-region-outline ${selectedMosaicId === m.id ? 'selected' : ''}`}
                      style={rectStyle(m.rect)}
                      onPointerDown={(e) => {
                        if (spacePressed) return;
                        e.stopPropagation();
                        setSelectedMosaicId(m.id);
                      }}
                    />
                  ))}

                {/* Brief Entry Rainbow Ripple Only (Explode) */}
                {explodeActive && showExplosionWave && explosionWaveKey > 0 && (
                  <div key={explosionWaveKey} className="explosion-wave" aria-hidden="true" />
                )}

                {/* Smart hover highlight */}
                {!hideAnnotations && tool === 'smart' && !draftBox && hoveredBlock && (
                  <div className="smart-block-hover" style={rectStyle(hoveredBlock.dest)}>
                    <span className="smart-block-size">
                      <span>{Math.round(hoveredBlock.dest.x2 - hoveredBlock.dest.x1)} × {Math.round(hoveredBlock.dest.y2 - hoveredBlock.dest.y1)}</span>
                      {smartHoverLevel.count >= 2 && (
                        <span className="smart-block-level">
                          {t("workspace.smartScrollLevel", { level: smartHoverLevel.index + 1, count: smartHoverLevel.count })}
                        </span>
                      )}
                    </span>
                  </div>
                )}

                {explodeActive && (
                  <>
                    <div className="explode-guides">
                      {activePage.blocks.map((block) => {
                        const transformed = isBlockTransformed(block);
                        const isSelected = selectedBlockId === block.id;
                        const isHovered = explodeInteractive && hoverBlockId === block.id;
                        const linkedNote = notesByBlock.get(block.id);
                        const offset = !hideAnnotations && linkedNote ? nwBadgeOffset(linkedNote.number) : 0;

                        return (
                          <div
                            key={`guide-${block.id}`}
                            ref={isSelected ? selectedOutlineRef : undefined}
                            className={`explode-block ${!explodeInteractive || cropLocked ? 'passive' : ''} ${isSelected ? 'selected' : ''} ${isHovered ? 'hovered' : ''} ${transformed ? 'moved' : ''}`}
                            data-block-id={block.id}
                            style={{ ...rectStyle(block.dest), zIndex: isSelected && block.manual ? explodeStack.size : explodeStack.get(block.id) }}
                            onPointerEnter={() => setHoverBlockId(block.id)}
                            onPointerLeave={() =>
                              setHoverBlockId((cur) => (cur === block.id ? null : cur))
                            }
                            onPointerDown={(e) => startExplodeSession(e, block, 'move')}
                            onDoubleClick={(e) => {
                              e.stopPropagation();
                              if (transformed && explodeInteractive) resetBlockMovement(block.id);
                            }}
                          >
                            {isSelected && explodeInteractive && !cropLocked &&
                              RESIZE_HANDLES.map((h) => (
                                <div
                                  key={h.id}
                                  className={`explode-handle handle-${h.id}`}
                                  style={{ cursor: h.cursor, transform: `translate(-50%, -50%) scale(${handleScale})`,
                                    ...(h.id === 'nw' && offset ? { left: offset, top: offset } : {}) }}
                                  onPointerDown={(e) => startExplodeSession(e, block, 'resize', h.id)}
                                />
                              ))}
                          </div>
                        );
                      })}
                    </div>

                    {!hideAnnotations && hasTransformedBlocks && (
                      <svg
                        className="explode-trajectories"
                        viewBox={`0 0 ${activePage.width} ${activePage.height}`}
                        preserveAspectRatio="none"
                        aria-hidden="true"
                      >
                        {activePage.blocks.map((block) => {
                          if (!isBlockTransformed(block)) return null;
                          const x1 = (block.source.x1 + block.source.x2) / 2;
                          const y1 = (block.source.y1 + block.source.y2) / 2;
                          const x2 = (block.dest.x1 + block.dest.x2) / 2;
                          const y2 = (block.dest.y1 + block.dest.y2) / 2;
                          const len = Math.hypot(x2 - x1, y2 - y1);
                          if (len < 6) return null;
                          const ux = (x2 - x1) / len;
                          const uy = (y2 - y1) / len;
                          const nx = -uy;
                          const ny = ux;
                          const head = Math.min(11, Math.max(6, len * 0.25));
                          const p1x = x2 - ux * head + nx * head * 0.45;
                          const p1y = y2 - uy * head + ny * head * 0.45;
                          const p2x = x2 - ux * head - nx * head * 0.45;
                          const p2y = y2 - uy * head - ny * head * 0.45;
                          const active = selectedBlockId === block.id;

                          return (
                            <g key={`traj-${block.id}`} opacity={active ? 0.96 : 0.72}>
                              <line
                                x1={x1}
                                y1={y1}
                                x2={x2}
                                y2={y2}
                                stroke="rgba(255,255,255,0.85)"
                                strokeWidth={active ? 4 : 3.2}
                                strokeLinecap="round"
                                vectorEffect="non-scaling-stroke"
                              />
                              <line
                                x1={x1}
                                y1={y1}
                                x2={x2}
                                y2={y2}
                                stroke="var(--accent)"
                                strokeWidth={active ? 2 : 1.5}
                                strokeLinecap="round"
                                vectorEffect="non-scaling-stroke"
                              />
                              <polyline
                                points={`${p1x},${p1y} ${x2},${y2} ${p2x},${p2y}`}
                                fill="none"
                                stroke="var(--accent)"
                                strokeWidth={active ? 2 : 1.5}
                                strokeLinecap="round"
                                strokeLinejoin="round"
                                vectorEffect="non-scaling-stroke"
                              />
                              <circle
                                cx={x1}
                                cy={y1}
                                r={Math.max(2.5, activePage.width / 240)}
                                fill="#ffffff"
                                stroke="var(--accent)"
                                strokeWidth={1.5}
                                vectorEffect="non-scaling-stroke"
                              />
                            </g>
                          );
                        })}
                      </svg>
                    )}
                  </>
                )}

                {!hideAnnotations && activePage.annotations.map((note, index) => {
                  if (note.embeddedImageId) {
                    const layer = selectedLayer?.id === note.embeddedImageId ? selectedLayer :
                      activePage.embeddedImages?.find((image) => image.id === note.embeddedImageId);
                    if (!layer) return null;
                    const { x, y } = embeddedImages.annotationAnchor(layer, activePage);
                    return (
                      <div key={note.id} className="annotation-badge-anchor embedded-note-pin"
                        data-note-id={note.id} style={{ left: pctX(x), top: pctY(y) }}>
                        <button type="button" className="corner-badge" title={note.text || notePlaceholder(note)}
                          onPointerDown={(event) => event.stopPropagation()}
                          onClick={(event) => {
                            event.stopPropagation();
                            selectTool('select');
                            selectEmbedded(layer.id);
                            if (!inspectorOpen) setInlineEditNoteId(note.id);
                          }}>{note.number}</button>
                        {!inspectorOpen && inlineEditNoteId === note.id && renderInlinePopover(note, x)}
                      </div>
                    );
                  }
                  const preview = annotationResizePreview?.pageId === activePage.id && annotationResizePreview.noteId === note.id
                    ? annotationResizePreview.rect : undefined;
                  const rect = note.kind === 'region' ? resolveAnnotationRect(note, activePage.blocks, preview) : undefined;
                  const point = note.kind === 'point' ? note.point : undefined;
                  if (!rect && !point) return null;

                  const linked = Boolean(note.blockId || note.movement);
                  const selected = selectedNoteId === note.id && (selectedNoteIndex === null || selectedNoteIndex === index);
                  const issue = pageIssues.get(index);
                  const invalid = issue ? 'validation-error' : '';
                  const canResize = Boolean(rect && tool === 'select' && !linked);
                  const showHandles = canResize && selected;
                  const linkedHandles = explodeInteractive && !cropLocked && linked && selectedBlockId === note.blockId;
                  const showPopover = !inspectorOpen && (inlineEditNoteId === note.id ||
                    (!showHandles && !linkedHandles && hoveredNoteId === note.id));
                  const outside = rect && !linked && !inspectorOpen &&
                    Math.max(rect.x2 - rect.x1, rect.y2 - rect.y1) * pixelFitScale < 36 * window.devicePixelRatio;
                  const x = rect?.x1 ?? point!.x;
                  const y = rect?.y1 ?? point!.y;
                  const nwOffset = outside ? 8 * handleScale : nwBadgeOffset(note.number);
                  return (
                    <Fragment key={`${index}:${note.id}`}>
                      {rect && (
                        <div
                          className={`box-annotation-rect ${invalid} ${note.parent && !note.parent.confirmed ? 'pending-parent' : ''} ${selected ? 'selected' : ''} ${canResize ? 'draggable' : ''} ${showHandles ? 'resizable' : ''}`}
                          data-note-id={note.id}
                          style={rectStyle(rect)}
                          onPointerDown={(e) => startAnnotationDrag(e, note)}
                          onClick={(e) => {
                            e.stopPropagation();
                            selectNote(note, index);
                            setInspectorTab('page');
                          }}
                        >
                          {showHandles && (
                            <div className="annotation-resize-handles" style={{ minWidth: 36 * handleScale, minHeight: 36 * handleScale }}>
                              {RESIZE_HANDLES.map((h) => (
                                <div
                                  key={h.id}
                                  className={`explode-handle handle-${h.id}`}
                                  style={{ cursor: h.cursor, transform: `translate(-50%, -50%) scale(${handleScale})`,
                                    ...(h.id === 'nw' ? { left: nwOffset, top: nwOffset } : {}) }}
                                  onPointerDown={(e) => startAnnotationDrag(e, note, h.id)}
                                  onClick={(e) => e.stopPropagation()}
                                />
                              ))}
                            </div>
                          )}
                        </div>
                      )}
                      <div className={`annotation-badge-anchor ${showPopover ? 'has-popover' : ''}`}
                        data-note-id={note.id} style={{ left: pctX(x), top: pctY(y) }}>
                        <button
                          type="button"
                          title={issue && validationMessage(t, issue)}
                          className={point ? `point-pin ${invalid} ${selected ? 'selected' : ''} ${tool === 'select' ? 'draggable' : ''}`
                            : `corner-badge ${invalid} ${linked ? 'explode' : ''} ${outside ? 'outside-small-box' : ''}`}
                          style={outside ? { scale: handleScale } : undefined}
                          onPointerEnter={() => { if (!inspectorOpen) scheduleHoverOpen(note.id); }}
                          onPointerLeave={() => {
                            if (!inspectorOpen && inlineEditNoteId !== note.id) scheduleHoverClose(note.id);
                          }}
                          onPointerDown={(e) => {
                            if (point) startAnnotationDrag(e, note);
                            e.stopPropagation();
                          }}
                          onClick={(e) => {
                            e.stopPropagation();
                            selectNote(note, index);
                            setInspectorTab('page');
                            if (!inspectorOpen) {
                              scheduleHoverOpen(note.id);
                              setInlineEditNoteId(note.id);
                            }
                          }}
                        >
                          {note.number}
                        </button>
                        {showPopover && renderInlinePopover(note, x)}
                      </div>
                    </Fragment>
                  );
                })}

                {!hideAnnotations && tool === 'select' && selectedLayer && (
                  <div className={`embedded-image-outline artboard-embedded-outline${rotatingLayer ? ' is-rotating' : ''}`}
                    style={{
                      ...rectStyle(selectedLayer.rect), transform: `rotate(${selectedLayer.rotation ?? 0}deg)`,
                      '--embed-handle-scale': handleScale, '--embed-angle': `${selectedLayer.rotation ?? 0}deg`,
                    } as CSSProperties} aria-hidden="true">
                    {embeddedImages.handles.map((handle) => (
                      <span key={handle} className="embedded-image-handle" data-embed-handle={handle}
                        style={{ width: 9 * handleScale, height: 9 * handleScale,
                          cursor: embeddedImages.resizeCursor(handle, selectedLayer.rotation) }} />
                    ))}
                    <span className="embedded-image-rotate" data-embed-handle="rotate">
                      {rotatingLayer && <span className="embedded-image-angle">{selectedLayer.rotation ?? 0}°</span>}
                    </span>
                  </div>
                )}

                {/* Interactive Crop Overlay */}
                {tool === 'crop' && cropRect && (
                  <div className="crop-overlay-layer" onPointerDown={(e) => e.stopPropagation()}>
                    <div
                      className="crop-window"
                      style={rectStyle(cropRect)}
                      onPointerDown={(e) => startCropSession(e, 'move')}
                    >
                      <div className="crop-thirds-grid" />
                      <span className="crop-size-tag">
                        {cropRect.x2 - cropRect.x1} × {cropRect.y2 - cropRect.y1} px
                      </span>
                      {RESIZE_HANDLES.map((h) => (
                        <div
                          key={h.id}
                          className={`explode-handle handle-${h.id}`}
                          style={{ cursor: h.cursor }}
                          onPointerDown={(e) => startCropSession(e, 'resize', h.id)}
                        />
                      ))}
                    </div>
                  </div>
                )}

                {/* Live Rubber-Band Box / Mosaic Draft */}
                {draftBox && <div className="box-draft-rect" style={rectStyle(draftBox)} />}

              </div>
            </div>
          </div>

          {selectedBlock && !cropLocked && (
            <button ref={removeOutlineRef} className="button sm remove-outline" onClick={dismissSelectedBlock}
              title={shortcutLabel(t(isBlockTransformed(selectedBlock) ? "workspace.resetAndRemoveOutline" : "workspace.removeOutline"), 'delete')}>
              <CloseIcon size={14} />{t("workspace.removeOutline")}
            </button>
          )}

          {magnifierEnabled && loupe && tool !== 'explode' && createPortal(
            <div
              className="pixel-loupe"
              style={{ left: loupe.left, top: loupe.top }}
            >
              <img className="pixel-loupe-img" src={loupe.dataUrl} alt={t("workspace.pixelMagnifier")} />
              <div className="pixel-loupe-meta">
                <span>({loupe.px}, {loupe.py})</span>
                <span style={{ display: 'inline-flex', alignItems: 'center', gap: 4 }}>
                  <span className="pixel-loupe-swatch" style={{ background: loupe.hex }} />
                  {loupe.hex}
                </span>
              </div>
            </div>, document.body
          )}

          {/* Two-Tier Contextual Sub-Bars (anchored above source tool button) */}
          {!videoMode && tool === 'brush' && (
            <div
              ref={subbarRef}
              className="dock-subbar"
              role="region"
              aria-label={t("workspace.brushOptions")}
              style={subbarLeft !== null ? { left: subbarLeft, transform: 'none' } : undefined}
            >
              <div className="segmented-control">
                <button
                  className={brushMode === 'pen' ? 'selected' : ''}
                  onClick={() => setBrushMode('pen')}
                >{t("workspace.brush")}</button>
                <button
                  className={brushMode === 'highlighter' ? 'selected' : ''}
                  onClick={() => setBrushMode('highlighter')}
                >{t("workspace.highlighter")}</button>
              </div>
              <span className="dock-subbar-sep" />
              <div style={{ display: 'inline-flex', alignItems: 'center', gap: 5 }}>
                {BRUSH_COLORS.map((hex) => (
                  <button
                    key={hex}
                    type="button"
                    className={`brush-swatch-btn ${brushColor === hex ? 'active' : ''}`}
                    style={{ background: hex }}
                    aria-label={t("workspace.brushColor", { color: hex })}
                    onClick={() => setBrushColor(hex)}
                  />
                ))}
              </div>
              <span className="dock-subbar-sep" />
              <div className="segmented-control">
                {([
                  { w: 2, label: t("workspace.fine") },
                  { w: 4, label: t("workspace.medium") },
                  { w: 8, label: t("workspace.thick") },
                ] as const).map((sz) => (
                  <button
                    key={sz.w}
                    className={brushWidth === sz.w ? 'selected' : ''}
                    onClick={() => setBrushWidth(sz.w)}
                  >
                    {sz.label}
                  </button>
                ))}
              </div>
              {pageStrokes.length > 0 && (
                <>
                  <span className="dock-subbar-sep" />
                  <span>{t("workspace.strokeCount", { count: pageStrokes.length })}</span>
                  <button
                    className="button ghost sm"
                    disabled={cropLocked}
                    onClick={() => {
                      if (isCropLocked(activePage.id)) return;
                      commitPages((prev) =>
                        prev.map((p) =>
                          p.id !== activePage.id
                            ? p
                            : { ...p, brushStrokes: (p.brushStrokes ?? []).slice(0, -1) }
                        )
                      );
                    }}
                  >{t("workspace.undoLastStroke")}</button>
                  <button
                    className="button ghost sm"
                    disabled={cropLocked}
                    onClick={() => {
                      if (isCropLocked(activePage.id)) return;
                      commitPages((prev) =>
                        prev.map((p) => (p.id !== activePage.id ? p : { ...p, brushStrokes: [] }))
                      );
                      onToast(t("workspace.brushStrokesClearedFromThisPage"));
                    }}
                  >{t("workspace.clear")}</button>
                </>
              )}
              {componentButtonInToolBar}
            </div>
          )}

          {!videoMode && tool === 'mosaic' && (
            <div
              ref={subbarRef}
              className="dock-subbar"
              role="region"
              aria-label={t("workspace.mosaicOptions")}
              style={subbarLeft !== null ? { left: subbarLeft, transform: 'none' } : undefined}
            >
              <div className="segmented-control">
                <button
                  className={mosaicStyle === 'pixelate' ? 'selected' : ''}
                  disabled={cropLocked && selectedMosaicId !== null}
                  onClick={() => {
                    setMosaicStyle('pixelate');
                    if (selectedMosaicId && !isCropLocked(activePage.id)) {
                      commitPages((prev) =>
                        prev.map((p) =>
                          p.id !== activePage.id
                            ? p
                            : {
                                ...p,
                                mosaics: (p.mosaics ?? []).map((m) =>
                                  m.id === selectedMosaicId ? { ...m, style: 'pixelate' } : m
                                ),
                              }
                        )
                      );
                    }
                  }}
                >{t("workspace.pixelate")}</button>
                <button
                  className={mosaicStyle === 'blur' ? 'selected' : ''}
                  disabled={cropLocked && selectedMosaicId !== null}
                  onClick={() => {
                    setMosaicStyle('blur');
                    if (selectedMosaicId && !isCropLocked(activePage.id)) {
                      commitPages((prev) =>
                        prev.map((p) =>
                          p.id !== activePage.id
                            ? p
                            : {
                                ...p,
                                mosaics: (p.mosaics ?? []).map((m) =>
                                  m.id === selectedMosaicId ? { ...m, style: 'blur' } : m
                                ),
                              }
                        )
                      );
                    }
                  }}
                >{t("workspace.gaussianBlur")}</button>
              </div>
              <span className="dock-subbar-sep" />
              <span>{t("workspace.strength")}{mosaicStrength}</span>
              <input
                className="dock-subbar-slider"
                type="range"
                min={6}
                max={28}
                step={2}
                value={mosaicStrength}
                onChange={(e) => setMosaicStrength(Number(e.target.value))}
              />
              <span className="badge success">
                <ShieldOkIcon size={12} />{t("workspace.hiddenFromAi")}</span>
              {pageMosaics.length > 0 && (
                <>
                  <span className="dock-subbar-sep" />
                  <span>{t("workspace.regionCount", { count: pageMosaics.length })}</span>
                  {selectedMosaicId && (
                    <button
                      className="button ghost sm"
                     disabled={cropLocked}
                      onClick={() => {
                        if (isCropLocked(activePage.id)) return;
                        commitPages((prev) =>
                          prev.map((p) =>
                            p.id !== activePage.id
                              ? p
                              : {
                                  ...p,
                                  mosaics: (p.mosaics ?? []).filter((m) => m.id !== selectedMosaicId),
                                }
                          )
                        );
                        setSelectedMosaicId(null);
                      }}
                    >{t("workspace.deleteSelected")}</button>
                  )}
                  <button
                    className="button ghost sm"
                    disabled={cropLocked}
                    onClick={() => {
                      if (isCropLocked(activePage.id)) return;
                      commitPages((prev) =>
                        prev.map((p) => (p.id !== activePage.id ? p : { ...p, mosaics: [] }))
                      );
                      setSelectedMosaicId(null);
                      onToast(t("workspace.mosaicRegionsClearedFromThisPage"));
                    }}
                  >{t("workspace.clear")}</button>
                </>
              )}
              {componentButtonInToolBar}
            </div>
          )}

          {!videoMode && tool === 'crop' && cropRect && (
            <div
              ref={subbarRef}
              className="dock-subbar"
              role="region"
              aria-label={t("workspace.cropOptions")}
              style={subbarLeft !== null ? { left: subbarLeft, transform: 'none' } : undefined}
            >
              <code style={{ fontFamily: 'var(--mono)' }}>
                {cropRect.x2 - cropRect.x1} × {cropRect.y2 - cropRect.y1} px
              </code>
              <span className="dock-subbar-sep" />
              <div className="segmented-control">
                {(['free', '16:9', '4:3', '1:1'] as CropRatio[]).map((r) => (
                  <button
                    key={r}
                    className={cropRatio === r ? 'selected' : ''}
                     disabled={cropLocked}
                    onClick={() => applyCropRatioPreset(r)}
                  >
                    {r === 'free' ? t("workspace.free") : r}
                  </button>
                ))}
              </div>
              <span className="dock-subbar-sep" />
              <button
                className="button ghost sm"
                onClick={returnToCanvasTool}
              >{t("app.cancel")}</button>
              <button className="button primary sm" disabled={pendingCropPageId !== null}
                onClick={() => void confirmCrop()}>{t("workspace.applyCrop")}</button>
              {componentButtonInToolBar}
            </div>
          )}

          {!videoMode && explodeActive && tool !== 'brush' && tool !== 'mosaic' && tool !== 'crop' && (
            <div className="dock-subbar" role="region" aria-label={t("workspace.explodedViewControls")}>
              {explodeInteractive ? (
                <>
                  {!selectedBlock && <span>{t("workspace.selectOrDragAComponentResizeWith")}</span>}
                  {selectedBlock?.manual && !isBlockTransformed(selectedBlock) && <span>{t("workspace.dragToMoveSlice")}</span>}
                  {selectedBlock && isBlockTransformed(selectedBlock) && (
                    <button className="button ghost sm" disabled={cropLocked} onClick={() => resetBlockMovement(selectedBlock.id)}>
                      <ResetIcon size={12} />{t("workspace.resetComponentPosition")}
                    </button>
                  )}
                  {selectedBlock?.manual && !activePage.annotations.some((note) => note.blockId === selectedBlock.id) && (
                    <button className="button ghost sm" disabled={cropLocked}
                      onClick={() => appendAnnotation({ kind: 'region', text: '', rect: selectedBlock.dest, blockId: selectedBlock.id })}>
                      <NoteAddIcon size={14} />{t("workspace.annotateSlice")}
                    </button>
                  )}
                </>
              ) : (
                <>
                  {tool === 'box' && <span>{t("workspace.drawSliceAnywhere")}</span>}
                  {componentButton}
                </>
              )}
              {hasTransformedBlocks && (
                <>
                  {(!selectedBlock || selectedBlock.manual || isBlockTransformed(selectedBlock)) && <span className="dock-subbar-sep" />}
                  <button className="button ghost sm" disabled={cropLocked} onClick={resetAllExplodeBlocks}>
                    <ResetIcon size={12} />{t("workspace.resetAll")}</button>
                </>
              )}
            </div>
          )}

          {/* Video Timeline Strip (only shown when active page is video) */}
          {isVideoPage && videoMode && (
            <div className="video-timeline-bar">
              <button
                className="icon-button"
                aria-label={videoPlaying ? t("workspace.pause") : t("workspace.play")}
                onClick={() => setVideoPlaying((p) => !p)}
              >
                {videoPlaying ? <PauseIcon size={15} /> : <PlayIcon size={15} />}
              </button>
              <code style={{ fontSize: 11, fontFamily: 'var(--mono)' }}>
                {(videoTimeMs / 1000).toFixed(2)}s / 12.00s
              </code>
              <div className="video-scrubber">
                <input
                  type="range"
                  min={0}
                  max={12000}
                  step={40}
                  value={videoTimeMs}
                  onChange={(e) => {
                    setVideoPlaying(false);
                    setVideoTimeMs(Number(e.target.value));
                  }}
                />
              </div>
              <div className="video-markers-row">
                {initialVideoMarkers(t).map((m) => (
                  <button
                    key={m.id}
                    className={`video-marker-chip ${Math.abs(videoTimeMs - m.timestampMs) < 350 ? 'active' : ''}`}
                    onClick={() => {
                      setVideoPlaying(false);
                      setVideoTimeMs(m.timestampMs);
                      onToast(m.note);
                    }}
                  >
                    {m.label}
                  </button>
                ))}
              </div>
            </div>
          )}

          {/* Reorganized Concentric Bottom Dock by Category */}
          <div className="floating-dock" role="toolbar" aria-label={t("workspace.toolbar")}>
            {/* Group 1: Selection & Navigation */}
            <button
              className={`dock-tool icon-only ${tool === 'select' ? 'active' : ''}`}
              onClick={shortcutActions.adjust}
              aria-label={t("settings.selectAndMove")}
              {...tipProps(shortcutLabel(t("workspace.selectAndMove"), 'adjust'))}
            >
              <SelectToolIcon size={16} />
            </button>
            <button
              className={`dock-tool icon-only ${tool === 'pan' ? 'active' : ''}`}
              onClick={() => selectTool('pan')}
              aria-label={t("workspace.pan")}
              {...tipProps(t("workspace.panSpace"))}
            >
              <PanToolIcon size={16} />
            </button>

            <span className="dock-sep" />

            {/* Group 2: Image Edit & Annotations */}
            <button
              className={`dock-tool icon-only ${tool === 'smart' ? 'active' : ''}`}
              onClick={() => selectTool('smart')}
              aria-label={t("settings.smartSelect")}
              {...tipProps(shortcutLabel(t("workspace.smartSelect"), 'smart'))}
            >
              <SmartSelectIcon size={16} />
            </button>
            <button
              className={`dock-tool icon-only ${tool === 'point' ? 'active' : ''}`}
              onClick={() => selectTool('point')}
              aria-label={t("settings.pointAnnotation")}
              {...tipProps(shortcutLabel(t("workspace.pointAnnotation"), 'point'))}
            >
              <PointToolIcon size={16} />
            </button>
            <button
              className={`dock-tool icon-only ${tool === 'box' ? 'active' : ''}`}
              onClick={() => selectTool('box')}
              aria-label={t("workspace.boxAnnotation")}
              {...tipProps(shortcutLabel(t("workspace.boxAnnotationTooltip"), 'rectangle'))}
            >
              <RectToolIcon size={16} />
            </button>
            <button
              ref={brushBtnRef}
              className={`dock-tool icon-only ${tool === 'brush' ? 'active' : ''}`}
              onClick={() => tool === 'brush' ? returnToCanvasTool() : selectTool('brush')}
              aria-label={t("workspace.brush")}
              {...tipProps(t("workspace.brushAndHighlighter"))}
            >
              <BrushToolIcon size={16} />
            </button>
            <button
              className={`dock-tool explode-btn ${explodeActive ? 'active' : ''}`}
              aria-pressed={explodeActive}
              onClick={toggleExplodeMode}
              {...tipProps(shortcutLabel(t("workspace.explodedView"), 'explode'))}
            >
              <ExplodeIcon size={16} />
              <span>{t("workspace.explodedViewTooltip")}</span>
            </button>
            <button
              ref={mosaicBtnRef}
              className={`dock-tool icon-only ${tool === 'mosaic' ? 'active' : ''}`}
              onClick={() => tool === 'mosaic' ? returnToCanvasTool() : selectTool('mosaic')}
              aria-label={t("workspace.mosaic")}
              {...tipProps(t("workspace.pixelateOrBlur"))}
            >
              <MosaicToolIcon size={16} />
            </button>
            <button
              ref={cropBtnRef}
              className={`dock-tool icon-only ${tool === 'crop' ? 'active' : ''}`}
              onClick={() => tool === 'crop' ? returnToCanvasTool() : enterCropMode()}
              disabled={cropLocked && tool !== 'crop'}
              aria-label={t("workspace.crop")}
              {...tipProps(t("workspace.cropCanvas"))}
            >
              <CropToolIcon size={16} />
            </button>
            <button
              className={`dock-tool icon-only ${magnifierEnabled ? 'active' : ''}`}
              onClick={() => {
                setMagnifierEnabled((v) => !v);
                hideLoupe();
              }}
              aria-label={t("workspace.pixelMagnifier")}
              {...tipProps(t("workspace.pixelMagnifierAndColorPicker"))}
            >
              <MagnifierIcon size={16} />
            </button>
            {onCapture && (
              <button
                className="dock-tool icon-only"
                onClick={onCapture}
                aria-label={t("workspace.retakeScreenshot")}
                {...tipProps(t("workspace.retakeScreenshot"))}
              >
                <CaptureIcon size={16} />
              </button>
            )}
            {isVideoPage && (
              <button
                className={`dock-tool icon-only ${videoMode ? 'active' : ''}`}
                onClick={() => setVideoMode((v) => !v)}
                aria-label={t("workspace.videoTimeline")}
                {...tipProps(t("workspace.videoTimelineAnnotations"))}
              >
                <VideoIcon size={16} />
              </button>
            )}

            <span className="dock-sep" />

            {/* Group 3: Export, Share & Direct CTAs */}
            <button
              className="dock-tool icon-only"
              onClick={() => void handleSaveAnnotatedImage()}
              aria-label={t("workspace.saveImage")}
              {...tipProps(shortcutLabel(t("workspace.saveImagePng"), 'saveImage'))}
            >
              <SaveImageIcon size={16} />
            </button>
            <button
              className="dock-tool icon-only"
              onClick={() => void handlePinCurrentPage()}
              aria-label={t("workspace.pinImage")}
              {...tipProps(shortcutLabel(t("workspace.pinImageInAFloatingWindow"), 'pinImage'))}
            >
              <PinIcon size={16} />
            </button>
            <button
              className="dock-tool icon-only"
              onClick={onOpenFiles}
              aria-label={t("workspace.importImage")}
              {...tipProps(shortcutLabel(t("workspace.openImageOrProject"), 'open'))}
            >
              <ImportImageIcon size={16} />
            </button>

            {renderWorkspaceActions(true)}
          </div>

          {/* Instant Responsive Tooltip Overlay */}
          {dockTip && (
            <div
              className={`instant-tooltip ${dockTip.placement}`}
              style={{ left: dockTip.left, top: dockTip.top }}
              role="tooltip"
            >
              {dockTip.text}
            </div>
          )}
        </div>

        {/* Multi-Page Gallery Strip */}
        <div className="gallery-strip" role="group" aria-label={t("workspace.projectPages")} ref={galleryStripRef}>
          <span className="badge neutral">{t("workspace.projectPageCount", { count: pages.length })}</span>
          {orderedGalleryPages.map(({ page, originalIndex }) => {
            const count = page.annotations.length;
            const hasValidationError = validationIssues.some((issue) => issue.pageId === page.id) ||
              collectPreviewIssues([page], [], false).length > 0;
            const favoriteLabel = t(page.favorite ? "workspace.unfavoritePage" : "workspace.favoritePage", { name: page.name });
            const isDragging = dragSort?.pageId === page.id;
            const dropBefore = dragSort && !isDragging && dragSort.overIndex < pages.length - 1 &&
              originalIndex === (dragSort.overIndex < dragSort.fromIndex ? dragSort.overIndex : dragSort.overIndex + 1);
            const dropAfter = dragSort && !isDragging && dragSort.overIndex === pages.length - 1 &&
              originalIndex === pages.length - 1;
            return (
              <div
                className={`gallery-thumb ${isDragging ? 'is-dragging' : ''} ${dropBefore ? 'drop-before' : ''} ${dropAfter ? 'drop-after' : ''}`}
                key={page.id}
                data-page-id={page.id}
                onContextMenu={(event) => {
                  event.preventDefault();
                  setPageMenu({ pageId: page.id, x: event.clientX, y: event.clientY });
                }}
                onPointerDown={(event) => startCardDrag(event, page.id, originalIndex)}
              >
                <button
                  className={`gallery-thumb-btn ${page.id === activePage.id ? 'active' : ''}`}
                  aria-pressed={page.id === activePage.id}
                  title={page.name}
                  onClick={() => {
                    if (suppressClickRef.current) {
                      suppressClickRef.current = false;
                      return;
                    }
                    onSelectPage(page.id);
                  }}
                >
                  <span>{page.name}</span>
                  <span className={`gallery-count-pill ${hasValidationError ? 'validation-error' : ''}`}
                    title={hasValidationError ? t('validation.pageNeedsReview') : undefined}>
                    {hasValidationError ? '! ' : ''}{count}
                  </span>
                </button>
                <button
                  type="button"
                  className="gallery-remove-btn gallery-favorite-btn"
                  aria-label={favoriteLabel}
                  aria-pressed={Boolean(page.favorite)}
                  title={favoriteLabel}
                  onClick={(event) => {
                    event.stopPropagation();
                    favoriteFocusRef.current = event.currentTarget;
                    void onFavoritePage(page.id, !page.favorite);
                  }}
                >
                  <StarIcon size={13} />
                </button>
                <button
                  className="gallery-remove-btn gallery-card-remove-btn"
                  aria-label={t("workspace.removePageLabel", { name: page.name })}
                  aria-haspopup="dialog"
                  onClick={(event) => {
                    event.stopPropagation();
                    removeTriggerRef.current = event.currentTarget;
                    setRemovePageId(page.id);
                  }}
                >
                  <CloseIcon size={12} />
                </button>
              </div>
            );
          })}
          <Dialog.Root open={addPageOpen} onOpenChange={setAddPageOpen}>
            <Dialog.Trigger ref={addPageTriggerRef} className="button ghost sm">
              <PlusIcon size={14} />{t("workspace.addPage")}
            </Dialog.Trigger>
            <Dialog.Portal>
              <Dialog.Overlay className="dialog-overlay" />
              <Dialog.Content className="dialog-content gallery-dialog" aria-describedby={undefined}>
                <div className="gallery-dialog-header">
                  <Dialog.Title className="dialog-title">{t("workspace.addPage")}</Dialog.Title>
                  <Dialog.Close className="icon-button" aria-label={t("workspace.close")}>
                    <CloseIcon size={16} />
                  </Dialog.Close>
                </div>
                <div className="gallery-add-options">
                  <Dialog.Close className="gallery-add-option" onClick={onOpenFiles}>
                    <ImportImageIcon size={20} />
                    <span>
                      <strong>{t("workspace.importImage")}</strong>
                      <span>{t("workspace.addPageImportDescription")}</span>
                    </span>
                  </Dialog.Close>
                  <Dialog.Close className="gallery-add-option" onClick={onAddPageCapture}>
                    <CaptureIcon size={20} />
                    <span>
                      <strong>{t("workspace.addPageCapture")}</strong>
                      <span>{t("workspace.addPageCaptureDescription")}</span>
                    </span>
                  </Dialog.Close>
                </div>
              </Dialog.Content>
            </Dialog.Portal>
          </Dialog.Root>
        </div>

        {/* Card context menu anchored at the right-click position. */}
        <DropdownMenu.Root open={pageMenu !== null} onOpenChange={(open) => { if (!open) setPageMenu(null); }}>
          <DropdownMenu.Trigger asChild>
            <button
              className="gallery-context-trigger"
              style={{ left: pageMenu?.x ?? 0, top: pageMenu?.y ?? 0 }}
              aria-hidden="true"
              tabIndex={-1}
            />
          </DropdownMenu.Trigger>
          <DropdownMenu.Portal>
            <DropdownMenu.Content className="dropdown-menu" side="bottom" align="start" sideOffset={2}>
              {pageMenuTarget && (() => {
                const index = pages.findIndex((p) => p.id === pageMenuTarget.id);
                const menuFavoriteLabel = t(pageMenuTarget.favorite ? "workspace.unfavoritePage" : "workspace.favoritePage", { name: pageMenuTarget.name });
                return (
                  <>
                    <DropdownMenu.Item className="dropdown-item"
                      onSelect={() => void onFavoritePage(pageMenuTarget.id, !pageMenuTarget.favorite)}>
                      {menuFavoriteLabel}
                    </DropdownMenu.Item>
                    <DropdownMenu.Item className="dropdown-item" onSelect={() => {
                      setPageNameDraft(pageMenuTarget.name);
                      setRenamePageId(pageMenuTarget.id);
                    }}>{t("workspace.renamePage")}</DropdownMenu.Item>
                    <DropdownMenu.Item className="dropdown-item" disabled={index === 0}
                      onSelect={() => void onChangePage(pageMenuTarget.id, { offset: -1 })}>{t("workspace.movePageEarlier")}</DropdownMenu.Item>
                    <DropdownMenu.Item className="dropdown-item" disabled={index === pages.length - 1}
                      onSelect={() => void onChangePage(pageMenuTarget.id, { offset: 1 })}>{t("workspace.movePageLater")}</DropdownMenu.Item>
                    <DropdownMenu.Separator className="dropdown-separator" />
                    <DropdownMenu.Item className="dropdown-item" onSelect={() => setRemovePageId(pageMenuTarget.id)}>
                      {t("workspace.removePageLabel", { name: pageMenuTarget.name })}
                    </DropdownMenu.Item>
                  </>
                );
              })()}
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu.Root>
      </section>

      {/* Right Inspector */}
      {inspectorOpen && (
        <Tabs.Root
          ref={inspectorRef}
          className="inspector-column"
          value={inspectorTab}
          onValueChange={(v) => setInspectorTab(v as 'page' | 'group')}
        >
          <div className="inspector-tabs-wrap">
            <Tabs.List className="inspector-tabs-list" aria-label={t("workspace.annotationPanelView")}>
              <Tabs.Trigger className="inspector-tab-trigger" value="page">{t("workspace.pageNotes")}<span className="tab-count">{activePage.annotations.length}</span>
              </Tabs.Trigger>
              <Tabs.Trigger className="inspector-tab-trigger" value="group">{t("workspace.groupNotes")}<span className="tab-count">{groupNotes.length}</span>
              </Tabs.Trigger>
            </Tabs.List>
          </div>

          <Tabs.Content value="page" style={{ display: 'flex', flexDirection: 'column', flex: 1, minHeight: 0 }}>
            <div className="inspector-subbar">
              <span>{t("workspace.drawABoxPlaceAPointOr")}</span>
              <button
                className="button ghost sm"
                onClick={() => appendAnnotation({ kind: 'global', text: '' })}
              >
                <NoteAddIcon size={14} />{t("workspace.generalNotes")}</button>
            </div>
            <div className="inspector-list">
              {activePage.annotations.length === 0 ? (
                <div style={{ padding: '32px 16px', textAlign: 'center', color: 'var(--muted)', fontSize: 12, lineHeight: 1.7 }}>{t("workspace.thisPageHasNoAnnotationsYet")}<br />{t("workspace.useBoxAnnotationBrushMosaicOrCrop")}</div>
              ) : (
                activePage.annotations.map((note, index) => {
                  const image = selectedLayer?.id === note.embeddedImageId ? selectedLayer :
                    activePage.embeddedImages?.find((item) => item.id === note.embeddedImageId);
                  const focusNote = () => {
                    if (image) {
                      selectTool('select');
                      selectEmbedded(image.id);
                    } else setSelectedEmbed(null);
                    selectNote(note, index);
                  };
                  return (
                  <article
                    key={`${index}:${note.id}`}
                    data-validation-index={index}
                    className={`note-card ${pageIssues.has(index) ? 'validation-error' : ''} ${selectedNoteId === note.id &&
                      (selectedNoteIndex === null || selectedNoteIndex === index) ? 'selected' : ''}`}
                    onClick={focusNote}
                  >
                    <div className="note-card-head">
                      <span className={`note-num ${note.movement ? 'explode' : ''}`}>{note.number}</span>
                      <span className="badge neutral">
                        {image ? t("workspace.embeddedImageNote") : note.movement
                          ? t("workspace.offset", { xSign: note.movement.dx >= 0 ? '+' : '', x: note.movement.dx, ySign: note.movement.dy >= 0 ? '+' : '', y: note.movement.dy })
                          : note.kind === 'point'
                            ? t("workspace.point")
                            : note.kind === 'global'
                              ? t("workspace.pageWideNote")
                              : t("workspace.selectedRegion")}
                      </span>
                      <div className="note-card-actions">
                        {note.movement && note.blockId && (
                          <button
                            className="icon-button"
                            title={t("workspace.resetComponentPosition")}
                            disabled={cropLocked}
                            onClick={(e) => {
                              e.stopPropagation();
                              resetBlockMovement(note.blockId!);
                            }}
                          >
                            <ResetIcon size={14} />
                          </button>
                        )}
                        <button
                          className="icon-button"
                          title={t("workspace.deleteAnnotation")}
                          disabled={cropLocked && Boolean(note.embeddedImageId || note.blockId || note.movement || note.parent?.confirmed)}
                          onClick={(e) => {
                            e.stopPropagation();
                            deleteNote(note);
                          }}
                        >
                          <DeleteIcon size={14} />
                        </button>
                      </div>
                    </div>
                    {image && (
                      <div className="embedded-note-summary">
                        <img src={image.dataUrl} alt="" />
                        <div>
                          <strong title={image.name}>{image.name}</strong>
                          <span>{Math.round(image.rect.x2 - image.rect.x1)} × {Math.round(image.rect.y2 - image.rect.y1)} px
                            {image.rotation ? ` · ${image.rotation}°` : ''}</span>
                        </div>
                      </div>
                    )}

                    {editingNoteId === note.id && (editingNoteIndex === null || editingNoteIndex === index) ? (
                      <textarea
                        autoFocus
                        className="note-textarea"
                        placeholder={notePlaceholder(note)}
                        aria-invalid={pageIssues.has(index)}
                        value={note.text}
                        onChange={(e) => updateNoteText(note, e.target.value)}
                        onBlur={() => closeNoteEditor(note)}
                        onKeyDown={(e) => {
                          if (e.key !== 'Escape') return;
                          e.stopPropagation();
                          closeNoteEditor(note, true);
                        }}
                      />
                    ) : (
                      <button
                        className={`note-body-btn ${!note.text ? 'note-body-placeholder' : ''}`}
                        onClick={(e) => {
                          e.stopPropagation();
                          focusNote();
                          setEditingNoteId(note.id);
                          setEditingNoteIndex(index);
                        }}
                      >
                        {note.text || notePlaceholder(note)}
                      </button>
                    )}

                    {pageIssues.has(index) && <p className="validation-note-message">{validationMessage(t, pageIssues.get(index)!)}</p>}
                    {parentControls(note)}
                    {!image && (note.rect || note.point) && (
                      <div className="note-meta-foot">
                        <span>
                          {note.rect
                            ? `(${note.rect.x1},${note.rect.y1})→(${note.rect.x2},${note.rect.y2})`
                            : note.point
                              ? `(${note.point.x},${note.point.y})`
                              : ''}
                        </span>
                      </div>
                    )}
                  </article>
                  );
                })
              )}
            </div>
          </Tabs.Content>

          <Tabs.Content value="group" style={{ display: 'flex', flexDirection: 'column', flex: 1, minHeight: 0 }}>
            <div className="inspector-subbar">
              <span>{t("workspace.feedbackThatAppliesAcrossPages")}</span>
              <button className="button ghost sm" onClick={addGlobalGroupNote}>
                <PlusIcon size={14} />{t("workspace.addGroupNote")}</button>
            </div>
            <div className="inspector-list">
              {groupNotes.map((g, index) => (
                <article key={`${index}:${g.id}`} data-validation-index={index}
                  className={`note-card ${groupIssues.has(index) ? 'validation-error' : ''} ${editingNoteId === g.id &&
                    (editingNoteIndex === null || editingNoteIndex === index) ? 'selected' : ''}`}>
                  <div className="note-card-head">
                    <span className="note-num">{g.number}</span>
                    <span className="badge accent">{t("workspace.groupGuidelines")}</span>
                    <div className="note-card-actions">
                      <button
                        className="icon-button"
                        title={t("workspace.deleteGroupNote")}
                        onClick={() => onUpdateGroupNotes((prev) => prev.filter((item) => item !== g))}
                      >
                        <DeleteIcon size={14} />
                      </button>
                    </div>
                  </div>
                  {editingNoteId === g.id && (editingNoteIndex === null || editingNoteIndex === index) ? (
                    <textarea
                      autoFocus
                      className="note-textarea"
                      placeholder={t("workspace.enterFeedbackThatAppliesAcrossPages")}
                      aria-invalid={groupIssues.has(index)}
                      value={g.text}
                      onChange={(e) => {
                        const val = e.target.value;
                        onUpdateGroupNotes((prev) =>
                          prev.map((item) => (item === g ? { ...item, text: val } : item))
                        );
                      }}
                      onBlur={() => setEditingNoteId(null)}
                    />
                  ) : (
                    <button
                      className={`note-body-btn ${!g.text ? 'note-body-placeholder' : ''}`}
                      onClick={() => { setEditingNoteId(g.id); setEditingNoteIndex(index); }}
                    >
                      {g.text || t("workspace.clickToEnterGroupDesignOrLayout")}
                    </button>
                  )}
                  {groupIssues.has(index) && <p className="validation-note-message">{validationMessage(t, groupIssues.get(index)!)}</p>}
                </article>
              ))}
            </div>
          </Tabs.Content>

          <div className="inspector-footer">
            {renderWorkspaceActions(false)}
          </div>
        </Tabs.Root>
      )}

      <Dialog.Root open={renamePageId !== null} onOpenChange={(open) => {
        if (!open) setRenamePageId(null);
      }}>
        <Dialog.Portal>
          <Dialog.Overlay className="dialog-overlay" />
          <Dialog.Content className="dialog-content gallery-dialog" aria-describedby={undefined}>
            <Dialog.Title className="dialog-title">{t("workspace.renamePage")}</Dialog.Title>
            <form onSubmit={(event) => {
              event.preventDefault();
              const name = pageNameDraft.trim();
              if (!renamePageId || !name) return;
              void onChangePage(renamePageId, { name });
              setRenamePageId(null);
            }}>
              <input className="note-textarea" value={pageNameDraft} maxLength={200}
                aria-label={t("workspace.renamePage")} onChange={(event) => setPageNameDraft(event.target.value)} />
              <button className="button primary" disabled={!pageNameDraft.trim()}>{t("workspace.savePageName")}</button>
            </form>
          </Dialog.Content>
        </Dialog.Portal>
      </Dialog.Root>
      <Dialog.Root open={Boolean(removePageTarget)} onOpenChange={(open) => {
        if (!open && !removingPage) setRemovePageId(null);
      }}>
        <Dialog.Portal>
          <Dialog.Overlay className="dialog-overlay" />
          <Dialog.Content
            className="dialog-content gallery-dialog"
            onOpenAutoFocus={(event) => {
              event.preventDefault();
              removeCancelRef.current?.focus();
            }}
            onCloseAutoFocus={(event) => {
              event.preventDefault();
              const trigger = removeTriggerRef.current;
              if (trigger?.isConnected) trigger.focus();
              else addPageTriggerRef.current?.focus();
            }}
          >
            <Dialog.Title className="dialog-title">{t("workspace.removePageTitle")}</Dialog.Title>
            <Dialog.Description className="dialog-desc gallery-remove-description">
              {removePageTarget && t("workspace.removePageDescription", { name: removePageTarget.name })}
              {removePageTarget && removePageTarget.annotations.length > 0 && (
                <span>{t("workspace.removePageAnnotationCount", { count: removePageTarget.annotations.length })}</span>
              )}
            </Dialog.Description>
            <div className="gallery-dialog-actions">
              <Dialog.Close ref={removeCancelRef} className="button secondary" disabled={removingPage}>
                {t("app.cancel")}
              </Dialog.Close>
              <button className="button gallery-confirm-remove" disabled={removingPage} onClick={() => void confirmRemovePage()}>
                {t("workspace.confirmRemovePage")}
              </button>
            </div>
          </Dialog.Content>
        </Dialog.Portal>
      </Dialog.Root>

      <Dialog.Root open={jsonOpen} onOpenChange={setJsonOpen}>
        <Dialog.Portal>
          <Dialog.Overlay className="dialog-overlay" />
          <Dialog.Content className="dialog-content" onEscapeKeyDown={(event) => event.preventDefault()}>
            <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', marginBottom: 8 }}>
              <Dialog.Title className="dialog-title">{t("workspace.liveFeedbackJson")}</Dialog.Title>
              <Dialog.Close className="icon-button" aria-label={t("workspace.close")}>
                <CloseIcon size={16} />
              </Dialog.Close>
            </div>
            <Dialog.Description className="dialog-desc">{t("workspace.exportsPagesWithAnnotationsOrLayoutAdjustments")}</Dialog.Description>
            <pre className="json-preview-pre">{previewJson}</pre>
            <div style={{ display: 'flex', justifyContent: 'flex-end', gap: 8, marginTop: 14 }}>
              <button className="button secondary" onClick={downloadJson}>
                <ExportFileIcon size={14} />{t("workspace.exportJson")}</button>
              <button className="button primary" onClick={copyJson}>
                <CopyTextIcon size={14} />{t("workspace.copyJson")}</button>
            </div>
          </Dialog.Content>
        </Dialog.Portal>
      </Dialog.Root>
    </div>
  );
}
