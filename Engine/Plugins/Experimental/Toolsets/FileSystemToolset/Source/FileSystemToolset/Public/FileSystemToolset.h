// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "FileSystemToolsetPaths.h"

#include "FileSystemToolset.generated.h"

#define UE_API FILESYSTEMTOOLSET_API

/** A file or directory returned by ListDirectory. */
USTRUCT(BlueprintType)
struct FFileSystemEntry
{
	GENERATED_BODY()

	/** Path to the entry, in the same path form as the requested directory. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FString Path;

	/** Entry name without its parent path. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FString Name;

	/** True when the entry is a directory. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	bool bIsDirectory = false;

	/** File size in bytes, or zero for a directory. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	int64 Size = 0;
};

/** A selected range from a text file. */
USTRUCT(BlueprintType)
struct FFileSystemTextReadResult
{
	GENERATED_BODY()

	/** Selected text, including original line endings. Decode according to ContentsEncoding before concatenating pages. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FString Contents;

	/** "text" is literal text. "json-string" is a JSON string literal: parse it once to recover text including NUL and U+FFFE/U+FFFF. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FString ContentsEncoding = TEXT("text");

	/** One-based first returned line, or zero when no text is returned. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	int32 FirstLine = 0;

	/** One-based last returned line, or zero when no text is returned. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	int32 LastLine = 0;

	/** True when more text remains after the returned range. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	bool bTruncated = false;

	/** Pass this opaque cursor to ReadTextFile to continue; empty when no text remains. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FString NextCursor;

	/** True when Contents starts inside FirstLine rather than at its beginning. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	bool bStartsMidLine = false;

	/** True when Contents ends inside LastLine. Continue with NextCursor, not LastLine + 1. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	bool bEndsMidLine = false;
};

/** A selected range from a sorted directory listing. */
USTRUCT(BlueprintType)
struct FFileSystemDirectoryListResult
{
	GENERATED_BODY()

	/** Entries in the selected range. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	TArray<FFileSystemEntry> Entries;

	/** One-based first returned entry, or zero when Entries is empty. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	int32 FirstEntry = 0;

	/** One-based last returned entry, or zero when Entries is empty. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	int32 LastEntry = 0;

	/** True when more entries remain after the returned range. */
	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	bool bTruncated = false;
};

/** Async result for a text file range. */
UCLASS(BlueprintType, MinimalAPI)
class UToolCallAsyncResultFileSystemTextRead : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "FileSystemToolset")
	UE_API bool SetValue(const FFileSystemTextReadResult& InValue);

	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FFileSystemTextReadResult Value;
};

/** Async result for a directory range. */
UCLASS(BlueprintType, MinimalAPI)
class UToolCallAsyncResultFileSystemDirectoryList : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "FileSystemToolset")
	UE_API bool SetValue(const FFileSystemDirectoryListResult& InValue);

	UPROPERTY(BlueprintReadOnly, Category = "FileSystemToolset")
	FFileSystemDirectoryListResult Value;
};

/** Controls whether a text edit replaces selected content or inserts around it. */
UENUM()
enum class EFileSystemEditMode : uint8
{
	/** Replace the selected content. Empty text deletes it. */
	Replace,
	/** Keep the selected content and insert text before it. */
	InsertBefore,
	/** Keep the selected content and insert text after it. */
	InsertAfter,
};

/**
 * Reads and manages files and directories, edits text, and downloads HTTPS resources.
 * Relative native paths use the current working directory; absolute native paths are unrestricted.
 * Mounted Unreal paths use content directories. Unmounted plugin paths that the plugin manager finds use plugin directories. /Saved uses the project Saved directory.
 * Use file:// when an absolute native path overlaps an Unreal virtual path.
 */
