import type { EmbeddedImage, PixelPoint, PixelRect } from '../frontend/src/bridge/types';

type Bounds = { width: number; height: number };
type Handle = 'nw' | 'n' | 'ne' | 'e' | 'se' | 's' | 'sw' | 'w';
export type EmbedErrorCode = 'file_too_large' | 'unsupported_format' | 'too_many_images' | 'budget_exceeded' | 'decode_failed';
type DropZone = { area: HTMLElement; canvas: HTMLElement; bounds?: DOMRect };

declare const embeddedImages: {
  handles: Handle[];
  placements(images: Array<Pick<EmbeddedImage, 'naturalWidth' | 'naturalHeight'>>, point: PixelPoint, bounds: Bounds): PixelRect[];
  contains(image: EmbeddedImage, point: PixelPoint): boolean;
  move(rect: PixelRect, dx: number, dy: number, bounds: Bounds): PixelRect;
  resize(image: EmbeddedImage, handle: Handle, dx: number, dy: number, bounds: Bounds, preserveRatio: boolean): PixelRect;
  resizeCursor(handle: Handle, angle?: number): string;
  normalizeRotation(angle?: number): number;
  dragRotation(image: EmbeddedImage, start: PixelPoint, current: PixelPoint, snap: boolean): number | undefined;
  cropImage(image: EmbeddedImage, crop: PixelRect): EmbeddedImage[];
  sourceRect(image: EmbeddedImage): PixelRect;
  annotationRect(image: EmbeddedImage, bounds: Bounds): PixelRect;
  annotationAnchor(image: EmbeddedImage, bounds: Bounds): PixelPoint;
  visiblePlacement(image: EmbeddedImage, bounds: Bounds): boolean;
  draw(ctx: CanvasRenderingContext2D, image: EmbeddedImage, bitmap: CanvasImageSource): void;
  looksLikeImage(file: File): boolean;
  readFiles(files: File[], existing?: EmbeddedImage[], originalLength?: number): Promise<Omit<EmbeddedImage, 'rect'>[]>;
  bitmap(image: EmbeddedImage): Promise<HTMLImageElement | ImageBitmap>;
  checkBudget(images: EmbeddedImage[], originalLength?: number): void;
  feedback(image: EmbeddedImage, bounds: Bounds): Omit<EmbeddedImage, 'id' | 'rect' | 'mimeType' | 'dataUrl' | 'sourceRect'> & { relativeRect: PixelRect };
  watchDrop<T extends DropZone>(options: {
    zone(): T | null;
    labels(): { embed: string; page: string };
    onEmbed(files: File[], event: DragEvent, target: T): void;
    onOpen(files: File[]): void;
    emptyOverlay?: HTMLElement;
  }): () => void;
};
export default embeddedImages;
