type Language = 'zh-CN' | 'zh-TW' | 'en';
type Input = { naturalWidth: number; naturalHeight: number };
type LayoutOptions = {
  direction?: 'horizontal' | 'vertical' | 'grid';
  gap?: number;
  alignment?: 'start' | 'center' | 'match';
};
type Rect = { x: number; y: number; width: number; height: number };

declare const imageCombine: {
  layout(images: Input[], options?: LayoutOptions): (Pick<Rect, 'width' | 'height'> & { rects: Rect[]; scale: number }) | null;
  isOpen(): boolean;
  open(options: {
    language: Language;
    initial?: (() => Promise<File>)[];
    readClipboard?: () => Promise<File[]>;
    onCreate: (file: File) => Promise<void>;
  }): void;
  copy: Record<Language, { title: string; pages: string; workspaceChanged: string }>;
};
export default imageCombine;
