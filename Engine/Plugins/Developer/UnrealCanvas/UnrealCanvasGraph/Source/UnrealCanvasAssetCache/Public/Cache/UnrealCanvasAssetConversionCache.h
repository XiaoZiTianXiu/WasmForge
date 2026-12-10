// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Content-addressed conversion cache for Unreal Canvas artifacts (UE-native viewers).
//
// Unreal Canvas artifacts live in a content-addressed blob store (SHA-256). This
// subsystem converts them into uassets ONCE per (source hash, recipe) and
// keeps the results under the <ConversionCacheMountRoot> mount, backed by
// <UnrealCanvasStorageRoot>/unreal-cache — BESIDE the blobs, not under the UE
// project's Saved/. Derived data follows the content: every editor and every
// user that opens the same Unreal Canvas project (local or on a shared volume)
// shares one conversion. Never cooked (runtime mount), never source-
// controlled. The cache is INTERNAL-ONLY: user content must never reference
// cache assets; "Import to Content Browser" copies out of it.
//
// The storage root is learned from artifact file paths (blob-store and
// index-tree paths both start at the root), so the mount is established on
// first use and re-established when the Unreal Canvas project changes.
//
// No central manifest: the FILESYSTEM is the index — one immutable folder
// per entry with an entry.json inside, written last (atomic temp+rename), so
// concurrent editors/users never share a mutable file. A folder without
// entry.json is a half-written import and is invisible to the scan.
// Staleness is by construction (new hash / recipe bump = different key);
// engine version is recorded per entry but NOT enforced — UE loads older-
// version assets fine, and a load failure is handled as miss + regenerate.

#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "UObject/SoftObjectPath.h"

#include "UnrealCanvasAssetConversionCache.generated.h"

class FUnrealCanvasConverterProcess;
class UStaticMesh;
struct FUnrealCanvasConverterJob;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnUnrealCanvasCacheEntryReady,
	const FString& /*Key*/, bool /*bSuccess*/, const FSoftObjectPath& /*Primary*/);

/** An import still running when Import returned (an async Interchange import).
 *  The cache's pump polls IsDone each tick, then calls Finish, which returns
 *  what Import would have. */
struct FUnrealCanvasPendingImport
{
	TFunction<bool()> IsDone;
	TFunction<UObject*(TArray<FString>& OutSiblings, FString& OutError)> Finish;
	/** Optional: the cache shuts down before IsDone. The import still runs
	 *  later, so this must keep alive whatever its callbacks use. */
	TFunction<void()> Abandon;
};

/** One convertible artifact kind — the registry entry that used to be four
 *  scattered hardcodes (recipe map, family dirs, extension maps, importer
 *  switch). This module registers splat + mesh; other modules may register
 *  additional kinds from StartupModule (holepunch design doc, Topic 2). The
 *  cache's job pump imports via `Import`, and every viewer resolves any
 *  registered kind generically — the native preview registry and the web
 *  punch's viewport both look the kind up by file extension rather than by
 *  node kind, so a new kind needs this descriptor, a display handler on
 *  whichever surfaces should show it, and a web-side FILE_TYPES entry. */
struct FUnrealCanvasConversionKindDesc
{
	FString Kind;               // e.g. "splat" — the web marker's view value
	FString Recipe;             // cache recipe token, e.g. "splat1" (alnum only)
	FString FamilyDir;          // cache subfolder, e.g. "Splats"
	TArray<FString> Extensions; // lowercase, no dot

	/** Convert an artifact file into assets under DestFolder and save them;
	 *  returns the primary asset (nullptr + OutError on failure). Runs on the
	 *  game thread: of the converter process (a commandlet, where it may run
	 *  to completion), or of the editor from the cache's paced job pump when no
	 *  converter can run. OutSiblings collects every other created asset so the
	 *  entry owns its whole folder. An import that has not run yet sets
	 *  OutPending and returns nullptr. */
	TFunction<UObject*(const FString& FilePath, const FString& DestFolder, const FString& AssetName, TArray<FString>& OutSiblings, FString& OutError, FUnrealCanvasPendingImport& OutPending)> Import;
	/** Optional: transient preview import for HASH-LESS files (pre-run
	 *  uploads) — returns a transient-package asset a viewer can apply
	 *  directly, with no mount and no folder to own. Kinds without one show
	 *  the placeholder for hash-less content instead of blocking on an
	 *  import. */
	TFunction<UObject*(const FString& FilePath, FString& OutError)> TransientImport;
	/** Scene presentation while this kind is on screen: true = the self-lit
	 *  splat void (floor + environment off), false = the mesh lighting
	 *  profile. Read by whichever viewport is hosting the asset. */
	bool bSplatEnvironment = false;
	/** Seconds an import of this kind takes per MB of its file, for estimates before the session has timed one
	 *  (GetConversionProgress). 0 = no estimate until then. */
	double DefaultSecondsPerMB = 0.0;
};

