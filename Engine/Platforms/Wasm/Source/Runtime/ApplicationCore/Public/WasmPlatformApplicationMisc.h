// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Application misc on Wasm. CreateApplication returns the canvas application
// (FWasmApplication); PumpMessages, which the engine loop calls once a frame, hands it the browser's input events.
// The clipboard is the engine's own text, which the page writes to and reads from the browser's clipboard in its copy, cut and
// paste events (Private/WasmClipboard.h; UE-411653).

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericPlatformApplicationMisc.h"
#include "Templates/Function.h"

/** The page text field that has the keyboard for a Slate text box (FWasmPlatformTextField), if any */
enum class EWasmPageTextField : uint8
{
	None,
	SingleLine,
	MultiLine
};

/** Options for browser File System Access API / progressive fallback file & directory pickers. */
struct FWasmFileDialogOptions
{
	/** Dialog title shown when browser user activation requires a top-layer prompt. */
	FString DialogTitle;
	/** Suggested filename for save dialogs. */
	FString DefaultFile;
	/** Optional well-known startIn folder hint ("desktop", "documents", "downloads", "music", "pictures", "videos") or path. */
	FString DefaultPath;
	/** UE IDesktopPlatform filter syntax: "Description|*.ext1;*.ext2|Other|*.ext3" or "*.*". */
	FString FileTypes;
	/** Allow selecting multiple files in OpenFileDialog. */
	bool bMultiple = false;
	/** Materialize picked read-only files into WasmFS under /wasm-picked/<HandleId>/<SanitizedName>. */
	bool bMaterializeToWasmFS = true;
	/** Per-file byte ceiling for automatic WasmFS materialization (default 64 MiB; larger files stream via ReadPickedFileChunk). */
	int64 MaxMaterializeBytes = 64LL * 1024LL * 1024LL;
	/** Request read-write directory access in OpenDirectoryDialog when supported. */
	bool bReadWrite = false;
};

/** Metadata for a file entry returned by OpenFileDialog / SaveFileDialog / OpenDirectoryDialog. */
struct FWasmPickedFileInfo
{
	/** Non-zero handle ID stored in JS Module["WasmPickedFiles"]. */
	int32 HandleId = 0;
	/** Leaf file name reported by the browser. */
	FString FileName;
	/** Relative path inside a picked directory (or FileName for file pickers). */
	FString RelativePath;
	/** Total byte length of the picked file (0 for newly opened save targets). */
	int64 FileSize = 0;
	/** True when opened for writing via FileSystemWritableFileStream or Blob download fallback. */
	bool bWritable = false;
	/** True when FileSystemWritableFileStream is unavailable and ClosePickedFile triggers a Blob <a download>. */
	bool bDownloadFallback = false;
	/** Populated when materialized into WasmFS: "/wasm-picked/<HandleId>/<SanitizedName>". */
	FString MaterializedPath;
};

/** Result of a browser file or directory dialog. */
struct FWasmFileDialogResult
{
	bool bSuccess = false;
	bool bCancelled = false;
	FString ErrorMessage;
	TArray<FWasmPickedFileInfo> Files;
	FString DirectoryName;
	int32 DirectoryHandleId = 0;
};

