import type { EmbeddedImage, PixelPoint, PixelRect } from '../frontend/src/bridge/types';

type Bounds = { width: number; height: number };
type Handle = 'nw' | 'n' | 'ne' | 'e' | 'se' | 's' | 'sw' | 'w';
type DropZone = { area: HTMLElement; canvas: HTMLElement; bounds?: DOMRect };

declare const embeddedImages: {
  handles: Handle[];
  placements(images: Array<Pick<EmbeddedImage, 'naturalWidth' | 'naturalHeight'>>, point: PixelPoint, bounds: Bounds): PixelRect[];
  contains(rect: PixelRect, point: PixelPoint): boolean;
  move(rect: PixelRect, dx: number, dy: number, bounds: Bounds): PixelRect;
  resize(image: EmbeddedImage, handle: Handle, dx: number, dy: number, bounds: Bounds, preserveRatio: boolean): PixelRect;
  cropImage(image: EmbeddedImage, crop: PixelRect): EmbeddedImage[];
  sourceRect(image: EmbeddedImage): PixelRect;
  draw(ctx: CanvasRenderingContext2D, image: EmbeddedImage, bitmap: CanvasImageSource): void;
  looksLikeImage(file: File): boolean;
  readFiles(files: File[], existing?: EmbeddedImage[]): Promise<Omit<EmbeddedImage, 'rect'>[]>;
  bitmap(image: EmbeddedImage): Promise<HTMLImageElement>;
  checkBudget(images: EmbeddedImage[]): void;
  feedback(images: EmbeddedImage[], bounds: Bounds): Array<Omit<EmbeddedImage, 'mimeType' | 'dataUrl' | 'sourceRect'> & { relativeRect: PixelRect }>;
  watchDrop<T extends DropZone>(options: {
    zone(): T | null;
    labels(): { embed: string; page: string };
    onEmbed(files: File[], event: DragEvent, target: T): void;
    onOpen(files: File[]): void;
    emptyOverlay?: HTMLElement;
  }): () => void;
};
export default embeddedImages;