/** Where the conversion of one artifact stands (UUnrealCanvasAssetConversionCache::GetConversionProgress). */
struct FUnrealCanvasConversionProgress
{
	enum class EStage : uint8
	{
		/** Not converting and not cached: never asked for, or its conversion failed. */
		None,
		Queued,
		Importing,
		Cached,
	};
	EStage Stage = EStage::None;
	/** Conversions that run before it (Queued only). */
	int32 Ahead = 0;
	/** Seconds it has been importing (Importing only). */
	double ElapsedSeconds = 0.0;
	/** Seconds the whole import is expected to take, from the size of its file and the seconds per MB this
	 *  session's imports of its kind took; 0 when unknown. */
	double EstimatedSeconds = 0.0;
};

/** One converted artifact: the primary asset plus any siblings the import
 *  produced (multi-asset imports arrive with the mesh phases). */
struct FUnrealCanvasCacheEntry
{
	FString Primary;           // long object path, e.g. <ConversionCacheMountRoot>Splats/ab12.../S_ab12....S_ab12...
	TArray<FString> Siblings;  // long object paths (empty for splats)
	FString SourceFile;        // absolute path of the artifact at conversion time (diagnostic)
	FString SourceHash;        // sha256, lowercase hex
	FString Recipe;            // e.g. "splat1" — importer settings + version token
	FString EngineVersion;     // FEngineVersion::Current() at conversion time
	double CreatedAt = 0.0;    // unix seconds
	double LastAccessAt = 0.0; // unix seconds — LRU key
	int64 SizeBytes = 0;       // on-disk size of the entry's package folder
};

