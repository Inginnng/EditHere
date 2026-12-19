import { desktopRpc, DesktopRpcError } from '../bridge/desktopBridge';
import type { Translate } from '../i18n';
import { detectImageRegions } from './regionDetector';

const MAX_IMAGE_BYTES = 48 * 1024 * 1024;
const VIDEO_PATH = /\.(?:mp4|mov|m4v|webm|mkv|avi|wmv|mpg|mpeg|ogv|ts|mts|m2ts)$/i;

export function isVideoPath(path: string) {
  return VIDEO_PATH.test(path);
}

export function isVideoFile(file: File) {
  return file.type.startsWith('video/') || isVideoPath(file.name);
}

function checkSize(file: Blob, t: Translate) {
  if (file.size > MAX_IMAGE_BYTES)
    throw new DesktopRpcError(t('app.imageFileTooLarge'), 'image_file_too_large');
}

function checkDimensions(image: HTMLImageElement, t: Translate) {
  const { naturalWidth: width, naturalHeight: height } = image;
  if (width <= 0 || height <= 0) throw new Error(t('app.couldNotOpenTheFile'));
  if (width > 32767 || height > 32767 || width * height > 32000000)
    throw new DesktopRpcError(t('app.imageDimensionsExceeded'), 'image_dimensions_exceeded');
  return { width, height };
}

export async function readPreviewImage(file: File, t: Translate) {
  checkSize(file, t);
  const image = new Image();
  const imageUrl = URL.createObjectURL(file);
  try {
    image.src = imageUrl;
    await image.decode();
    const { width, height } = checkDimensions(image, t);
    return { imageUrl, width, height, blocks: detectImageRegions(image, width, height) };
  } catch (error) {
    URL.revokeObjectURL(imageUrl);
    if (error instanceof DesktopRpcError) throw error;
    throw new Error(t('app.couldNotOpenTheFile'));
  }
}

function readBase64(image: Blob, t: Translate) {
  return new Promise<string>((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(String(reader.result).split(',')[1]);
    reader.onerror = reader.onabort = () => reject(reader.error ?? new Error(t('app.couldNotOpenTheFile')));
    reader.readAsDataURL(image);
  });
}

function decodeRejected(error: unknown) {
  return error instanceof DesktopRpcError &&
    (error.code === 'image_unsupported_format' || error.code === 'image_unreadable');
}

async function fallbackPng(file: File, t: Translate, current: () => boolean) {
  const image = new Image();
  const url = URL.createObjectURL(file);
  let canvas: HTMLCanvasElement | undefined;
  try {
    image.src = url;
    await image.decode();
    if (!current()) return;
    const { width, height } = checkDimensions(image, t);
    const target = canvas = document.createElement('canvas');
    target.width = width;
    target.height = height;
    const context = target.getContext('2d');
    if (!context) return;
    context.drawImage(image, 0, 0);
    const png = await new Promise<Blob | null>((resolve) => target.toBlob(resolve, 'image/png'));
    if (!png?.size || png.type !== 'image/png') return;
    checkSize(png, t);
    return png;
  } catch (error) {
    if (error instanceof DesktopRpcError) throw error;
    return;
  } finally {
    image.removeAttribute('src');
    URL.revokeObjectURL(url);
    if (canvas) canvas.width = canvas.height = 0;
  }
}

async function importImage(file: File, generation: number, current: () => boolean, t: Translate) {
  const send = async (image: Blob, name: string) => {
    const base64 = await readBase64(image, t);
    if (!current()) return;
    const reply = await desktopRpc<{ generation?: number }>('image.import', { generation, name, base64 });
    return reply?.generation ?? generation;
  };
  checkSize(file, t);
  try {
    return await send(file, file.name);
  } catch (error) {
    // A lost reply can still mean a successful import. Only retry a confirmed decode failure.
    if (!current() || !decodeRejected(error)) throw error;
    const png = await fallbackPng(file, t, current);
    if (!png || !current()) throw error;
    return send(png, (file.name.replace(/\.[^.]*$/, '') || 'Screenshot') + '.png');
  }
}

export async function importDesktopImages(files: File[], getGeneration: () => number, t: Translate,
    onImported: () => void, reportError?: (message: string) => void) {
  let generation = getGeneration();
  const current = () => generation === getGeneration();
  let firstError: string | undefined;
  let canPasteNative = files.length > 0;
  for (const file of files) {
    try {
      const confirmed = await importImage(file, generation, current, t);
      // Opening the first page in an empty window creates a workspace. Only
      // the acknowledgement of our own import can transfer the rest of the batch.
      if (confirmed === undefined || confirmed !== getGeneration()) return;
      generation = confirmed;
      canPasteNative = false;
      onImported();
    } catch (error) {
      if (!current()) return;
      const message = error instanceof Error ? error.message : t('app.couldNotOpenTheFile');
      firstError ??= message;
      canPasteNative &&= decodeRejected(error);
      reportError?.(message);
    }
  }
  return { generation, firstError, canPasteNative };
}