struct FWasmPlatformApplicationMisc : public FGenericPlatformApplicationMisc
{
	static APPLICATIONCORE_API class GenericApplication* CreateApplication();
	static APPLICATIONCORE_API float GetDPIScaleFactorAtPoint(float X, float Y);
	static APPLICATIONCORE_API void PumpMessages(bool bFromMainLoop);
	/** A phone or a tablet (touch is the primary pointer) types with the browser's on-screen keyboard, which Slate's text
	 *  boxes ask for through FWasmPlatformTextField */
	static APPLICATIONCORE_API bool RequiresVirtualKeyboard();
	/** Game thread: says which page text field has the keyboard for a Slate text box. While one has it, the keys typed
	 *  into it edit that field, whose text becomes the text box's, so Slate gets only the keys the text box itself acts on:
	 *  Escape, Tab, the modifiers, and Enter for a single line. Slate editing with the other keys as well left the text
	 *  box with its own edit, made at its own caret (a Backspace on Android's keyboard is a real key) */
	static APPLICATIONCORE_API void SetPageTextField(EWasmPageTextField Field);
	/** Keeps the text as the engine's clipboard text; the page puts it on the browser's clipboard (not with the in-process clipboard) */
	static APPLICATIONCORE_API void ClipboardCopy(const TCHAR* Str);
	/** While Slate handles a paste key: that key's own text from the page's paste event (empty when there was none); otherwise
	 *  the engine's clipboard text */
	static APPLICATIONCORE_API void ClipboardPaste(FString& Dest);

	/** Opens a browser file picker matching IDesktopPlatform filter syntax ("Description|*.ext1;*.ext2"). Flags & 0x01 = Multiple. */
	static APPLICATIONCORE_API bool OpenFileDialog(const void* ParentWindowHandle, const FString& DialogTitle, const FString& DefaultPath, const FString& DefaultFile, const FString& FileTypes, uint32 Flags, TArray<FString>& OutFilenames);
	/** Opens a browser save file picker (File System Access API or Blob download fallback). */
	static APPLICATIONCORE_API bool SaveFileDialog(const void* ParentWindowHandle, const FString& DialogTitle, const FString& DefaultPath, const FString& DefaultFile, const FString& FileTypes, uint32 Flags, TArray<FString>& OutFilenames);
	/** Opens a browser folder picker (showDirectoryPicker or <input webkitdirectory> fallback). */
	static APPLICATIONCORE_API bool OpenDirectoryDialog(const void* ParentWindowHandle, const FString& DialogTitle, const FString& DefaultPath, FString& OutFolderName);

	/** Worker-safe blocking dialogs returning structured FWasmFileDialogResult (proxies to browser main thread). */
	static APPLICATIONCORE_API bool OpenFileDialog(const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult);
	static APPLICATIONCORE_API bool SaveFileDialog(const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult);
	static APPLICATIONCORE_API bool OpenDirectoryDialog(const FWasmFileDialogOptions& Options, FWasmFileDialogResult& OutResult);

	/** Non-blocking async variants returning FWasmFileDialogResult with streaming HandleIds on the game thread tick. */
	static APPLICATIONCORE_API void OpenFileDialogAsync(const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete);
	static APPLICATIONCORE_API void SaveFileDialogAsync(const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete);
	static APPLICATIONCORE_API void OpenDirectoryDialogAsync(const FWasmFileDialogOptions& Options, TFunction<void(FWasmFileDialogResult)> OnComplete);

	/** Streams up to NumBytes from HandleId at Offset into OutBuffer without loading the entire file into Wasm heap. Returns bytes read or -1 on error. */
	static APPLICATIONCORE_API int64 ReadPickedFileChunk(int32 HandleId, uint64 Offset, void* OutBuffer, uint64 NumBytes);
	/** Streams NumBytes from InBuffer to writable HandleId at Offset (FileSystemWritableFileStream or Blob buffer). */
	static APPLICATIONCORE_API bool WritePickedFileChunk(int32 HandleId, uint64 Offset, const void* InBuffer, uint64 NumBytes);
	/** Commits and closes HandleId (triggering <a download> in Blob fallback mode) and releases the JS handle. */
	static APPLICATIONCORE_API bool ClosePickedFile(int32 HandleId);
	/** Streams a picked file handle into WasmFS at /wasm-picked/<HandleId>/<SanitizedName> up to MaxBytes. */
	static APPLICATIONCORE_API bool MaterializePickedFileToWasmFS(int32 HandleId, FString& OutWasmFSPath, int64 MaxBytes = 64LL * 1024LL * 1024LL);
};

typedef FWasmPlatformApplicationMisc FPlatformApplicationMisc;