UCLASS(MinimalAPI)
class UUnrealCanvasAssetConversionCache : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UNREALCANVASASSETCACHE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UNREALCANVASASSETCACHE_API virtual void Deinitialize() override;

	/** Mounted content root (ConversionCacheMountRoot). The disk backing is dynamic —
	 *  <UnrealCanvasStorageRoot>/unreal-cache, learned from artifact paths — and the
	 *  mount is registered by this subsystem on first use. */
	UNREALCANVASASSETCACHE_API static const TCHAR* MountRoot;

	/** Recipe token for an artifact kind ("splat" -> "splat1"); empty when the
	 *  kind has no conversion recipe yet. Alphanumeric only — tokens appear in
	 *  package paths. Bump the version digit when importer behavior changes. */
	UNREALCANVASASSETCACHE_API static FString RecipeForKind(const FString& Kind);

	/** Kind registry (see FUnrealCanvasConversionKindDesc). */
	UNREALCANVASASSETCACHE_API static void RegisterConversionKind(const FUnrealCanvasConversionKindDesc& Desc);
	UNREALCANVASASSETCACHE_API static const FUnrealCanvasConversionKindDesc* FindConversionKind(const FString& Kind);
	UNREALCANVASASSETCACHE_API static const FUnrealCanvasConversionKindDesc* FindConversionKindForExtension(const FString& Ext);
	UNREALCANVASASSETCACHE_API static const FUnrealCanvasConversionKindDesc* FindConversionKindForRecipe(const FString& Recipe);

	static FString MakeKey(const FString& Hash, const FString& Recipe)
	{
		return Hash + TEXT("_") + Recipe;
	}

	UNREALCANVASASSETCACHE_API static bool IsValidArtifactHash(const FString& Hash);

	/** Whether Bytes' SHA-256 is Hash, a valid artifact hash (lowercase hex). */
	UNREALCANVASASSETCACHE_API static bool ArtifactHashMatches(TArrayView64<const uint8> Bytes, const FString& Hash);

	/** Derive the Unreal Canvas storage root from an artifact path (blob-store and
	 *  index-tree paths both live directly under it); empty when the path has
	 *  neither shape. From the path's shape only: it does not check that the
	 *  path exists, is canonical, or is under the mounted root. */
	UNREALCANVASASSETCACHE_API static FString DeriveStorageRoot(const FString& FilePath);

	/** Every registered conversion kind (seeds built-ins on first use) — the
	 *  capability handshake: a client only offers a native view for kinds
	 *  this build can actually resolve. */
	UNREALCANVASASSETCACHE_API static TArray<FString> GetRegisteredKinds();

	/** True for a few frames after the mount (re)registers: package loads
	 *  under a brand-new mount fail transiently on some engine versions.
	 *  Callers should RETRY a failed load while this holds, not heal/drop. */
	bool IsMountSettling() const { return bMounted && GFrameCounter - LastMountFrame <= 5; }

	/** Viewer hot path — what a node tile or a viewport calls when it is about
	 *  to show an artifact.
	 *  Hit     = cache hit (OutPrimary set, LRU touched).
	 *  Pending = a conversion was enqueued URGENTLY (or is already in
	 *            flight); subscribe to OnEntryReady for completion.
	 *  Rejected = nothing was enqueued and OnEntryReady will NEVER fire for
	 *            this request (bad hash, unsupported kind, missing file, no
	 *            derivable storage root) — callers must not wait. Game thread. */
	enum class EResolve : uint8 { Hit, Pending, Rejected };
	UNREALCANVASASSETCACHE_API EResolve ResolveOrEnqueue(const FString& Kind, const FString& FilePath, const FString& Hash, FSoftObjectPath& OutPrimary);

	/** Speculative path (ConvertArtifact MCP tool). Returns a status string:
	 *  "cached" (OutAssetPath set) | "importing" | "queued" | "unsupported" |
	 *  "missing-file" | "bad-hash" | "no-storage-root" (the artifact path has
	 *  neither /blobs/ nor /index/, so no cache location can be derived).
	 *  Game thread. */
	UNREALCANVASASSETCACHE_API FString EnqueueConvert(const FString& Kind, const FString& FilePath, const FString& Hash, bool bUrgent, FString& OutAssetPath);

	/** Fires on the game thread when a queued conversion finishes. */
	FOnUnrealCanvasCacheEntryReady OnEntryReady;

	/** Where the conversion of the artifact Hash of Kind stands, for a viewer that shows its own picture of the
	 *  content until Unreal can. Game thread. */
	UNREALCANVASASSETCACHE_API FUnrealCanvasConversionProgress GetConversionProgress(const FString& Kind, const FString& Hash) const;

	/** Promotion: duplicate a cached entry's assets into user content
	 *  (DestFolder/DestName), retarget every inter-asset reference onto the
	 *  duplicates (DuplicateDirectory alone leaves the copies pointing at the
	 *  evictable <ConversionCacheMountRoot> originals), and rename the primary to DestName.
	 *  OutAssets receives every promoted asset so the caller can run the same
	 *  sibling-rename + save pass a real import gets. RequiredPrimaryClass
	 *  (e.g. "SkeletalMesh"; empty = any) rejects entries whose conversion
	 *  came out as a different class than the caller asked for.
	 *  False = no usable entry / occupied destination / class mismatch —
	 *  caller falls back to a regular import. Game thread. */
	UNREALCANVASASSETCACHE_API bool PromoteEntry(const FString& Kind, const FString& SourceFilePath, const FString& Hash,
		const FString& DestFolder, const FString& DestName,
		const FString& RequiredPrimaryClass, bool bCenterAtGround, bool bReplaceExisting, TArray<UObject*>& OutAssets);

	/** "Center mesh at ground" as a geometry edit: translates every LOD's vertices
	 *  (and simple collision) of every mesh by one offset, so their combined
	 *  bounds' bottom-center lands on the origin and the parts of a multi-object
	 *  import keep their places. The caller saves the meshes. Game thread. */
	UNREALCANVASASSETCACHE_API static void RecenterStaticMeshesAtGround(TConstArrayView<UStaticMesh*> StaticMeshes);

	/** The other static meshes of the entry Key, loaded into OutParts: a GLB or
	 *  FBX with several objects converts to one static mesh each, and a viewer
	 *  draws them with the primary. False when one of the entry's assets does not
	 *  load, which leaves the entry as broken as an unloadable primary (see
	 *  NotifyLoadFailed). An unknown key has no parts. Game thread. */
	UNREALCANVASASSETCACHE_API bool LoadEntryMeshParts(const FString& Key, TArray<UStaticMesh*>& OutParts) const;

	/** A cache hit's package failed to load (e.g. written by a NEWER engine
	 *  version — the one direction UE cannot read). Drops the entry and its
	 *  files so the next resolve regenerates with THIS editor's version,
	 *  which everyone at-or-above can load. Game thread. */
	UNREALCANVASASSETCACHE_API void NotifyLoadFailed(const FString& Hash, const FString& Recipe);

