// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { fileIo } from '@kit.CoreFileKit';
import { image } from '@kit.ImageKit';
import { photoAccessHelper } from '@kit.MediaLibraryKit';
import { util } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import { CopilotImageAttachment, MAX_COPILOT_IMAGES_PER_MESSAGE } from 'core_model';

const LOG_TAG: string = 'AiImageAttachment';

export const MAX_IMAGES_PER_MESSAGE: number = MAX_COPILOT_IMAGES_PER_MESSAGE;
export const MAX_RAW_IMAGE_BYTES: number = 10 * 1024 * 1024;
export const MAX_IMAGE_DIMENSION: number = 2048;
export const MAX_ENCODED_IMAGE_BYTES: number = 4 * 1024 * 1024;

const JPEG_QUALITY_STEPS: Array<number> = [85, 75, 60, 45];
const FILE_READ_CHUNK_BYTES: number = 64 * 1024;

export interface ImagePickProcessResult {
  images: Array<CopilotImageAttachment>;
  skippedOversizeCount: number;
  failedCount: number;
}

interface ProcessedImageOutcome {
  attachment: CopilotImageAttachment | null;
  oversize: boolean;
}

let nextAttachmentSeq: number = 0;

function readBoundedUriBytes(uri: string): Uint8Array | 'oversize' | null {
  let fileHandle: fileIo.File | null = null;
  try {
    fileHandle = fileIo.openSync(uri, fileIo.OpenMode.READ_ONLY);
    let declaredSize: number = 0;
    try {
      const statInfo: fileIo.Stat = fileIo.statSync(fileHandle.fd);
      declaredSize = statInfo.size;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'readBoundedUriBytes.stat', CohavoraLogger.formatSafeError(err as Object));
      declaredSize = 0;
    }
    if (declaredSize > MAX_RAW_IMAGE_BYTES) {
      return 'oversize';
    }

    const chunks: Array<Uint8Array> = [];
    let totalBytes: number = 0;
    const chunkBuf: ArrayBuffer = new ArrayBuffer(FILE_READ_CHUNK_BYTES);
    while (true) {
      const readLen: number = fileIo.readSync(fileHandle.fd, chunkBuf);
      if (readLen <= 0) {
        break;
      }
      totalBytes += readLen;
      if (totalBytes > MAX_RAW_IMAGE_BYTES) {
        return 'oversize';
      }
      chunks.push(new Uint8Array(chunkBuf.slice(0, readLen)));
    }
    if (totalBytes <= 0) {
      return null;
    }

    const merged: Uint8Array = new Uint8Array(totalBytes);
    let offset: number = 0;
    for (let i: number = 0; i < chunks.length; i++) {
      const chunk: Uint8Array = chunks[i];
      merged.set(chunk, offset);
      offset += chunk.length;
    }
    return merged;
  } catch (err) {
    CohavoraLogger.warn(LOG_TAG, 'readBoundedUriBytes', err as Object);
    return null;
  } finally {
    if (fileHandle !== null) {
      try {
        fileIo.closeSync(fileHandle.fd);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'readBoundedUriBytes.close', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }
}

function normalizeOrientationTag(raw: string): string {
  return raw.trim().toLowerCase().replace(/_/g, '-');
}

function applyExifOrientation(pixelMap: image.PixelMap, rawOrientation: string): void {
  const tag: string = normalizeOrientationTag(rawOrientation);
  if (tag === '' || tag === '1' || tag === 'top-left' || tag === 'topleft') {
    return;
  }
  if (tag === '2' || tag === 'top-right' || tag === 'topright') {
    pixelMap.flipSync(true, false);
    return;
  }
  if (tag === '3' || tag === 'bottom-right' || tag === 'bottomright') {
    pixelMap.rotateSync(180);
    return;
  }
  if (tag === '4' || tag === 'bottom-left' || tag === 'bottomleft') {
    pixelMap.flipSync(false, true);
    return;
  }
  if (tag === '5' || tag === 'left-top' || tag === 'lefttop') {
    pixelMap.rotateSync(90);
    pixelMap.flipSync(true, false);
    return;
  }
  if (tag === '6' || tag === 'right-top' || tag === 'righttop') {
    pixelMap.rotateSync(90);
    return;
  }
  if (tag === '7' || tag === 'right-bottom' || tag === 'rightbottom') {
    pixelMap.rotateSync(270);
    pixelMap.flipSync(true, false);
    return;
  }
  if (tag === '8' || tag === 'left-bottom' || tag === 'leftbottom') {
    pixelMap.rotateSync(270);
  }
}

function compositeTransparentRgbaOverWhite(pixelMap: image.PixelMap, info: image.ImageInfo): void {
  if (info.alphaType === image.AlphaType.OPAQUE) {
    return;
  }
  const width: number = info.size.width;
  const height: number = info.size.height;
  if (width <= 0 || height <= 0) {
    return;
  }
  const totalBytes: number = pixelMap.getPixelBytesNumber();
  const rowStride: number = pixelMap.getBytesNumberPerRow();
  if (totalBytes <= 0 || rowStride < width * 4 || totalBytes < rowStride * height) {
    return;
  }

  const pixelBuffer: ArrayBuffer = new ArrayBuffer(totalBytes);
  pixelMap.readPixelsToBufferSync(pixelBuffer);
  const bytes: Uint8Array = new Uint8Array(pixelBuffer);
  const isPremultiplied: boolean = info.alphaType === image.AlphaType.PREMUL;
  let hasAlphaChange: boolean = false;

  for (let y: number = 0; y < height; y++) {
    const rowStart: number = y * rowStride;
    for (let x: number = 0; x < width; x++) {
      const idx: number = rowStart + x * 4;
      const a: number = bytes[idx + 3];
      if (a === 255) {
        continue;
      }
      hasAlphaChange = true;
      const bg: number = 255 - a;
      if (isPremultiplied) {
        bytes[idx] = Math.min(255, bytes[idx] + bg);
        bytes[idx + 1] = Math.min(255, bytes[idx + 1] + bg);
        bytes[idx + 2] = Math.min(255, bytes[idx + 2] + bg);
      } else {
        bytes[idx] = Math.min(255, Math.round((bytes[idx] * a + 255 * bg) / 255));
        bytes[idx + 1] = Math.min(255, Math.round((bytes[idx + 1] * a + 255 * bg) / 255));
        bytes[idx + 2] = Math.min(255, Math.round((bytes[idx + 2] * a + 255 * bg) / 255));
      }
      bytes[idx + 3] = 255;
    }
  }

  if (hasAlphaChange) {
    pixelMap.writeBufferToPixelsSync(pixelBuffer);
  }
}

function buildDisplayJpegFileName(uri: string, indexHint: number): string {
  const cleanUri: string = uri.split('?')[0].split('#')[0];
  const slashIdx: number = cleanUri.lastIndexOf('/');
  let rawName: string = slashIdx >= 0 ? cleanUri.substring(slashIdx + 1) : cleanUri;
  try {
    rawName = decodeURIComponent(rawName);
  } catch (err) {
    CohavoraLogger.debug(LOG_TAG, 'buildDisplayJpegFileName.decode', CohavoraLogger.formatSafeError(err as Object));
  }
  rawName = rawName.replace(/[\\/:*?"<>|]/g, '_').trim();
  if (rawName.length === 0) {
    return `image_${indexHint + 1}.jpg`;
  }
  const dotIdx: number = rawName.lastIndexOf('.');
  const stem: string = dotIdx > 0 ? rawName.substring(0, dotIdx) : rawName;
  const safeStem: string = stem.length > 0 ? stem : `image_${indexHint + 1}`;
  return `${safeStem}.jpg`;
}

async function processImageUriInternal(uri: string, indexHint: number): Promise<ProcessedImageOutcome> {
  if (uri.trim().length === 0) {
    return { attachment: null, oversize: false };
  }
  const rawResult: Uint8Array | 'oversize' | null = readBoundedUriBytes(uri);
  if (rawResult === 'oversize') {
    return { attachment: null, oversize: true };
  }
  if (rawResult === null) {
    return { attachment: null, oversize: false };
  }
  const originalSizeBytes: number = rawResult.length;
  const rawArrayBuffer: ArrayBuffer = rawResult.buffer.slice(
    rawResult.byteOffset,
    rawResult.byteOffset + rawResult.byteLength
  );

  let imageSource: image.ImageSource | null = null;
  let pixelMap: image.PixelMap | null = null;
  let imagePacker: image.ImagePacker | null = null;

  try {
    const createdSource: image.ImageSource | undefined = image.createImageSource(rawArrayBuffer);
    if (createdSource === undefined) {
      return { attachment: null, oversize: false };
    }
    imageSource = createdSource;

    const srcInfo: image.ImageInfo = imageSource.getImageInfoSync();
    const srcWidth: number = srcInfo.size.width;
    const srcHeight: number = srcInfo.size.height;
    if (srcWidth <= 0 || srcHeight <= 0) {
      return { attachment: null, oversize: false };
    }

    let orientation: string = '1';
    try {
      orientation = await imageSource.getImageProperty(image.PropertyKey.ORIENTATION, {
        index: 0,
        defaultValue: '1'
      });
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'processImageUri.orientation', CohavoraLogger.formatSafeError(err as Object));
      orientation = '1';
    }

    const decodeOptions: image.DecodingOptions = {
      editable: true,
      desiredPixelFormat: image.PixelMapFormat.RGBA_8888
    };
    const maxEdge: number = Math.max(srcWidth, srcHeight);
    if (maxEdge > MAX_IMAGE_DIMENSION) {
      const scale: number = MAX_IMAGE_DIMENSION / maxEdge;
      decodeOptions.desiredSize = {
        width: Math.max(1, Math.round(srcWidth * scale)),
        height: Math.max(1, Math.round(srcHeight * scale))
      };
    }

    pixelMap = await imageSource.createPixelMap(decodeOptions);
    applyExifOrientation(pixelMap, orientation);

    const finalInfo: image.ImageInfo = pixelMap.getImageInfoSync();
    if (finalInfo.size.width <= 0 || finalInfo.size.height <= 0) {
      return { attachment: null, oversize: false };
    }
    compositeTransparentRgbaOverWhite(pixelMap, finalInfo);

    imagePacker = image.createImagePacker();
    let encodedJpeg: ArrayBuffer | null = null;
    for (let i: number = 0; i < JPEG_QUALITY_STEPS.length; i++) {
      const quality: number = JPEG_QUALITY_STEPS[i];
      const packOpts: image.PackingOption = {
        format: 'image/jpeg',
        quality: quality,
        needsPackProperties: false
      };
      const packed: ArrayBuffer = await imagePacker.packToData(pixelMap, packOpts);
      if (packed.byteLength > 0 && packed.byteLength <= MAX_ENCODED_IMAGE_BYTES) {
        encodedJpeg = packed;
        break;
      }
    }

    if (encodedJpeg === null) {
      return { attachment: null, oversize: true };
    }

    const base64Helper: util.Base64Helper = new util.Base64Helper();
    const base64Data: string = base64Helper.encodeToStringSync(new Uint8Array(encodedJpeg));
    nextAttachmentSeq += 1;

    const attachment: CopilotImageAttachment = {
      id: `img_${Date.now()}_${indexHint}_${nextAttachmentSeq}`,
      fileName: buildDisplayJpegFileName(uri, indexHint),
      mimeType: 'image/jpeg',
      base64Data: base64Data,
      width: finalInfo.size.width,
      height: finalInfo.size.height,
      originalSizeBytes: originalSizeBytes
    };
    return { attachment: attachment, oversize: false };
  } catch (err) {
    CohavoraLogger.warn(LOG_TAG, 'processImageUri', err as Object);
    return { attachment: null, oversize: false };
  } finally {
    if (imagePacker !== null) {
      try {
        await imagePacker.release();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'processImageUri.releasePacker', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (pixelMap !== null) {
      try {
        await pixelMap.release();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'processImageUri.releasePixelMap', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (imageSource !== null) {
      try {
        await imageSource.release();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'processImageUri.releaseSource', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }
}

export async function processImageUri(
  uri: string,
  indexHint: number = 0
): Promise<CopilotImageAttachment | null> {
  const outcome: ProcessedImageOutcome = await processImageUriInternal(uri, indexHint);
  return outcome.attachment;
}

export async function pickAndProcessImages(remainingSlots: number): Promise<ImagePickProcessResult> {
  const clampedSlots: number = Math.min(
    Math.max(0, Math.floor(remainingSlots)),
    MAX_IMAGES_PER_MESSAGE
  );
  if (clampedSlots <= 0) {
    return {
      images: [],
      skippedOversizeCount: 0,
      failedCount: 0
    };
  }

  let selectedUris: Array<string> = [];
  try {
    const picker: photoAccessHelper.PhotoViewPicker = new photoAccessHelper.PhotoViewPicker();
    const selectOptions: photoAccessHelper.PhotoSelectOptions = new photoAccessHelper.PhotoSelectOptions();
    selectOptions.MIMEType = photoAccessHelper.PhotoViewMIMETypes.IMAGE_TYPE;
    selectOptions.maxSelectNumber = clampedSlots;
    const pickResult: photoAccessHelper.PhotoSelectResult = await picker.select(selectOptions);
    selectedUris = pickResult.photoUris;
  } catch (err) {
    CohavoraLogger.debug(LOG_TAG, 'pickAndProcessImages.pick', CohavoraLogger.formatSafeError(err as Object));
    return {
      images: [],
      skippedOversizeCount: 0,
      failedCount: 0
    };
  }

  const images: Array<CopilotImageAttachment> = [];
  let skippedOversizeCount: number = 0;
  let failedCount: number = 0;

  const limit: number = Math.min(selectedUris.length, clampedSlots);
  for (let i: number = 0; i < limit; i++) {
    const outcome: ProcessedImageOutcome = await processImageUriInternal(selectedUris[i], i);
    if (outcome.attachment !== null) {
      images.push(outcome.attachment);
    } else if (outcome.oversize) {
      skippedOversizeCount += 1;
    } else {
      failedCount += 1;
    }
  }

  return {
    images: images,
    skippedOversizeCount: skippedOversizeCount,
    failedCount: failedCount
  };
}

export class AiImageAttachmentProcessor {
  public static readonly MAX_IMAGES_PER_MESSAGE: number = MAX_IMAGES_PER_MESSAGE;
  public static readonly MAX_RAW_IMAGE_BYTES: number = MAX_RAW_IMAGE_BYTES;
  public static readonly MAX_IMAGE_DIMENSION: number = MAX_IMAGE_DIMENSION;
  public static readonly MAX_ENCODED_IMAGE_BYTES: number = MAX_ENCODED_IMAGE_BYTES;

  public static async pickAndProcessImages(remainingSlots: number): Promise<ImagePickProcessResult> {
    return pickAndProcessImages(remainingSlots);
  }

  public static async processImageUri(
    uri: string,
    indexHint: number = 0
  ): Promise<CopilotImageAttachment | null> {
    return processImageUri(uri, indexHint);
  }
}