UCLASS(MinimalAPI)
class UFileSystemToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	virtual UE_API bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;

	/**
	 * Resolves a native path, Unreal virtual-content path, or plugin path that the plugin manager finds to an absolute native path.
	 *
	 * @param Path Native path, Unreal virtual-content path, or plugin path that the plugin manager finds.
	 * @return Absolute native path, or an empty string when the path cannot be resolved.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "FileSystemToolset")
	static UE_API FString ResolvePath(const FString& Path);

	/**
	 * Reads lines or fragments without line numbers, budgeting the complete JSON response for EDA.
	 * Decode Contents once as JSON when ContentsEncoding is "json-string" to recover NUL and U+FFFE/U+FFFF without transport substitution.
	 * Oversized lines are returned in character-aligned fragments. Pass NextCursor to continue without losing text.
	 * Supports UTF-8 and byte-order-marked UTF-16. Legacy single-byte text is not supported on all platforms.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @param FirstLine One-based first line to read. Ignored when ContinuationCursor is supplied.
	 * @param MaximumLines Result limit. bTruncated reports whether more text remains.
	 * @param ContinuationCursor Cursor from the previous result, or empty for a new read. Detectable size/timestamp changes invalidate it; it is not a snapshot.
	 * @param MaximumResponseCharacters Maximum Unicode characters in the compact JSON response, including returnValue and escaping. Defaults to EDA/TCS's 80000-character limit; use a smaller value if the deployment requires it.
	 * @return Selected text and its one-based range. Empty ranges use zero positions.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "FileSystemToolset")
	static UE_API UToolCallAsyncResultFileSystemTextRead* ReadTextFile(const FString& Path, UPARAM(meta = (ClampMin = "1")) int32 FirstLine = 1, UPARAM(meta = (ClampMin = "1", ClampMax = "1000")) int32 MaximumLines = 1000, const FString& ContinuationCursor = FString(), UPARAM(meta = (ClampMin = "1", ClampMax = "80000")) int32 MaximumResponseCharacters = 80000);

	/**
	 * Lists a range from the immediate contents of a directory.
	 * Directories with more than 100000 immediate entries are rejected before filtering or range selection.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin directory path.
	 * @param FirstEntry One-based first entry to return after sorting by path.
	 * @param MaximumEntries Result limit. bTruncated reports whether more entries remain.
	 * @return Selected entries and their one-based range. Empty ranges use zero positions.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "FileSystemToolset")
	static UE_API UToolCallAsyncResultFileSystemDirectoryList* ListDirectory(const FString& Path, UPARAM(meta = (ClampMin = "1")) int32 FirstEntry = 1, UPARAM(meta = (ClampMin = "1", ClampMax = "1000")) int32 MaximumEntries = 1000);

	/**
	 * Writes a complete UTF-8 text file and creates missing parent directories.
	 * Existing read-only files are checked out through source control before replacement.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @param Contents New file contents.
	 * @param bOverwrite Whether an existing file can be replaced.
	 * @return True when the file was written.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "FileSystemToolset")
	static UE_API bool WriteTextFile(const FString& Path, const FString& Contents, bool bOverwrite);

	/**
	 * Edits the unique occurrence of a piece of text. Source files and results above 1 MiB are rejected.
	 * Big-endian UTF-16 files are rejected. Existing read-only files are checked out through source control before replacement.
	 * AnchorText is matched exactly first. If that fails, LF and CRLF variants are tried. NewText uses the file's existing line ending.
	 * Replace changes the anchor text itself. InsertBefore and InsertAfter insert whole lines and preserve the anchor.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @param AnchorText Text locating the edit. It cannot be empty and must be unique.
	 * @param NewText Replacement or inserted text. Empty text with Replace deletes the anchor.
	 * @param EditMode Whether to replace the anchor or insert around its line.
	 * @return The number of lines in the file afterwards.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "FileSystemToolset")
	static UE_API int32 EditTextByAnchor(const FString& Path, const FString& AnchorText, const FString& NewText, EFileSystemEditMode EditMode);

	/**
	 * Edits an inclusive range of one-based lines. Source files and results above 1 MiB are rejected.
	 * Big-endian UTF-16 files are rejected. Existing read-only files are checked out through source control before replacement.
	 * Lines outside the range remain unchanged, including their line endings. NewText uses the file's existing line ending.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @param FirstLine One-based first line in the selected range.
	 * @param LastLine One-based last line in the selected range, inclusive.
	 * @param NewText Replacement lines. A trailing line ending is added when the file needs one.
	 * @param EditMode Whether to replace the range or insert around it.
	 * @return The number of lines in the file afterwards.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "FileSystemToolset")
	static UE_API int32 EditTextByLineRange(const FString& Path, int32 FirstLine, int32 LastLine, const FString& NewText, EFileSystemEditMode EditMode);

	/**
	 * Downloads an HTTPS URL to a file. Redirects are not followed. Responses above 1 GiB are rejected.
	 * Local, private, and selected special-use addresses are rejected.
	 * Only HTTP 200 responses succeed. Host resolution and the HTTP request each time out after 30 seconds.
	 * Existing read-only files are checked out through source control before replacement.
	 *
	 * @param Url HTTPS URL to download.
	 * @param DestinationPath Native, Unreal virtual-content, or plugin destination path.
	 * @param bOverwrite Whether an existing file can be replaced.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "FileSystemToolset")
	static UE_API UAsyncFunctionResultVoid* DownloadUrl(const FString& Url, const FString& DestinationPath, bool bOverwrite);

	/**
	 * Deletes one file.
	 * Directories are rejected. Recursive deletion is unavailable. Source-controlled files are marked for deletion when source control is available.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @return True when the file was deleted.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "FileSystemToolset")
	static UE_API bool DeleteFile(const FString& Path);

	/**
	 * Creates a directory and any missing parents. A directory that already exists is a success.
	 *
	 * @param Path Native, Unreal virtual-content, or plugin directory path.
	 * @return True when the directory exists afterwards.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "FileSystemToolset")
	static UE_API bool CreateDirectory(const FString& Path);
};

#undef UE_API
