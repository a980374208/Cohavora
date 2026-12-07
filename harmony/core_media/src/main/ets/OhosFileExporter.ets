// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { util } from '@kit.ArkTS';
import { deviceInfo, pasteboard } from '@kit.BasicServicesKit';
import { fileIo as fs, fileUri, picker } from '@kit.CoreFileKit';
import { filePreview } from '@kit.PreviewKit';

/**
 * HarmonyOS system file export, clipboard copy, and PreviewKit quick preview helper.
 */
export class OhosFileExporter {
  public static async copyTextToClipboard(text: string): Promise<boolean> {
    try {
      const data: pasteboard.PasteData = pasteboard.createData(pasteboard.MIMETYPE_TEXT_PLAIN, text);
      try {
        const prop: pasteboard.PasteDataProperty = data.getProperty();
        prop.shareOption = pasteboard.ShareOption.LOCALDEVICE;
        data.setProperty(prop);
      } catch (_) {
      }
      await pasteboard.getSystemPasteboard().setData(data);
      return true;
    } catch (_) {
      return false;
    }
  }

  public static async saveBytesWithPicker(
    context: common.Context,
    suggestedFileName: string,
    bytes: Uint8Array
  ): Promise<string> {
    try {
      const docPicker: picker.DocumentViewPicker = new picker.DocumentViewPicker(context);
      const opts: picker.DocumentSaveOptions = new picker.DocumentSaveOptions();
      opts.newFileNames = [suggestedFileName];
      if (deviceInfo.sdkApiVersion >= 23) {
        opts.autoCreateEmptyFile = true;
      }
      const uris: Array<string> = await docPicker.save(opts);
      if (uris.length === 0 || uris[0].length === 0) {
        return '';
      }
      const targetUri: string = uris[0];
      const f: fs.File = await fs.open(
        targetUri,
        fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC
      );
      try {
        const ab: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
        new Uint8Array(ab).set(bytes);
        await fs.write(f.fd, ab);
      } finally {
        await fs.close(f);
      }
      return targetUri;
    } catch (_) {
      return '';
    }
  }

  public static async saveTextWithPicker(
    context: common.Context,
    suggestedFileName: string,
    text: string
  ): Promise<string> {
    const encoder: util.TextEncoder = new util.TextEncoder('utf-8');
    return OhosFileExporter.saveBytesWithPicker(
      context,
      suggestedFileName,
      encoder.encodeInto(text)
    );
  }

  public static async saveLocalFileWithPicker(
    context: common.Context,
    localPath: string,
    suggestedFileName: string
  ): Promise<string> {
    try {
      const st: fs.Stat = await fs.stat(localPath);
      if (st.size <= 0) {
        return '';
      }
      const docPicker: picker.DocumentViewPicker = new picker.DocumentViewPicker(context);
      const opts: picker.DocumentSaveOptions = new picker.DocumentSaveOptions();
      opts.newFileNames = [suggestedFileName];
      if (deviceInfo.sdkApiVersion >= 23) {
        opts.autoCreateEmptyFile = true;
      }
      const uris: Array<string> = await docPicker.save(opts);
      if (uris.length === 0 || uris[0].length === 0) {
        return '';
      }
      const targetUri: string = uris[0];
      const src: fs.File = await fs.open(localPath, fs.OpenMode.READ_ONLY);
      let dst: fs.File | null = null;
      try {
        dst = await fs.open(
          targetUri,
          fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC
        );
        await fs.copyFile(src.fd, dst.fd);
        return targetUri;
      } finally {
        if (dst !== null) {
          try {
            await fs.close(dst);
          } catch (_) {
          }
        }
        try {
          await fs.close(src);
        } catch (_) {
        }
      }
    } catch (_) {
      return '';
    }
  }

  public static async previewLocalFile(
    context: common.Context,
    localPathOrUri: string,
    title: string,
    mimeType: string = ''
  ): Promise<boolean> {
    if (localPathOrUri.length === 0) {
      return false;
    }
    try {
      const resolvedUri: string =
        localPathOrUri.startsWith('file://') || localPathOrUri.startsWith('content://')
          ? localPathOrUri
          : fileUri.getUriFromPath(localPathOrUri);
      const canOpen: boolean = await filePreview.canPreview(context, resolvedUri);
      if (!canOpen) {
        return false;
      }
      await filePreview.openPreview(context, {
        title: title,
        uri: resolvedUri,
        mimeType: mimeType
      });
      return true;
    } catch (_) {
      return false;
    }
  }
}
