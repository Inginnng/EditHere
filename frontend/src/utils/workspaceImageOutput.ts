import { desktopRpc, isDesktopWebView } from '../bridge/desktopBridge';
import type { GalleryPage } from '../bridge/types';
import type { Translate } from '../i18n';
import { attachRedactedPagesToPayload, composePageToPng, loadBitmapForPage } from './canvasCompose';

export type ImageOutput = 'copy' | 'copyWithNotes' | 'save' | 'pin';

interface ImageSnapshot {
  page: GalleryPage;
  generation: number;
  bitmap: HTMLImageElement | null;
  media: HTMLElement | null;
  hideAnnotations: boolean;
  isCurrent: () => boolean;
}

// Check again after every asynchronous render, before touching the clipboard, disk or pin window.
export async function outputImage(kind: ImageOutput, snapshot: ImageSnapshot, t: Translate): Promise<string | undefined> {
  const { page, generation, bitmap, media, hideAnnotations, isCurrent } = snapshot;
  const identity = { generation, pageId: page.id };
  const desktop = isDesktopWebView();
  if (kind === 'pin' && !desktop) return t('workspace.pinningImagesIsAvailableInTheWindows');
  try {
    if (kind === 'copyWithNotes' && desktop) {
      const { pages } = await attachRedactedPagesToPayload([page], [], t, media);
      if (!isCurrent()) return;
      await desktopRpc('clipboard.copyImage', { ...identity, page: pages[0] });
      return t('workspace.annotatedImageCopied');
    }

    const source = bitmap ?? await loadBitmapForPage(page, media);
    if (!isCurrent()) return;
    const rendered = source && await composePageToPng(page, source, kind === 'copyWithNotes' || !hideAnnotations)
      .catch(() => null);
    if (!isCurrent()) return;
    if (!rendered?.pngBase64) return kind === 'save'
      ? t('workspace.noImageToSave') : t('workspace.thisCanvasImageCouldnTBeEncoded');

    const defaultName = `${page.name || 'edithere'}-annotated.png`;
    if (desktop) {
      const params = { ...identity, pngBase64: rendered.pngBase64 };
      if (kind === 'save') {
        const result = await desktopRpc<{ saved?: boolean }>('file.saveImage', { ...params, defaultName }, 0);
        return result.saved ? t('workspace.annotatedPngSaved') : undefined;
      }
      if (kind === 'pin') {
        await desktopRpc('pin.page', params);
        return t('workspace.imagePinnedInAFloatingWindow');
      }
      await desktopRpc('clipboard.copyImage', params);
      return t('workspace.annotatedImageCopied');
    }

    if (kind !== 'save') {
      try {
        const blob = await (await fetch(rendered.dataUrl)).blob();
        if (!isCurrent()) return;
        await navigator.clipboard.write([new ClipboardItem({ 'image/png': blob })]);
        return t('workspace.compositedImageCopiedToTheClipboard');
      } catch {
        // Fall back to a download only if the original page is still current.
        if (!isCurrent()) return;
      }
    }
    const link = document.createElement('a');
    link.href = rendered.dataUrl;
    link.download = defaultName;
    link.click();
    return kind === 'save' ? t('workspace.compositedPngExported') : t('workspace.compositedPngDownloaded');
  } catch (error) {
    if (error instanceof Error) return error.message;
    if (kind === 'save') return t('workspace.couldNotSaveTheImage');
    if (kind === 'pin') return t('workspace.couldNotPinThisPage');
    return t('workspace.couldNotCopyTheImage');
  }
}