private:
	struct FJob
	{
		FString Key;
		FString Kind;
		FString FilePath;
		FString Hash;
		FString Recipe;
		/** The artifact's size when it was queued, for the progress estimate. */
		int64 SourceBytes = 0;
		bool bUrgent = false;
		/** Earliest FPlatformTime::Seconds() the pump may run this job — used
		 *  by the cross-editor claim to poll for another editor's in-flight
		 *  import of the same key instead of racing it. 0 = runnable now. */
		double NotBefore = 0.0;
		/** The converter could not convert it: the editor imports it itself. */
		bool bInEditor = false;
	};

	/** A job whose import is still running: it keeps its entry-folder claim
	 *  and its QueuedOrInFlight marker until the pump finishes it, and the
	 *  mount stays on its root until then (EnsureMountForArtifact). */
	struct FPendingJob
	{
		FJob Job;
		FString EntryDiskDir;
		/** When the pump last bumped the claim folder's timestamp. */
		double LastClaimTouch = 0.0;
		FUnrealCanvasPendingImport Import;
		/** When the import started (FPlatformTime::Seconds()). */
		double StartedAt = 0.0;
		/** Set when the converter runs the import, and the editor only loads its result. */
		TSharedPtr<FUnrealCanvasConverterJob> ConverterJob;
	};

	bool TickPump(float DeltaSeconds);
	void RunJob(const FJob& Job);
	/** Hands Job to the converter process, starting it when needed. Null when it should import in the editor. */
	TSharedPtr<FUnrealCanvasConverterJob> SubmitToConverter(const FJob& Job, const FString& Folder, const FString& AssetName);
	/** Records the import's result: the entry on success, else releases the
	 *  claim. Broadcasts OnEntryReady either way. True on success. */
	bool FinishJob(const FJob& Job, const FString& EntryDiskDir, UObject* Primary, TArray<FString> Siblings, FString Error);
	/** Folds a finished import's time into its kind's seconds per MB, which later estimates read. */
	void RecordImportTime(const FJob& Job, double Seconds);
	/** Seconds an import of Kind is expected to take for a file of SourceBytes; 0 when unknown. */
	double EstimateImportSeconds(const FString& Kind, int64 SourceBytes) const;
	/** True for a package an import queued in Interchange will still save. */
	bool IsUnderPendingImport(const FString& PackageName) const;

	/** Establish (or move) the <ConversionCacheMountRoot> mount for the storage root the
	 *  artifact belongs to, rescanning entries when it changes. */
	void EnsureMountForArtifact(const FString& FilePath);
	/** Rebuild Entries from the per-entry entry.json files under the mount. */
	void ScanEntries();
	/** Blob-GC convergence: drop entries whose SOURCE artifact no longer
	 *  exists under the storage root — Unreal Canvas's storage maintenance deleted
	 *  the blob (or a result deletion removed the index file), so nothing can
	 *  regenerate the entry and nothing will ask for it. Keeps unreal-cache
	 *  disk usage following the artifact store instead of growing until the
	 *  LRU cap. Sources OUTSIDE the storage root (staging uploads) ride other
	 *  lifecycles and are never judged. Runs after every scan. */
	void SweepEntriesWithMissingSources();
	/** GFrameCounter when the mount was last (re)registered: loads racing a
	 *  fresh mount fail transiently on some engine versions (the async loader
	 *  notices new mount points late) and must retry, not drop entries. */
	uint64 LastMountFrame = 0;
	void WriteEntryFile(const FString& Key, const FUnrealCanvasCacheEntry& Entry) const;

	void EnforceSizeCap();
	/** Delete an entry's folder from disk. NOT a safe no-op on loaded
	 *  entries: any resident package (typically a PARTIALLY-LOADED one left
	 *  by the failed load that triggered the drop) is forcibly purged first
	 *  — loaders reset, package renamed to /Temp and marked transient — so
	 *  the on-disk delete and the follow-up re-import's save can proceed.
	 *  Callers must not invoke this on entries whose assets are legitimately
	 *  in use (LRU eviction filters those before calling). */
	bool DeleteEntryFiles(const FUnrealCanvasCacheEntry& Entry) const;

	static FString EntryFolder(const FString& Hash, const FString& Recipe);
	static FString EntryAssetName(const FString& Hash);
	static int64 DiskSizeOfPackageFolder(const FString& LongPackageFolder);
	static bool IsEntryLoaded(const FUnrealCanvasCacheEntry& Entry);

	TMap<FString, FUnrealCanvasCacheEntry> Entries;
	TArray<FJob> Queue; // urgent jobs at the front
	TArray<FPendingJob> PendingImports;
	TSet<FString> QueuedOrInFlight;
	/** Seconds per MB this session's imports of each kind took, a running average (RecordImportTime). */
	TMap<FString, double> SecondsPerMBByKind;
	/** Started on the first conversion handed to it, and stopped with the cache. */
	TSharedPtr<FUnrealCanvasConverterProcess> Converter;
	/** Artifacts the converter ended while converting this session: never imported again, here or in the editor. */
	TSet<FString> KeysTheConverterEndedOn;
	FTSTicker::FDelegateHandle PumpHandle;
	/** Keeps every package under the mount out of the editor's dirty set, for the whole session. */
	FDelegateHandle DirtyGuardHandle;
	/** True while one of the cache's own imports runs. The import saves its packages itself, so
	 *  the dirty guard must not clear them before that save. */
	bool bImportInProgress = false;
	double LastImportEndTime = 0.0;
	/** Disk directory currently mounted as <ConversionCacheMountRoot> (empty until the
	 *  first artifact reveals its storage root). */
	FString CurrentDiskRoot;
	bool bMounted = false;
};
