// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cache/UnrealCanvasAssetConversionCache.h"

#include "Algo/Count.h"
#include "AssetImportTask.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Cache/UnrealCanvasConverterProcess.h"
#include "Editor.h"
#include "EditorReimportHandler.h"
#include "EditorValidatorSubsystem.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Dom/JsonObject.h"
#if UNREALCANVAS_HAS_GSPLAT
#include "GaussianSplat.h"
#endif
#include "Factories/Factory.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/Interface_AsyncCompilation.h"
#include "Misc/DateTime.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "RenderUtils.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "StaticMeshAttributes.h"
#include "UnrealCanvasAsyncImports.h"
#include "UnrealCanvasExternalNames.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/PackageFileSummary.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"

// No Allow/HideMicrosoftPlatformTypes around it: sha.h needs no Windows types,
// and the Allow header pulls in windows.h, whose macros (LoadImage) then break
// later files of the same unity blob.
THIRD_PARTY_INCLUDES_START
#include <openssl/sha.h>
THIRD_PARTY_INCLUDES_END

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasAssetCache, Log, All);

/** LRU size cap for the conversion cache. Entries whose assets are loaded are
 *  never evicted. */
static TAutoConsoleVariable<int32> CVarUnrealCanvasCacheMaxSizeMB(
	TEXT("UnrealCanvas.Cache.MaxSizeMB"),
	2048,
	TEXT("Size cap (MB) for the Unreal Canvas asset conversion cache (<UnrealCanvasStorageRoot>/unreal-cache). Oldest-access-first eviction above the cap, skipping loaded entries."));

/** Pacing for background (speculative) conversions so a burst of generations
 *  hitches the editor in spaced beats rather than one contiguous freeze.
 *  Urgent (punch-miss) jobs ignore the gap. */
static TAutoConsoleVariable<int32> CVarUnrealCanvasCacheImportGapMs(
	TEXT("UnrealCanvas.Cache.ImportGapMs"),
	500,
	TEXT("Minimum gap (ms) between background cache imports."));

static TAutoConsoleVariable<bool> CVarUnrealCanvasCacheConvertInSeparateProcess(
	TEXT("UnrealCanvas.Cache.ConvertInSeparateProcess"),
	true,
	TEXT("Run the cache's imports in a separate converter process, so a conversion never holds the editor's game thread. Off = import in the editor."));

const TCHAR* UUnrealCanvasAssetConversionCache::MountRoot = UE::UnrealCanvas::ExternalNames::ConversionCacheMountRoot;

/**
 * Take every loaded cache package back out of the editor's dirty set.
 *
 * Iterates all packages rather than the importer's own returned list, because the list is exactly
 * what the failure escaped: Interchange creates dependency assets (materials, textures, skeletons)
 * that the task never reports, and it was one of those -- a generated material -- that ended up in
 * the restore prompt. The mount prefix is the reliable filter, and the whole point of a
 * content-addressed cache is that nothing under it is worth recovering.
 *
 * Package count is in the low thousands and an import is a rare, expensive event, so a full
 * iteration here is not worth optimising away.
 */
static int32 ClearDirtyFlagsUnderMount(TFunctionRef<bool(const FString&)> IsExempt)
{
	int32 Cleared = 0;
	for (TObjectIterator<UPackage> It; It; ++It)
	{
		UPackage* Package = *It;
		if (Package && Package->IsDirty() && Package->GetName().StartsWith(UUnrealCanvasAssetConversionCache::MountRoot)
			&& !IsExempt(Package->GetName()))
		{
			Package->SetDirtyFlag(false);
			++Cleared;
		}
	}
	if (Cleared > 0)
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Verbose, "Cleared the dirty flag on %d cache package(s).", Cleared);
	}
	return Cleared;
}

/** A claimed entry folder without entry.json whose timestamp is younger than
 *  this is a live import in another editor; older, it is abandoned. */
static constexpr double ClaimFreshSeconds = 600.0;

/** The import the converter process runs, as the cache's pump sees it: done once the converter has answered and the
 *  editor has loaded what it converted. LoadPackageAsync keeps the load off the game thread too: a converted 3M-splat
 *  package took 0.9 s to load synchronously. */
static FUnrealCanvasPendingImport MakeConverterImport(const TSharedRef<FUnrealCanvasConverterJob>& Job, const TWeakPtr<FUnrealCanvasConverterProcess>& WeakConverter)
{
	FUnrealCanvasPendingImport Import;
	Import.IsDone = [Job, WeakConverter]()
	{
		if (!Job->IsSettled())
		{
			const TSharedPtr<FUnrealCanvasConverterProcess> Converter = WeakConverter.Pin();
			if (!Converter)
			{
				Job->bConvertInEditor = true;
			}
			else if (!Converter->Poll(*Job))
			{
				return false;
			}
		}
		if (!Job->bConverted)
		{
			return true;
		}
		if (Job->LoadsPending == INDEX_NONE)
		{
			TSet<FString> PackageNames;
			PackageNames.Add(FSoftObjectPath(Job->Result.Primary).GetLongPackageName());
			for (const FString& Sibling : Job->Result.Siblings)
			{
				PackageNames.Add(FSoftObjectPath(Sibling).GetLongPackageName());
			}
			// Counted before the first request: a package already loaded may complete inside LoadPackageAsync.
			Job->LoadsPending = PackageNames.Num();
			for (const FString& PackageName : PackageNames)
			{
				LoadPackageAsync(PackageName, FLoadPackageAsyncDelegate::CreateLambda(
					[Job](const FName& /*PackageName*/, UPackage* Package, EAsyncLoadingResult::Type Result)
					{
						if (!Package || Result != EAsyncLoadingResult::Succeeded)
						{
							Job->bLoadFailed = true;
						}
						else
						{
							ForEachObjectWithPackage(Package, [&Job](UObject* Object)
							{
								if (Object->IsAsset())
								{
									Job->Loaded.Emplace(Object);
								}
								return true;
							}, EGetObjectsFlags::None);
						}
						--Job->LoadsPending;
					}));
			}
		}
		return Job->LoadsPending <= 0;
	};
	Import.Finish = [Job](TArray<FString>& OutSiblings, FString& OutError) -> UObject*
	{
		if (Job->bFailed)
		{
			OutError = Job->Result.Error;
			return nullptr;
		}
		if (Job->bLoadFailed)
		{
			// An entry missing one of its assets would draw incomplete for every editor sharing it.
			Job->Loaded.Empty();
			OutError = TEXT("a package the converter wrote did not load in the editor");
			return nullptr;
		}
		// Resident since its async load; a load that did not finish is tried once more here.
		UObject* Primary = FSoftObjectPath(Job->Result.Primary).TryLoad();
		Job->Loaded.Empty();
		if (!Primary)
		{
			OutError = FString::Printf(TEXT("the converter's %s did not load in the editor"), *Job->Result.Primary);
			return nullptr;
		}
		OutSiblings = Job->Result.Siblings;
		return Primary;
	};
	return Import;
}

/** Resets the loaders of the resident packages of an entry's assets and renames them out of the way, so their files can
 *  be deleted and fresh packages saved at their names. A failed load leaves partially-loaded packages resident, which
 *  block both. Only packages under the cache mount: whatever an entry names. */
static void PurgeResidentCachePackages(const FString& Primary, TConstArrayView<FString> Siblings)
{
	TArray<FString> PackageNames;
	PackageNames.Add(FSoftObjectPath(Primary).GetLongPackageName());
	for (const FString& Sibling : Siblings)
	{
		PackageNames.AddUnique(FSoftObjectPath(Sibling).GetLongPackageName());
	}
	for (const FString& PackageName : PackageNames)
	{
		if (!PackageName.StartsWith(UUnrealCanvasAssetConversionCache::MountRoot))
		{
			UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Refusing to purge non-cache package %ls named by a cache entry.", *PackageName);
			continue;
		}
		if (UPackage* Resident = FindPackage(nullptr, *PackageName))
		{
			ResetLoaders(Resident);
			const FName TrashName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UnrealCanvasCacheTrash"));
			Resident->Rename(*TrashName.ToString(), nullptr,
				REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
			Resident->SetFlags(RF_Transient);
		}
	}
}

/** Deletes a claimed entry folder that never got its entry.json. */
static void ReleaseClaim(const FString& EntryDiskDir)
{
	if (!EntryDiskDir.IsEmpty() && !IFileManager::Get().FileExists(*(EntryDiskDir / TEXT("entry.json"))))
	{
		IFileManager::Get().DeleteDirectory(*EntryDiskDir, /*RequireExists*/ false, /*Tree*/ true);
	}
}

/** Keeps a claim fresh while its import waits: adding and removing a file
 *  bumps the folder's timestamp (SetTimeStamp cannot open a folder on Windows). */
static void TouchClaim(const FString& EntryDiskDir)
{
	const FString Probe = EntryDiskDir / UE::UnrealCanvas::ExternalNames::ConversionCacheAliveFileName;
	if (!EntryDiskDir.IsEmpty() && FFileHelper::SaveStringToFile(TEXT("alive"), *Probe))
	{
		IFileManager::Get().Delete(*Probe);
	}
}

FString UUnrealCanvasAssetConversionCache::DeriveStorageRoot(const FString& FilePath)
{
	// Both artifact layouts live directly under the Unreal Canvas storage root:
	//   <root>/blobs/<h2>/<h2>/<sha256>/<file>   (content-addressed store)
	//   <root>/index/<canvas>/<node>/<version>/<file>  (per-version tree)
	// so the root is the prefix before either marker directory.
	FString Normalized = FilePath;
	FPaths::NormalizeFilename(Normalized);
	// EARLIEST marker in the path wins — not loop order. A root that happens
	// to contain a parent directory named "blobs" (/mnt/blobs/proj/index/...)
	// must derive /mnt/blobs/proj, not /mnt.
	int32 Best = INDEX_NONE;
	for (const TCHAR* Marker : { TEXT("/blobs/"), TEXT("/index/") })
	{
		const int32 Idx = Normalized.Find(Marker, ESearchCase::IgnoreCase);
		if (Idx > 0 && (Best == INDEX_NONE || Idx < Best))
		{
			Best = Idx;
		}
	}
	return Best > 0 ? Normalized.Left(Best) : FString();
}

void UUnrealCanvasAssetConversionCache::EnsureMountForArtifact(const FString& FilePath)
{
	const FString Root = DeriveStorageRoot(FilePath);
	if (Root.IsEmpty())
	{
		return; // pre-run uploads etc. — keep whatever mount we have.
	}
	// Validate the derived root BEFORE any side effect (directory creation,
	// mount re-registration, config persistence): a mistyped or hostile path
	// that merely CONTAINS a /blobs/ or /index/ segment must not hijack the
	// mount or poison the persisted root. A real Unreal Canvas storage root always
	// has the marker directory itself on disk.
	if (!IFileManager::Get().DirectoryExists(*(Root / TEXT("blobs"))) &&
		!IFileManager::Get().DirectoryExists(*(Root / TEXT("index"))))
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Refusing mount derivation from %ls — %ls has neither blobs/ nor index/.", *FilePath, *Root);
		return;
	}
	const FString NewDiskRoot = Root / TEXT("unreal-cache");
	if (bMounted && NewDiskRoot == CurrentDiskRoot)
	{
		return;
	}
	if (bMounted && !PendingImports.IsEmpty())
	{
		// A job's import still runs with its claim under the current root:
		// keep the mount until it finishes, so its packages and entry
		// land under that claim. Meanwhile the new project's artifacts cache
		// here, which content addressing makes correct, if wasteful.
		return;
	}
	if (bMounted)
	{
		// Unreal Canvas project switched: move the mount to the new root. In-flight
		// jobs keep their absolute source paths and import into the new
		// location — content addressing makes that correct, if wasteful.
		FPackageName::UnRegisterMountPoint(MountRoot, CurrentDiskRoot);
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Unmounted %ls (project switch)", *CurrentDiskRoot);
	}
	CurrentDiskRoot = NewDiskRoot;
	IFileManager::Get().MakeDirectory(*CurrentDiskRoot, /*Tree=*/true);
	FPackageName::RegisterMountPoint(MountRoot, CurrentDiskRoot);
	bMounted = true;
	LastMountFrame = GFrameCounter;

	// Persist the root so the NEXT session mounts eagerly at startup: a load
	// issued the same frame a mount registers fails transiently on some
	// engine versions (the async loader notices new mounts late), and the
	// lazy first-artifact mount used to race exactly that way.
	GConfig->SetString(TEXT("UnrealCanvasAssetConversionCache"), TEXT("LastStorageRoot"), *Root, GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);

	// INTERNAL-ONLY enforcement: hide <ConversionCacheMountRoot> from the Content Browser.
	// User content must never reference cache assets (promotion copies out),
	// and browsing it also trips editor ensures — GetPackageLengthForCooking
	// asserts on any hovered asset mounted outside the project/plugin dirs,
	// which this mount is by design (it lives beside the Unreal Canvas blobs).
	// Loading by package path is unaffected; only UI browsing is filtered.
	{
		FString DenyRoot(MountRoot);
		DenyRoot.RemoveFromEnd(TEXT("/"));
		FAssetToolsModule::GetModule().Get().GetFolderPermissionList()->AddDenyListItem(TEXT("UnrealCanvasAssetCache"), DenyRoot);
	}

	ScanEntries();
	SweepEntriesWithMissingSources();
	// Synchronous registry scan of the fresh mount: promotion enumerates it
	// (DuplicateDirectory sees an empty source otherwise) and the loader's
	// mount awareness rides the same machinery on some engine versions.
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get()
		.ScanPathsSynchronous({ FString(MountRoot).LeftChop(1) }, /*bForceRescan*/ true);
	UE_LOGF(LogUnrealCanvasAssetCache, Log, "Mounted %ls -> %ls (%d entries)", MountRoot, *CurrentDiskRoot, Entries.Num());
}

#if UNREALCANVAS_HAS_GSPLAT
static UObject* UnrealCanvasCacheImportSplat(const FString& FilePath, const FString& DestFolder, const FString& AssetName, FString& OutError);
#endif
static UObject* UnrealCanvasCacheImportMesh(const FString& FilePath, const FString& DestFolder, const FString& AssetName, TArray<FString>& OutSiblings, FString& OutError, FUnrealCanvasPendingImport& OutPending);

/** Mesh files Interchange imports with their materials and textures from the one file. An FBX whose
 *  textures are separate files arrives untextured: only the artifact itself is in Unreal Canvas storage. */
static const TCHAR* const MeshConversionExtensions[] = { TEXT("glb"), TEXT("fbx") };

/** Ends the mesh recipe in a session that renders with Substrate. Interchange then parents glTF
 *  materials to its Substrate M_GLTF, whose color inputs a session without Substrate never reads, so
 *  the two settings never share a mesh entry. */
static const TCHAR* const SubstrateRecipeVariant = TEXT("substrate");

/** Starts the name of the temporary folder a mesh import reads its copy of the artifact from, in
 *  Saved: the prefix, the importing process's ID, "_", then a unique part. */
static const TCHAR* const ImportCopyFolderPrefix = TEXT("UnrealCanvasCacheImport_");

/** Deletes the temporary import folders an earlier session left in Saved, when it shut down while an
 *  import was still reading its copy. A folder whose process still runs is another editor of the
 *  project (or another editor's converter), importing from it now. */
void UE::UnrealCanvas::Converter::DeleteLeftoverImportCopies()
{
	const FString SavedDir = FPaths::ProjectSavedDir();
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(SavedDir / (FString(ImportCopyFolderPrefix) + TEXT("*"))), /*Files=*/false, /*Directories=*/true);
	for (const FString& Folder : Folders)
	{
		FString Owner;
		uint32 OwnerId = 0;
		if (Folder.RightChop(FCString::Strlen(ImportCopyFolderPrefix)).Split(TEXT("_"), &Owner, nullptr)
			&& LexTryParseString(OwnerId, *Owner)
			&& FPlatformProcess::IsApplicationRunning(OwnerId))
		{
			continue;
		}
		IFileManager::Get().DeleteDirectory(*(SavedDir / Folder), /*RequireExists=*/false, /*Tree=*/true);
	}
}

#if UNREALCANVAS_HAS_GSPLAT
/** Transient (no-cache) splat preview for HASH-LESS files: the GaussianSplat
 *  factory into the transient package. Factory resolved by full script path —
 *  its header is Private/ in GaussianSplatEditor (and NanoGS declares a
 *  same-named class; never resolve by short name). */
static UObject* UnrealCanvasTransientImportSplat(const FString& FilePath, FString& OutError)
{
	const FString Ext = FPaths::GetExtension(FilePath).ToLower();
	if (FilePath.IsEmpty() || (Ext != TEXT("ply") && Ext != TEXT("spz")))
	{
		OutError = FString::Printf(TEXT("Unsupported splat file (need binary .ply or .spz): %s"), *FilePath);
		return nullptr;
	}
	FModuleManager::Get().LoadModule(TEXT("GaussianSplat"));
	FModuleManager::Get().LoadModule(TEXT("GaussianSplatEditor"));
	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/GaussianSplatEditor.GaussianSplatFactory"));
	if (!FactoryClass)
	{
		OutError = TEXT("GaussianSplatFactory not found — GaussianSplat plugin disabled?");
		return nullptr;
	}
	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), FactoryClass);
	// Public import entry (FactoryCreateBinary is protected); reads the file
	// itself and never opens the factory's options dialog.
	bool bCanceled = false;
	UObject* Imported = Factory->ImportObject(
		UGaussianSplat::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UGaussianSplat::StaticClass(), TEXT("UnrealCanvasHolePunchSplat")),
		RF_Transient | RF_Public, FilePath, /*Parms=*/nullptr, bCanceled);
	if (!Imported)
	{
		OutError = FString::Printf(TEXT("Splat import failed (format/splat-count limits?): %s"), *FilePath);
	}
	return Imported;
}
#endif // UNREALCANVAS_HAS_GSPLAT

/** Registered kinds. Built-ins seed on first use; RegisterConversionKind
 *  appends (idempotent per Kind). */
static TArray<FUnrealCanvasConversionKindDesc>& GetConversionKinds()
{
	static TArray<FUnrealCanvasConversionKindDesc> Kinds;
	if (Kinds.Num() == 0)
	{
#if UNREALCANVAS_HAS_GSPLAT
		// Binary .ply/.spz: what the GaussianSplat factory accepts. Self-lit
		// content — the punch drops the floor/environment while showing it.
		// Streams without the GaussianSplat plugin get no splat kind: splat
		// punches fail-safe (unknown kind → web tier keeps the surface).
		FUnrealCanvasConversionKindDesc Splat{ TEXT("splat"), TEXT("splat1"), TEXT("Splats"), { TEXT("ply"), TEXT("spz") } };
		Splat.bSplatEnvironment = true;
		// A 24 MB, 100k-splat file imported in about a second.
		Splat.DefaultSecondsPerMB = 0.05;
		// No Interchange translator reads .ply/.spz, so this is a legacy factory
		// import: done when ImportAssetTasks returns, never pending.
		Splat.Import = [](const FString& File, const FString& Folder, const FString& Name, TArray<FString>& /*Siblings*/, FString& Error, FUnrealCanvasPendingImport& /*Pending*/)
		{
			return UnrealCanvasCacheImportSplat(File, Folder, Name, Error);
		};
		Splat.TransientImport = &UnrealCanvasTransientImportSplat;
		Kinds.Add(MoveTemp(Splat));
#endif // UNREALCANVAS_HAS_GSPLAT

		// Raw Interchange import — no recenter/sanitize transforms; the punch
		// shows ground truth. Skinned GLBs and FBXs auto-import as skeletal meshes
		// and are served under the same recipe (primary = whatever came out).
		// mesh2: mesh1 entries can lack the texture copies their materials reference (see
		// FinishCacheMeshImport), so they are converted again rather than served.
		// mesh3: mesh2 entries may hold Substrate materials, which a session without Substrate draws
		// black. r.Substrate is read-only, so the variant holds for the whole session.
		FString MeshRecipe = TEXT("mesh3");
		if (Substrate::IsSubstrateEnabled())
		{
			MeshRecipe += SubstrateRecipeVariant;
		}
		FUnrealCanvasConversionKindDesc Mesh{ TEXT("mesh"), MoveTemp(MeshRecipe), TEXT("Meshes"), {} };
		for (const TCHAR* Extension : MeshConversionExtensions)
		{
			Mesh.Extensions.Add(Extension);
		}
		Mesh.Import = &UnrealCanvasCacheImportMesh;
		// A 92 MB GLB (1.5M triangles, three 4K textures) imported in 30 s on 16 cores.
		Mesh.DefaultSecondsPerMB = 0.33;
		Kinds.Add(MoveTemp(Mesh));
	}
	return Kinds;
}

void UUnrealCanvasAssetConversionCache::RegisterConversionKind(const FUnrealCanvasConversionKindDesc& Desc)
{
	TArray<FUnrealCanvasConversionKindDesc>& Kinds = GetConversionKinds();
	for (const FUnrealCanvasConversionKindDesc& K : Kinds)
	{
		if (K.Kind == Desc.Kind)
		{
			return;
		}
	}
	Kinds.Add(Desc);
}

const FUnrealCanvasConversionKindDesc* UUnrealCanvasAssetConversionCache::FindConversionKind(const FString& Kind)
{
	return GetConversionKinds().FindByPredicate(
		[&Kind](const FUnrealCanvasConversionKindDesc& K) { return K.Kind == Kind; });
}

const FUnrealCanvasConversionKindDesc* UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(const FString& Ext)
{
	const FString Lower = Ext.ToLower();
	return GetConversionKinds().FindByPredicate(
		[&Lower](const FUnrealCanvasConversionKindDesc& K) { return K.Extensions.Contains(Lower); });
}

/** A recipe token without its Substrate variant and version digits ("mesh3substrate" -> "mesh"). */
static FStringView RecipeWithoutVersion(FStringView Recipe)
{
	if (Recipe.EndsWith(SubstrateRecipeVariant, ESearchCase::CaseSensitive))
	{
		Recipe.LeftChopInline(FCString::Strlen(SubstrateRecipeVariant));
	}
	int32 End = Recipe.Len();
	while (End > 0 && FChar::IsDigit(Recipe[End - 1]))
	{
		--End;
	}
	return Recipe.Left(End);
}

const FUnrealCanvasConversionKindDesc* UUnrealCanvasAssetConversionCache::FindConversionKindForRecipe(const FString& Recipe)
{
	TArray<FUnrealCanvasConversionKindDesc>& Kinds = GetConversionKinds();
	if (const FUnrealCanvasConversionKindDesc* Exact = Kinds.FindByPredicate(
		[&Recipe](const FUnrealCanvasConversionKindDesc& K) { return K.Recipe == Recipe; }))
	{
		return Exact;
	}
	// An earlier version of a kind's recipe ("mesh1"), or its other Substrate variant, maps to the
	// same kind, so eviction and the source sweep find those entries in the kind's folder.
	const FStringView Name = RecipeWithoutVersion(Recipe);
	if (Name.IsEmpty())
	{
		return nullptr;
	}
	return Kinds.FindByPredicate([Name](const FUnrealCanvasConversionKindDesc& K)
	{
		return RecipeWithoutVersion(K.Recipe).Equals(Name, ESearchCase::CaseSensitive);
	});
}

TArray<FString> UUnrealCanvasAssetConversionCache::GetRegisteredKinds()
{
	TArray<FString> Kinds;
	for (const FUnrealCanvasConversionKindDesc& K : GetConversionKinds())
	{
		Kinds.Add(K.Kind);
	}
	return Kinds;
}

FString UUnrealCanvasAssetConversionCache::RecipeForKind(const FString& Kind)
{
	const FUnrealCanvasConversionKindDesc* Desc = FindConversionKind(Kind);
	return Desc ? Desc->Recipe : FString();
}

/** Read the on-disk package summary and mirror the linker's own version
 *  gate — WITHOUT the linker: a rejected load leaves a locked, partially
 *  loaded package behind, and reading the summary has no side effects. */
static bool IsPackageLoadableByThisEngine(const FString& LongPackageName)
{
	FString Filename;
	if (!FPackageName::DoesPackageExist(LongPackageName, &Filename))
	{
		return false;
	}
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Filename));
	if (!Reader)
	{
		return false;
	}
	FPackageFileSummary Summary;
	*Reader << Summary;
	if (Reader->IsError())
	{
		return false;
	}
	return FEngineVersion::Current().IsCompatibleWith(Summary.CompatibleWithEngineVersion);
}

bool UUnrealCanvasAssetConversionCache::ArtifactHashMatches(TArrayView64<const uint8> Bytes, const FString& Hash)
{
	if (!IsValidArtifactHash(Hash))
	{
		return false;
	}
	uint8 Digest[SHA256_DIGEST_LENGTH];
	SHA256(Bytes.GetData(), static_cast<size_t>(Bytes.Num()), Digest);
	return BytesToHexLower(Digest, SHA256_DIGEST_LENGTH) == Hash;
}

bool UUnrealCanvasAssetConversionCache::IsValidArtifactHash(const FString& Hash)
{
	if (Hash.Len() != 64)
	{
		return false;
	}
	for (const TCHAR C : Hash)
	{
		const bool bHex = (C >= '0' && C <= '9') || (C >= 'a' && C <= 'f');
		if (!bHex)
		{
			return false;
		}
	}
	return true;
}

bool UUnrealCanvasAssetConversionCache::IsUnderPendingImport(const FString& PackageName) const
{
	return PendingImports.ContainsByPredicate([&PackageName](const FPendingJob& Pending)
	{
		return PackageName.StartsWith(EntryFolder(Pending.Job.Hash, Pending.Job.Recipe) + TEXT("/"));
	});
}

FString UUnrealCanvasAssetConversionCache::EntryFolder(const FString& Hash, const FString& Recipe)
{
	// 12 hex chars (48 bits) is collision-safe at per-project-cache scale and
	// keeps package paths short; the manifest key retains the full hash.
	const FUnrealCanvasConversionKindDesc* Desc = FindConversionKindForRecipe(Recipe);
	const FString Family = Desc ? Desc->FamilyDir : TEXT("Other");
	return FString::Printf(TEXT("%s%s/%s_%s"), MountRoot, *Family, *Hash.Left(12), *Recipe);
}

FString UUnrealCanvasAssetConversionCache::EntryAssetName(const FString& Hash)
{
	// Deterministic name encodes the key: with no AssetUserData support on
	// UGaussianSplat, the name convention is the self-healing breadcrumb.
	return FString::Printf(TEXT("S_%s"), *Hash.Left(12));
}

void UUnrealCanvasAssetConversionCache::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UE::UnrealCanvas::Converter::IsConverterProcess())
	{
		// The converter only runs importers on the jobs it is given: no viewer asks it for anything, and the editor
		// that started it owns the mount, the entries and their dirty flags.
		return;
	}

	// Eager remount from the last session's storage root (when it still
	// exists): mounting long before the first load sidesteps the fresh-mount
	// load race entirely, and makes the session's first punch a warm hit.
	FString SavedRoot;
	if (GConfig->GetString(TEXT("UnrealCanvasAssetConversionCache"), TEXT("LastStorageRoot"), SavedRoot, GEditorPerProjectIni)
		&& !SavedRoot.IsEmpty() && IFileManager::Get().DirectoryExists(*(SavedRoot / TEXT("unreal-cache"))))
	{
		// Any file path under the root derives back to it (marker-based); use
		// the blobs dir, which the storage layout guarantees.
		EnsureMountForArtifact(SavedRoot / TEXT("blobs") / TEXT("probe"));
	}
	PumpHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UUnrealCanvasAssetConversionCache::TickPump), 0.05f);
	UE::UnrealCanvas::Converter::DeleteLeftoverImportCopies();

	/**
	 * Nothing under this mount is ever dirty, enforced for the whole session rather than at one moment.
	 *
	 * `ClearDirtyFlagsUnderMount` already ran once per import and was still not enough: a generated
	 * MATERIAL reached the user's "Select Content to Save" list, because Interchange is not finished
	 * with its dependency assets when the import task reports completion. Shader/material compilation
	 * lands later, dirties the package again, and the single sweep had already gone. Anything that
	 * dirties a cache package a millisecond after the import escapes a one-shot clear -- so the clear
	 * cannot be a moment, it has to be an invariant.
	 *
	 * `PackageMarkedDirtyEvent` is the only hook that sees every attempt: `MarkPackageDirty` broadcasts
	 * it AFTER setting the flag and does so even when the package was already dirty, so clearing here
	 * is both effective and idempotent. It is also a different delegate from the one `SetDirtyFlag`
	 * broadcasts, which is what keeps this from recursing into itself.
	 *
	 * The invariant is a property of the mount and needs no per-format knowledge: everything under
	 * <ConversionCacheMountRoot> is a derived artifact keyed by a content hash and reproducible from its source
	 * blob. Prompting a user to save one is asking them about a file they have never heard of, in a
	 * folder they cannot browse to -- and saying yes writes a redundant copy of something the cache
	 * already owns.
	 */
	DirtyGuardHandle = UPackage::PackageMarkedDirtyEvent.AddWeakLambda(this,
		[this](UPackage* Package, bool /*bWasDirty*/)
		{
			if (!bImportInProgress && Package != nullptr && Package->IsDirty() && Package->GetName().StartsWith(MountRoot)
				&& !IsUnderPendingImport(Package->GetName()))
			{
				Package->SetDirtyFlag(false);
			}
		});
	UE_LOGF(LogUnrealCanvasAssetCache, Log, "Initialized: mount pending first artifact (root derives from artifact paths)");
}

void UUnrealCanvasAssetConversionCache::Deinitialize()
{
	// Stopped first, so the jobs it held settle below as unconverted and release their claims. A converter that has not
	// gone may still write into its jobs' folders: they keep their claims, which go stale and are reclaimed.
	const bool bConverterStillRunning = Converter && !Converter->Shutdown();
	Converter.Reset();
	// A converted job's packages still loading would lose their files to the claim release below.
	if (PendingImports.ContainsByPredicate([](const FPendingJob& Pending)
		{
			return Pending.ConverterJob && Pending.ConverterJob->bConverted && Pending.ConverterJob->LoadsPending > 0;
		}))
	{
		FlushAsyncLoading();
	}
	if (PumpHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PumpHandle);
		PumpHandle.Reset();
	}
	if (DirtyGuardHandle.IsValid())
	{
		UPackage::PackageMarkedDirtyEvent.Remove(DirtyGuardHandle);
		DirtyGuardHandle.Reset();
	}
	// Editor subsystems deinitialize before UEngine::PreExit, where Interchange
	// finishes the imports still running. Keep what their callbacks use alive,
	// and keep the mount, so those imports still create their packages under a
	// mounted root. Releasing their claims is safe: only Finish saves, and the
	// pump that calls it is gone, so this editor writes nothing more into the
	// folders another editor may now claim.
	bool bImportsStillRunning = false;
	for (FPendingJob& Pending : PendingImports)
	{
		if (!Pending.Import.IsDone())
		{
			bImportsStillRunning = true;
			if (Pending.Import.Abandon)
			{
				Pending.Import.Abandon();
			}
		}
		if (!(Pending.ConverterJob && bConverterStillRunning))
		{
			ReleaseClaim(Pending.EntryDiskDir);
		}
	}
	PendingImports.Empty();
	if (bMounted && !bImportsStillRunning)
	{
		FPackageName::UnRegisterMountPoint(MountRoot, CurrentDiskRoot);
		bMounted = false;
	}
	Super::Deinitialize();
}

UUnrealCanvasAssetConversionCache::EResolve UUnrealCanvasAssetConversionCache::ResolveOrEnqueue(
	const FString& Kind, const FString& FilePath, const FString& Hash, FSoftObjectPath& OutPrimary)
{
	const FString Recipe = RecipeForKind(Kind);
	if (Recipe.IsEmpty() || !IsValidArtifactHash(Hash))
	{
		return EResolve::Rejected;
	}
	EnsureMountForArtifact(FilePath);
	if (!bMounted)
	{
		// Storage root unknown — nowhere to cache or import to, and no job to
		// ever broadcast OnEntryReady: the caller must not wait.
		return EResolve::Rejected;
	}
	const FString Key = MakeKey(Hash, Recipe);

	if (const FUnrealCanvasCacheEntry* Entry = Entries.Find(Key))
	{
		const FString PackageName = FSoftObjectPath(Entry->Primary).GetLongPackageName();
		if (!FPackageName::DoesPackageExist(PackageName))
		{
			// entry.json says yes, disk says no (another user's eviction,
			// partial delete): drop the entry and regenerate below.
			UE_LOGF(LogUnrealCanvasAssetCache, Log, "Entry %ls lost its package (%ls) — regenerating.", *Key, *PackageName);
			Entries.Remove(Key);
		}
		else if (!IsPackageLoadableByThisEngine(PackageName))
		{
			// Saved by a NEWER engine (shared cache, e.g. //Fortnite/Main vs
			// Partner-VP-5.8). Drop BEFORE any load attempt: a failed load
			// leaves a locked partially-loaded package that blocks both the
			// file delete and the re-import's save — the cache could never
			// converge to this engine's version once that happened.
			UE_LOGF(LogUnrealCanvasAssetCache, Warning,
				"Entry %ls was saved by a newer engine — regenerating at this version.", *Key);
			DeleteEntryFiles(*Entry);
			Entries.Remove(Key);
		}
		else
		{
			// LRU touch — session-local only (entry.json stays immutable so
			// concurrent editors never contend on shared files).
			Entries[Key].LastAccessAt = FDateTime::UtcNow().ToUnixTimestamp();
			OutPrimary = FSoftObjectPath(Entry->Primary);
			return EResolve::Hit;
		}
	}

	FString CachedPath;
	const FString Status = EnqueueConvert(Kind, FilePath, Hash, /*bUrgent*/ true, CachedPath);
	if (Status == TEXT("cached"))
	{
		// Raced our own miss (entry rescanned between checks): serve it.
		OutPrimary = FSoftObjectPath(CachedPath);
		return EResolve::Hit;
	}
	if (Status == TEXT("importing") || Status == TEXT("queued"))
	{
		return EResolve::Pending;
	}
	// "missing-file" etc.: no job queued, no broadcast coming — say so
	// instead of letting the caller wait on OnEntryReady forever.
	UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Urgent conversion rejected (%ls) for %ls (%ls)", *Status, *Key, *FilePath);
	return EResolve::Rejected;
}

FString UUnrealCanvasAssetConversionCache::EnqueueConvert(
	const FString& Kind, const FString& FilePath, const FString& Hash, bool bUrgent, FString& OutAssetPath)
{
	const FString Recipe = RecipeForKind(Kind);
	if (Recipe.IsEmpty())
	{
		return TEXT("unsupported");
	}
	if (!IsValidArtifactHash(Hash))
	{
		return TEXT("bad-hash");
	}
	EnsureMountForArtifact(FilePath);
	if (!bMounted)
	{
		return TEXT("no-storage-root");
	}
	const FString Key = MakeKey(Hash, Recipe);

	if (const FUnrealCanvasCacheEntry* Entry = Entries.Find(Key))
	{
		// Same staleness guard as ResolveOrEnqueue: another editor's eviction
		// deletes the folder but not this session's map entry — reporting
		// "cached" for a ghost would lie to the web caller indefinitely.
		if (FPackageName::DoesPackageExist(FSoftObjectPath(Entry->Primary).GetLongPackageName()))
		{
			OutAssetPath = Entry->Primary;
			return TEXT("cached");
		}
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Entry %ls lost its package — regenerating.", *Key);
		Entries.Remove(Key);
	}
	if (QueuedOrInFlight.Contains(Key))
	{
		// A punch miss may upgrade an already-queued background job, or one the converter has yet to take.
		if (bUrgent)
		{
			for (int32 i = 0; i < Queue.Num(); ++i)
			{
				if (Queue[i].Key == Key && !Queue[i].bUrgent)
				{
					FJob Job = Queue[i];
					Job.bUrgent = true;
					Queue.RemoveAt(i);
					Queue.Insert(Job, 0);
					break;
				}
			}
			for (FPendingJob& Pending : PendingImports)
			{
				if (Pending.Job.Key == Key && Pending.ConverterJob && Converter)
				{
					Converter->Promote(*Pending.ConverterJob);
					Pending.Job.bUrgent = true;
				}
			}
		}
		return TEXT("importing");
	}
	if (!FPaths::FileExists(FilePath))
	{
		return TEXT("missing-file");
	}

	FJob Job;
	Job.Key = Key;
	Job.Kind = Kind;
	Job.FilePath = FilePath;
	Job.Hash = Hash;
	Job.Recipe = Recipe;
	Job.SourceBytes = FMath::Max<int64>(0, IFileManager::Get().FileSize(*FilePath));
	Job.bUrgent = bUrgent;
	QueuedOrInFlight.Add(Key);
	if (bUrgent)
	{
		Queue.Insert(Job, 0);
	}
	else
	{
		Queue.Add(Job);
	}
	return TEXT("queued");
}

bool UUnrealCanvasAssetConversionCache::TickPump(float /*DeltaSeconds*/)
{
	// Imports still running: keep each claim fresh, so no other editor takes
	// the folder over, and finish one that has run since.
	const double PumpNow = FPlatformTime::Seconds();
	for (FPendingJob& Pending : PendingImports)
	{
		if (PumpNow - Pending.LastClaimTouch > ClaimFreshSeconds / 10)
		{
			TouchClaim(Pending.EntryDiskDir);
			Pending.LastClaimTouch = PumpNow;
		}
	}
	const int32 DoneIdx = PendingImports.IndexOfByPredicate([](const FPendingJob& Pending) { return Pending.Import.IsDone(); });
	if (DoneIdx != INDEX_NONE)
	{
		FPendingJob Done = MoveTemp(PendingImports[DoneIdx]);
		PendingImports.RemoveAt(DoneIdx);
		if (Done.ConverterJob && Done.ConverterJob->bConvertInEditor)
		{
			// What the converter could not convert, the editor imports itself, as it did before the converter. A fresh
			// claim: whatever the converter left in the folder goes with this one.
			UE_LOGF(LogUnrealCanvasAssetCache, Log, "The converter did not convert %ls; importing it in the editor.", *Done.Job.Key);
			ReleaseClaim(Done.EntryDiskDir);
			FJob Retry = Done.Job;
			Retry.bInEditor = true;
			if (Retry.bUrgent)
			{
				Queue.Insert(Retry, 0);
			}
			else
			{
				Queue.Add(Retry);
			}
			return true;
		}
		if (Done.ConverterJob && Done.ConverterJob->bEndedConverter)
		{
			KeysTheConverterEndedOn.Add(Done.Job.Key);
		}
		TArray<FString> Siblings;
		FString Error;
		UObject* Primary = nullptr;
		{
			TGuardValue<bool> ImportGuard(bImportInProgress, true);
			Primary = Done.Import.Finish(Siblings, Error);
		}
		if (!Primary && Done.ConverterJob && Done.ConverterJob->bLoadFailed)
		{
			// What the failed load left resident would block deleting the folder below, and the next conversion's save.
			PurgeResidentCachePackages(Done.ConverterJob->Result.Primary, Done.ConverterJob->Result.Siblings);
		}
		if (FinishJob(Done.Job, Done.EntryDiskDir, Primary, MoveTemp(Siblings), MoveTemp(Error)))
		{
			// The converter's own import time: the wait for it to start, or for jobs ahead, says nothing about imports.
			RecordImportTime(Done.Job, Done.ConverterJob ? Done.ConverterJob->Result.Seconds : FPlatformTime::Seconds() - Done.StartedAt);
		}
		QueuedOrInFlight.Remove(Done.Job.Key);
		LastImportEndTime = FPlatformTime::Seconds();
		return true;
	}

	if (Queue.Num() == 0)
	{
		return true;
	}

	// First RUNNABLE job — claim-deferred jobs (NotBefore in the future) wait
	// in place without starving whatever sits behind them.
	const double NowSeconds = FPlatformTime::Seconds();
	int32 RunIdx = INDEX_NONE;
	for (int32 i = 0; i < Queue.Num(); ++i)
	{
		if (Queue[i].NotBefore <= NowSeconds)
		{
			RunIdx = i;
			break;
		}
	}
	if (RunIdx == INDEX_NONE)
	{
		return true; // everything is waiting out another editor's claim
	}

	const bool bUrgent = Queue[RunIdx].bUrgent;
	// Background imports run one at a time, gap-paced from the last one's end.
	// A punch miss does not wait for them: Interchange runs it alongside.
	if (!bUrgent && !PendingImports.IsEmpty())
	{
		return true;
	}
	const double GapSeconds = FMath::Max(0, CVarUnrealCanvasCacheImportGapMs.GetValueOnGameThread()) / 1000.0;
	if (!bUrgent && (NowSeconds - LastImportEndTime) < GapSeconds)
	{
		return true;
	}

	const FJob Job = Queue[RunIdx];
	Queue.RemoveAt(RunIdx);
	RunJob(Job);
	LastImportEndTime = FPlatformTime::Seconds();
	return true;
}

void UUnrealCanvasAssetConversionCache::RunJob(const FJob& Job)
{
	// A claim-deferred job goes BACK on the queue and must keep its dedup
	// marker, or a second ConvertArtifact for the key would enqueue a twin.
	// So does a job whose import is still running.
	bool bDeferred = false;
	ON_SCOPE_EXIT
	{
		if (!bDeferred)
		{
			QueuedOrInFlight.Remove(Job.Key);
		}
	};

	// Raced with another enqueue path that already completed. Same staleness
	// guard as every other entry-trust site: a shared-volume eviction can
	// delete the package after this job was queued.
	if (const FUnrealCanvasCacheEntry* Existing = Entries.Find(Job.Key))
	{
		if (FPackageName::DoesPackageExist(FSoftObjectPath(Existing->Primary).GetLongPackageName()))
		{
			OnEntryReady.Broadcast(Job.Key, true, FSoftObjectPath(Existing->Primary));
			return;
		}
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Entry %ls lost its package — regenerating.", *Job.Key);
		Entries.Remove(Job.Key);
	}

	const FString Folder = EntryFolder(Job.Hash, Job.Recipe);
	const FString AssetName = EntryAssetName(Job.Hash);
	const FUnrealCanvasConversionKindDesc* KindDesc = FindConversionKind(Job.Kind);

	// Cross-editor same-key claim. Two editors sharing one storage root can
	// both miss on the same artifact; without a claim they import into the
	// SAME entry folder concurrently (interleaved package writes, torn
	// entry.json). The entry folder itself is the claim: leaf directory
	// creation is atomic on every filesystem we mount, so exactly one editor
	// proceeds. The loser polls — adopt when the winner's entry.json appears
	// (it is written LAST, so its presence means complete), steal when the
	// folder goes stale without one (crashed or killed writer).
	FString EntryDiskDir;
	if (KindDesc)
	{
		IFileManager& FM = IFileManager::Get();
		EntryDiskDir = CurrentDiskRoot / KindDesc->FamilyDir
			/ FString::Printf(TEXT("%s_%s"), *Job.Hash.Left(12), *Job.Recipe);
		// The claim primitive is a directory RENAME onto the entry path.
		// Directory CREATION cannot claim on Windows — the platform layer
		// reports success for a directory that already exists, which silently
		// disabled every contested branch below when this first shipped as
		// MakeDirectory (caught by the two-editor live test). The staging dir
		// carries a marker FILE before the rename because POSIX rename(2)
		// atomically REPLACES an empty target directory instead of failing —
		// a freshly-claimed folder must never have the replaceable-empty
		// shape, or two editors racing on a POSIX/SMB mount could both win.
		// Windows MoveFileW fails on any existing target either way.
		auto TryClaim = [&FM, &EntryDiskDir]() -> bool
		{
			const FString Staging = EntryDiskDir + TEXT(".claim-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			FM.MakeDirectory(*Staging, /*Tree*/ true);
			FFileHelper::SaveStringToFile(TEXT("claim"), *(Staging / UE::UnrealCanvas::ExternalNames::ConversionCacheClaimFileName));
			const bool bWon = FM.Move(*EntryDiskDir, *Staging, /*Replace*/ false,
				/*EvenIfReadOnly*/ false, /*Attributes*/ false, /*bDoNotRetryOrError*/ true);
			if (!bWon)
			{
				FM.DeleteDirectory(*Staging, /*RequireExists*/ false, /*Tree*/ true);
			}
			return bWon;
		};
		if (!TryClaim())
		{
			if (FM.FileExists(*(EntryDiskDir / TEXT("entry.json"))))
			{
				// Another editor finished this key. Adopt its result — the
				// rescan also picks up anything else that landed since mount.
				ScanEntries();
				if (const FUnrealCanvasCacheEntry* Adopted = Entries.Find(Job.Key))
				{
					if (FPackageName::DoesPackageExist(FSoftObjectPath(Adopted->Primary).GetLongPackageName()))
					{
						UE_LOGF(LogUnrealCanvasAssetCache, Log, "Adopting %ls — imported by another editor on this storage root.", *Job.Key);
						OnEntryReady.Broadcast(Job.Key, true, FSoftObjectPath(Adopted->Primary));
						return;
					}
				}
				// entry.json exists but didn't survive scan validation, or its
				// package is missing — unusable; fall through to the steal.
			}
			else
			{
				// No completion marker: fresh mtime = live import elsewhere
				// (imports keep touching the folder as packages land).
				const double AgeSeconds =
					(FDateTime::UtcNow() - FM.GetTimeStamp(*EntryDiskDir)).GetTotalSeconds();
				if (AgeSeconds < ClaimFreshSeconds)
				{
					// Requeue PRESERVING priority: urgent jobs re-enter at the
					// front (the queue's documented invariant), or a punch-miss
					// deferred once would wait out every background job ahead
					// of it — each one gap-paced — before its next poll.
					FJob Deferred = Job;
					Deferred.NotBefore = FPlatformTime::Seconds() + 2.0;
					if (Deferred.bUrgent)
					{
						Queue.Insert(Deferred, 0);
					}
					else
					{
						Queue.Add(Deferred);
					}
					bDeferred = true;
					UE_LOGF(LogUnrealCanvasAssetCache, Verbose, "Deferring %ls — another editor holds the claim (age %.0fs).", *Job.Key, AgeSeconds);
					return;
				}
			}
			UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Reclaiming stale entry folder for %ls (abandoned by a previous writer).", *Job.Key);
			FM.DeleteDirectory(*EntryDiskDir, /*RequireExists*/ false, /*Tree*/ true);
			if (!TryClaim())
			{
				// Another editor re-claimed in the deletion window — back to
				// polling; its import (or ITS eventual staleness) resolves us.
				FJob Deferred = Job;
				Deferred.NotBefore = FPlatformTime::Seconds() + 2.0;
				if (Deferred.bUrgent)
				{
					Queue.Insert(Deferred, 0);
				}
				else
				{
					Queue.Add(Deferred);
				}
				bDeferred = true;
				return;
			}
		}
	}

	if (KeysTheConverterEndedOn.Contains(Job.Key))
	{
		// Checked once the claim is held, after adopting what another editor converted. The file may be what ended the
		// converter: importing it again, in the editor above all, could end the editor.
		UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Not converting %ls: the converter ended while converting it earlier in this session.", *Job.Key);
		ReleaseClaim(EntryDiskDir);
		OnEntryReady.Broadcast(Job.Key, false, FSoftObjectPath());
		return;
	}

	const double StartedAt = FPlatformTime::Seconds();
	if (KindDesc && KindDesc->Import && !Job.bInEditor)
	{
		if (const TSharedPtr<FUnrealCanvasConverterJob> Converting = SubmitToConverter(Job, Folder, AssetName))
		{
			// Keep the claim and the dedup marker, as for an import still running in the editor.
			UE_LOGF(LogUnrealCanvasAssetCache, Verbose, "Converting %ls in the converter process.", *Job.Key);
			PendingImports.Add({ Job, EntryDiskDir, StartedAt, MakeConverterImport(Converting.ToSharedRef(), Converter), StartedAt, Converting });
			bDeferred = true;
			return;
		}
	}

	FString Error;
	UObject* Primary = nullptr;
	TArray<FString> Siblings;
	FUnrealCanvasPendingImport Pending;
	if (KindDesc && KindDesc->Import)
	{
		TGuardValue<bool> ImportGuard(bImportInProgress, true);
		Primary = KindDesc->Import(Job.FilePath, Folder, AssetName, Siblings, Error, Pending);
	}
	else
	{
		Error = FString::Printf(TEXT("Kind '%s' has no registered importer"), *Job.Kind);
	}

	if (Pending.IsDone && Pending.Finish)
	{
		// Keep the claim and the dedup marker; TickPump finishes the job once
		// the import has run.
		UE_LOGF(LogUnrealCanvasAssetCache, Verbose, "Import of %ls runs in the background; finishing it when it has run.", *Job.Key);
		PendingImports.Add({ Job, EntryDiskDir, FPlatformTime::Seconds(), MoveTemp(Pending), StartedAt });
		bDeferred = true;
		return;
	}
	if (FinishJob(Job, EntryDiskDir, Primary, MoveTemp(Siblings), MoveTemp(Error)))
	{
		RecordImportTime(Job, FPlatformTime::Seconds() - StartedAt);
	}
}

TSharedPtr<FUnrealCanvasConverterJob> UUnrealCanvasAssetConversionCache::SubmitToConverter(const FJob& Job, const FString& Folder, const FString& AssetName)
{
	// A commandlet (the converter among them) holds no editor frames to keep.
	if (!CVarUnrealCanvasCacheConvertInSeparateProcess.GetValueOnGameThread() || IsRunningCommandlet())
	{
		return nullptr;
	}
	if (!Converter)
	{
		Converter = MakeShared<FUnrealCanvasConverterProcess>();
	}
	UE::UnrealCanvas::Converter::FJobSpec Spec;
	Spec.Kind = Job.Kind;
	Spec.FilePath = Job.FilePath;
	Spec.Hash = Job.Hash;
	Spec.Folder = Folder;
	Spec.AssetName = AssetName;
	Spec.DiskRoot = CurrentDiskRoot;
	// Far beyond any import the estimate expects: past it the converter is stuck, and the editor stops it.
	const double MaxSeconds = FMath::Max(600.0, 20.0 * EstimateImportSeconds(Job.Kind, Job.SourceBytes));
	return Converter->Submit(Spec, Job.Key, Job.bUrgent, MaxSeconds);
}

bool UUnrealCanvasAssetConversionCache::FinishJob(const FJob& Job, const FString& EntryDiskDir, UObject* Primary, TArray<FString> Siblings, FString Error)
{
	// The cache owns saving its own packages; the editor must never think it does.
	//
	// This is not tidiness. An importer leaves some of what it creates DIRTY (Interchange's
	// generated materials, in the case that found this), and a dirty package is picked up by the
	// editor's auto-saver, written into Saved/Autosaves, and recorded in PackageRestoreData.json.
	// The next launch after any unclean exit then opens the package-restore prompt -- a MODAL
	// dialog, so under -RenderOffScreen it is invisible, blocks the game thread before the ticker
	// runs, and the editor accepts MCP sockets forever without answering one. That cost a day: the
	// harness force-kills the editor by design, so every mesh preview armed a trap that the next
	// launch sprang.
	//
	// Cleared here rather than in each importer because the failure is a property of the mount, not
	// of any one format: anything under <ConversionCacheMountRoot> is a derived artifact keyed by content hash,
	// reproducible from its source blob, and worth nothing to recover.
	ClearDirtyFlagsUnderMount([this](const FString& PackageName) { return IsUnderPendingImport(PackageName); });

	// Importer-quirk gate: a FAILED import can still hand back a non-null
	// object (task-reported half-created asset, registry fallback) whose
	// package never saved. Caching it would serve a ghost entry — 0 bytes on
	// disk, entry.json claiming an asset that does not exist (observed live
	// with a corrupt .ply). Disk is the truth: no package file, no entry.
	if (Primary && !FPackageName::DoesPackageExist(Primary->GetPackage()->GetName()))
	{
		Error = FString::Printf(TEXT("importer returned '%s' but its package never reached disk"), *Primary->GetName());
		Primary = nullptr;
	}

	if (!Primary)
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Conversion failed for %ls (%ls): %ls", *Job.Key, *Job.FilePath, *Error);
		// Release the claim: a leftover claimed-but-empty folder would make
		// every other editor wait out the freshness window for an import that
		// already failed. Only when no entry.json landed — never a real entry.
		ReleaseClaim(EntryDiskDir);
		OnEntryReady.Broadcast(Job.Key, false, FSoftObjectPath());
		return false;
	}

	FUnrealCanvasCacheEntry Entry;
	Entry.Primary = Primary->GetPathName();
	Entry.Siblings = MoveTemp(Siblings);
	Entry.SourceFile = Job.FilePath;
	Entry.SourceHash = Job.Hash;
	Entry.Recipe = Job.Recipe;
	Entry.EngineVersion = FEngineVersion::Current().ToString();
	Entry.CreatedAt = FDateTime::UtcNow().ToUnixTimestamp();
	Entry.LastAccessAt = Entry.CreatedAt;
	Entry.SizeBytes = DiskSizeOfPackageFolder(EntryFolder(Job.Hash, Job.Recipe));
	Entries.Add(Job.Key, Entry);
	// entry.json is written LAST: its presence is what makes the entry visible
	// to other editors' scans, so a half-finished import can never be adopted.
	WriteEntryFile(Job.Key, Entry);
	EnforceSizeCap();

	UE_LOGF(LogUnrealCanvasAssetCache, Log, "Cached %ls -> %ls (%.1f MB)", *Job.Key, *Entry.Primary, Entry.SizeBytes / (1024.0 * 1024.0));
	OnEntryReady.Broadcast(Job.Key, true, FSoftObjectPath(Entry.Primary));
	return true;
}

void UUnrealCanvasAssetConversionCache::RecordImportTime(const FJob& Job, double Seconds)
{
	const double MB = Job.SourceBytes / (1024.0 * 1024.0);
	if (MB <= 0.0 || Seconds <= 0.0)
	{
		return;
	}
	const double Sample = Seconds / MB;
	// Half from the latest import: a machine's speed shows after one, and settles over a few.
	double& Average = SecondsPerMBByKind.FindOrAdd(Job.Kind, Sample);
	Average = 0.5 * (Average + Sample);
}

double UUnrealCanvasAssetConversionCache::EstimateImportSeconds(const FString& Kind, int64 SourceBytes) const
{
	double SecondsPerMB = 0.0;
	if (const double* Timed = SecondsPerMBByKind.Find(Kind))
	{
		SecondsPerMB = *Timed;
	}
	else if (const FUnrealCanvasConversionKindDesc* Desc = FindConversionKind(Kind))
	{
		SecondsPerMB = Desc->DefaultSecondsPerMB;
	}
	return SecondsPerMB * SourceBytes / (1024.0 * 1024.0);
}

FUnrealCanvasConversionProgress UUnrealCanvasAssetConversionCache::GetConversionProgress(const FString& Kind, const FString& Hash) const
{
	FUnrealCanvasConversionProgress Progress;
	const FString Recipe = RecipeForKind(Kind);
	if (Recipe.IsEmpty() || !IsValidArtifactHash(Hash))
	{
		return Progress;
	}
	const FString Key = MakeKey(Hash, Recipe);
	// The same staleness guard as every other entry-trust site: another editor's eviction deletes the package but not
	// this session's entry, and the next resolve converts it again.
	if (const FUnrealCanvasCacheEntry* Entry = Entries.Find(Key))
	{
		if (FPackageName::DoesPackageExist(FSoftObjectPath(Entry->Primary).GetLongPackageName()))
		{
			Progress.Stage = FUnrealCanvasConversionProgress::EStage::Cached;
			return Progress;
		}
	}
	for (const FPendingJob& Pending : PendingImports)
	{
		if (Pending.Job.Key != Key)
		{
			continue;
		}
		Progress.EstimatedSeconds = EstimateImportSeconds(Kind, Pending.Job.SourceBytes);
		const FUnrealCanvasConverterJob* Converting = Pending.ConverterJob.Get();
		if (Converting && !Converting->IsSettled() && Converting->TakenAt == 0.0)
		{
			// Handed to the converter, which is starting or converting the jobs sent before it.
			Progress.Stage = FUnrealCanvasConversionProgress::EStage::Queued;
			Progress.Ahead = Algo::CountIf(PendingImports, [Converting](const FPendingJob& Other)
			{
				return Other.ConverterJob && !Other.ConverterJob->IsSettled() && Other.ConverterJob->Name < Converting->Name;
			});
			return Progress;
		}
		Progress.Stage = FUnrealCanvasConversionProgress::EStage::Importing;
		Progress.ElapsedSeconds = FPlatformTime::Seconds() - (Converting ? Converting->TakenAt : Pending.StartedAt);
		return Progress;
	}
	for (int32 Index = 0; Index < Queue.Num(); ++Index)
	{
		if (Queue[Index].Key == Key)
		{
			Progress.Stage = FUnrealCanvasConversionProgress::EStage::Queued;
			// A background job also waits for the imports already running; an urgent one runs alongside them.
			Progress.Ahead = Index + (Queue[Index].bUrgent ? 0 : PendingImports.Num());
			Progress.EstimatedSeconds = EstimateImportSeconds(Kind, Queue[Index].SourceBytes);
			return Progress;
		}
	}
	return Progress;
}

/** Saves an import's packages. The importers save them here rather than through
 *  the import task, so the save can skip validate-on-save: <ConversionCacheMountRoot>
 *  belongs to no asset-referencing domain (a plugin cannot add one), so Asset
 *  Reference Restrictions, where a project enables it, fails every reference
 *  between cache assets, ensures, and opens the Message Log over the editor.
 *  The scope covers only this call, so no other save skips validation. The
 *  cache is never cooked, and promotion copies into project content, whose
 *  saves validate as usual. */
static void SaveCachePackages(const TArray<UObject*>& Objects)
{
	TArray<UPackage*> Packages;
	for (UObject* Obj : Objects)
	{
		// Also a clean package that never reached disk: nothing obliges an importer to mark what it
		// creates dirty, and an entry must not reference a package it does not have.
		UPackage* Package = Obj ? Obj->GetPackage() : nullptr;
		if (Package && (Package->IsDirty() || !FPackageName::DoesPackageExist(Package->GetName())))
		{
			Packages.AddUnique(Package);
		}
	}
	if (!Packages.IsEmpty())
	{
		FScopedDisableValidateOnSave NoValidateOnSave;
		UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/false);
		// Saving one package can change another already saved (a Nanite mesh's
		// thumbnail sets a usage flag on its material), so save those again.
		Packages.RemoveAll([](const UPackage* Package) { return !Package->IsDirty(); });
		if (!Packages.IsEmpty())
		{
			UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/true);
		}
	}
}

#if UNREALCANVAS_HAS_GSPLAT
static UObject* UnrealCanvasCacheImportSplat(
	const FString& FilePath, const FString& DestFolder, const FString& AssetName, FString& OutError)
{
	if (!FPaths::FileExists(FilePath))
	{
		OutError = FString::Printf(TEXT("File not found: %s"), *FilePath);
		return nullptr;
	}
	const FString Ext = FPaths::GetExtension(FilePath).ToLower();
	if (Ext != TEXT("ply") && Ext != TEXT("spz"))
	{
		OutError = FString::Printf(TEXT("Unsupported splat extension .%s (need binary .ply or .spz)"), *Ext);
		return nullptr;
	}

	FModuleManager::Get().LoadModule(TEXT("GaussianSplat"));
	FModuleManager::Get().LoadModule(TEXT("GaussianSplatEditor"));

	// Folder materialization: SavePackage refuses when the on-disk directory
	// is missing, and the Content Browser hides folders with no disk presence.
	IAssetRegistry& AssetRegistry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	if (!AssetRegistry.PathExists(DestFolder))
	{
		const FString FolderDiskPath = FPaths::ConvertRelativePathToFull(
			FPackageName::LongPackageNameToFilename(DestFolder + TEXT("/")));
		if (!FolderDiskPath.IsEmpty() && !IFileManager::Get().DirectoryExists(*FolderDiskPath))
		{
			IFileManager::Get().MakeDirectory(*FolderDiskPath, /*Tree=*/true);
		}
		AssetRegistry.AddPath(DestFolder);
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");

	TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
	Task->Filename = FilePath;
	Task->DestinationPath = DestFolder;
	Task->DestinationName = AssetName;
	Task->bAutomated = true;
	Task->bReplaceExisting = true;
	Task->bSave = false; // SaveCachePackages below

	TArray<UAssetImportTask*> Tasks;
	Tasks.Add(Task.Get());
	{
		// Cache imports are background work: suppress the modal slow-task
		// progress dialog (bAutomated only silences the async notification).
		TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		AssetToolsModule.Get().ImportAssetTasks(Tasks);
	}
	SaveCachePackages(Task->GetObjects());

	UObject* SplatAsset = nullptr;
	for (UObject* Obj : Task->GetObjects())
	{
		if (Obj && Obj->IsA<UGaussianSplat>())
		{
			SplatAsset = Obj;
			break;
		}
	}
	if (!SplatAsset)
	{
		// ImportAssetTasks sometimes reports an existing asset on replace
		// instead of re-emitting it in GetObjects(). Registry fallback at the
		// deterministic path.
		const FString ObjectPath = FString::Printf(TEXT("%s/%s.%s"), *DestFolder, *AssetName, *AssetName);
		const FAssetData Data = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
		if (Data.IsValid())
		{
			SplatAsset = Data.GetAsset();
		}
	}
	if (!SplatAsset)
	{
		OutError = FString::Printf(
			TEXT("GaussianSplatFactory produced no asset for %s (format/splat-count limits? See Output Log)."), *FilePath);
	}
	return SplatAsset;
}
#endif // UNREALCANVAS_HAS_GSPLAT

static UObject* FinishCacheMeshImport(const UAssetImportTask& Task, const FString& FilePath, const FString& ImportedCopy,
	const FString& DestFolder, TArray<FString>& OutSiblings, FString& OutError);

/** What a finished import into DestFolder made: what its task reports and every asset in the folder. The task does
 *  not report everything: when a texture's virtual texturing does not match its material's sampler, Interchange's
 *  material factory duplicates it into a new "<texture>_nonVT" (or "_VT") package and points the material at the
 *  copy. */
static TArray<UObject*> CollectImportedAssets(const UAssetImportTask& Task, const FString& DestFolder)
{
	TArray<UObject*> Created = Task.GetObjects();
	const FString FolderPrefix = DestFolder + TEXT("/");
	for (TObjectIterator<UPackage> It; It; ++It)
	{
		if (It->GetName().StartsWith(FolderPrefix) && !It->HasAnyFlags(RF_Transient))
		{
			UObject* Asset = It->FindAssetInPackage();
			if (IsValid(Asset))
			{
				Created.AddUnique(Asset);
			}
		}
	}
	return Created;
}

/** The assets of a finished import, once nothing among them still builds (an async mesh or texture build). */
struct FUnrealCanvasImportedAssets
{
	bool bCollected = false;
	TArray<TWeakObjectPtr<UObject>> Assets;

	bool IsAnyBuilding() const
	{
		return Assets.ContainsByPredicate([](const TWeakObjectPtr<UObject>& Weak)
		{
			const IInterface_AsyncCompilation* Compiling = Cast<IInterface_AsyncCompilation>(Weak.Get());
			return Compiling && Compiling->IsCompiling();
		});
	}
};

static UObject* UnrealCanvasCacheImportMesh(
	const FString& FilePath, const FString& DestFolder, const FString& /*AssetName*/,
	TArray<FString>& OutSiblings, FString& OutError, FUnrealCanvasPendingImport& OutPending)
{
	if (!FPaths::FileExists(FilePath))
	{
		OutError = FString::Printf(TEXT("File not found: %s"), *FilePath);
		return nullptr;
	}
	if (!MakeArrayView(MeshConversionExtensions).Contains(FPaths::GetExtension(FilePath).ToLower()))
	{
		OutError = FString::Printf(TEXT("Unsupported mesh extension .%s"), *FPaths::GetExtension(FilePath));
		return nullptr;
	}

	IAssetRegistry& AssetRegistry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	if (!AssetRegistry.PathExists(DestFolder))
	{
		const FString FolderDiskPath = FPaths::ConvertRelativePathToFull(
			FPackageName::LongPackageNameToFilename(DestFolder + TEXT("/")));
		if (!FolderDiskPath.IsEmpty() && !IFileManager::Get().DirectoryExists(*FolderDiskPath))
		{
			IFileManager::Get().MakeDirectory(*FolderDiskPath, /*Tree=*/true);
		}
		AssetRegistry.AddPath(DestFolder);
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");

	// Automated Interchange import, RAW: no recenter/sanitize — the cache
	// serves ground truth; presentation transforms belong to promotion. No
	// DestinationName either: Interchange derives names (and may nest a
	// subfolder); the entry FOLDER is the identity, names inside are free.
	// Interchange writes beside the file it imports (an FBX's embedded textures go
	// to <name>.fbm), and the artifact's folder is Unreal Canvas storage: import a copy,
	// under the same name so assets are named alike, from a temporary folder.
	const FString TempDir = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(),
		*FString::Printf(TEXT("%s%u_"), ImportCopyFolderPrefix, FPlatformProcess::GetCurrentProcessId()));
	const FString TempFilePath = TempDir / FPaths::GetCleanFilename(FilePath);
	if (!IFileManager::Get().MakeDirectory(*TempDir, /*Tree=*/true) || IFileManager::Get().Copy(*TempFilePath, *FilePath) != COPY_OK)
	{
		IFileManager::Get().DeleteDirectory(*TempDir, /*RequireExists=*/false, /*Tree=*/true);
		OutError = FString::Printf(TEXT("Could not copy %s to a temporary folder to import it."), *FilePath);
		return nullptr;
	}

	TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
	Task->Filename = TempFilePath;
	Task->DestinationPath = DestFolder;
	Task->bAutomated = true;
	Task->bReplaceExisting = true;
	Task->bSave = false; // SaveCachePackages below
	// A sync Interchange import waits on the game thread; the editor would stop
	// ticking for the whole import. The converter (a commandlet) has nothing
	// else to run, and a sync import needs nothing ticked to finish.
	Task->bAsync = !IsRunningCommandlet();

	TArray<UAssetImportTask*> Tasks;
	Tasks.Add(Task.Get());
	{
		// Same rationale as ImportSplat: no modal progress for background work.
		TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		AssetToolsModule.Get().ImportAssetTasks(Tasks);
	}

	if (!Task->IsAsyncImportComplete())
	{
		// ImportAssetTasks returned before the import ran. The pump finishes it
		// once it has.
		UE::UnrealCanvasBridge::Import::TrackAsyncImport(Task.Get());
		// Interchange reports the import complete while the mesh is building again: its post-import step calls
		// PostEditChange on every asset it imported, which starts a second build. Saving a mesh waits for its build on
		// the game thread (seconds for a big one), so the import is done once nothing it made still builds.
		const TSharedRef<FUnrealCanvasImportedAssets> Imported = MakeShared<FUnrealCanvasImportedAssets>();
		OutPending.IsDone = [Task, DestFolder, Imported]()
		{
			if (!Task->IsAsyncImportComplete())
			{
				return false;
			}
			if (!Imported->bCollected)
			{
				Imported->bCollected = true;
				for (UObject* Asset : CollectImportedAssets(*Task, DestFolder))
				{
					Imported->Assets.Add(Asset);
				}
			}
			return !Imported->IsAnyBuilding();
		};
		OutPending.Finish = [Task, FilePath, TempFilePath, DestFolder, TempDir](TArray<FString>& Siblings, FString& Error)
		{
			ON_SCOPE_EXIT
			{
				IFileManager::Get().DeleteDirectory(*TempDir, /*RequireExists=*/false, /*Tree=*/true);
			};
			return FinishCacheMeshImport(*Task, FilePath, TempFilePath, DestFolder, Siblings, Error);
		};
		// AssetTools' done callback reads the task through a raw pointer. The
		// import may still be reading the copy, so its folder stays in Saved
		// until a later session's DeleteLeftoverImportCopies.
		OutPending.Abandon = [Task]() { Task->AddToRoot(); };
		return nullptr;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TempDir, /*RequireExists=*/false, /*Tree=*/true);
	};
	return FinishCacheMeshImport(*Task, FilePath, TempFilePath, DestFolder, OutSiblings, OutError);
}

/** The rest of a mesh import once its task has run: save the packages, then
 *  pick the primary asset. ImportedCopy is the temporary copy the task read. */
static UObject* FinishCacheMeshImport(const UAssetImportTask& Task, const FString& FilePath, const FString& ImportedCopy,
	const FString& DestFolder, TArray<FString>& OutSiblings, FString& OutError)
{
	IAssetRegistry& AssetRegistry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	const TArray<UObject*> Reported = Task.GetObjects();
	// Every asset in the folder, not only what the task reports: an unsaved "_nonVT" texture copy would live only in
	// this session, and every other session would load the material without its textures.
	TArray<UObject*> Created = CollectImportedAssets(Task, DestFolder);
	// The assets name the copy as their source, which is deleted after the import: name the artifact
	// instead, so a promoted mesh can still be reimported from it.
	FReimportManager* Reimport = FReimportManager::Instance();
	for (UObject* Asset : Created)
	{
		TArray<FString> Sources;
		if (Reimport->CanReimport(Asset, &Sources) && Sources.Num() == 1 && FPaths::IsSamePath(Sources[0], ImportedCopy))
		{
			Reimport->UpdateReimportPaths(Asset, { FilePath });
		}
	}
	SaveCachePackages(Created);
	if (Reported.IsEmpty())
	{
		// Replace-existing sometimes reports nothing — registry fallback over
		// the whole entry folder (recursive: Interchange nests subfolders).
		FARFilter Filter;
		Filter.PackagePaths.Add(*DestFolder);
		Filter.bRecursivePaths = true;
		TArray<FAssetData> Found;
		AssetRegistry.GetAssets(Filter, Found);
		for (const FAssetData& Data : Found)
		{
			if (UObject* Obj = Data.GetAsset())
			{
				Created.AddUnique(Obj);
			}
		}
	}

	// Primary preference: static mesh, else skeletal (Interchange auto-detects
	// skinned GLBs and produces USkeletalMesh regardless of what we ask).
	UObject* Primary = nullptr;
	UObject* SkeletalCandidate = nullptr;
	for (UObject* Obj : Created)
	{
		if (!Obj)
		{
			continue;
		}
		if (!Primary && Obj->IsA<UStaticMesh>())
		{
			Primary = Obj;
		}
		else if (!SkeletalCandidate && Obj->IsA<USkeletalMesh>())
		{
			SkeletalCandidate = Obj;
		}
	}
	if (!Primary)
	{
		Primary = SkeletalCandidate;
	}
	if (!Primary)
	{
		OutError = FString::Printf(TEXT("Interchange produced no static/skeletal mesh for %s"), *FilePath);
		return nullptr;
	}
	for (UObject* Obj : Created)
	{
		if (Obj && Obj != Primary)
		{
			OutSiblings.Add(Obj->GetPathName());
		}
	}
	return Primary;
}

// ── Per-entry index (the filesystem IS the manifest) ───────────────────────

void UUnrealCanvasAssetConversionCache::WriteEntryFile(const FString& Key, const FUnrealCanvasCacheEntry& Entry) const
{
	TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
	E->SetNumberField(TEXT("version"), 1);
	E->SetStringField(TEXT("key"), Key);
	E->SetStringField(TEXT("primary"), Entry.Primary);
	E->SetStringField(TEXT("sourceFile"), Entry.SourceFile);
	E->SetStringField(TEXT("sourceHash"), Entry.SourceHash);
	E->SetStringField(TEXT("recipe"), Entry.Recipe);
	E->SetStringField(TEXT("engineVersion"), Entry.EngineVersion);
	E->SetNumberField(TEXT("createdAt"), Entry.CreatedAt);
	E->SetNumberField(TEXT("sizeBytes"), static_cast<double>(Entry.SizeBytes));
	TArray<TSharedPtr<FJsonValue>> Siblings;
	for (const FString& S : Entry.Siblings)
	{
		Siblings.Add(MakeShared<FJsonValueString>(S));
	}
	E->SetArrayField(TEXT("siblings"), Siblings);

	FString Out;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(E, Writer);

	const FString FolderDisk = FPaths::ConvertRelativePathToFull(
		FPackageName::LongPackageNameToFilename(EntryFolder(Entry.SourceHash, Entry.Recipe) + TEXT("/")));
	const FString EntryPath = FolderDisk / TEXT("entry.json");
	const FString Tmp = EntryPath + TEXT(".tmp");
	if (FFileHelper::SaveStringToFile(Out, *Tmp))
	{
		IFileManager::Get().Move(*EntryPath, *Tmp, /*bReplace*/ true);
	}
}

void UUnrealCanvasAssetConversionCache::ScanEntries()
{
	Entries.Reset();
	if (CurrentDiskRoot.IsEmpty())
	{
		return;
	}
	TArray<FString> Families;
	for (const FUnrealCanvasConversionKindDesc& K : GetConversionKinds())
	{
		Families.AddUnique(K.FamilyDir);
	}
	for (const FString& Family : Families)
	{
		const FString FamilyDir = CurrentDiskRoot / Family;
		TArray<FString> EntryDirs;
		IFileManager::Get().FindFiles(EntryDirs, *(FamilyDir / TEXT("*")), /*Files*/ false, /*Dirs*/ true);
		for (const FString& Dir : EntryDirs)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *(FamilyDir / Dir / TEXT("entry.json"))))
			{
				continue; // half-written import (another editor, or a crash) — invisible.
			}
			TSharedPtr<FJsonObject> E;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			if (!FJsonSerializer::Deserialize(Reader, E) || !E.IsValid())
			{
				continue;
			}
			FString Key;
			FUnrealCanvasCacheEntry Entry;
			E->TryGetStringField(TEXT("key"), Key);
			E->TryGetStringField(TEXT("primary"), Entry.Primary);
			E->TryGetStringField(TEXT("sourceFile"), Entry.SourceFile);
			E->TryGetStringField(TEXT("sourceHash"), Entry.SourceHash);
			E->TryGetStringField(TEXT("recipe"), Entry.Recipe);
			E->TryGetStringField(TEXT("engineVersion"), Entry.EngineVersion);
			E->TryGetNumberField(TEXT("createdAt"), Entry.CreatedAt);
			double Size = 0.0;
			E->TryGetNumberField(TEXT("sizeBytes"), Size);
			Entry.SizeBytes = static_cast<int64>(Size);
			Entry.LastAccessAt = Entry.CreatedAt; // access times are session-local
			const TArray<TSharedPtr<FJsonValue>>* Siblings = nullptr;
			if (E->TryGetArrayField(TEXT("siblings"), Siblings))
			{
				for (const TSharedPtr<FJsonValue>& V : *Siblings)
				{
					FString S;
					if (V->TryGetString(S))
					{
						Entry.Siblings.Add(S);
					}
				}
			}
			// Adopt NOTHING with a malformed hash or recipe: both interpolate
			// into disk paths that later get tree-DELETED (eviction, drops) —
			// a hostile entry.json on a shared volume could path-traverse out
			// of the cache root otherwise. The primary must also live under
			// the cache mount, or drops would delete foreign package dirs.
			bool bRecipeSafe = !Entry.Recipe.IsEmpty();
			for (const TCHAR C : Entry.Recipe)
			{
				if (!FChar::IsAlnum(C))
				{
					bRecipeSafe = false;
					break;
				}
			}
			// Siblings get the SAME under-the-mount check as the primary: the
			// drop path force-purges resident packages by these names (loader
			// reset + rename to trash), so a hostile sibling naming e.g. a
			// /Game level would destroy loaded user content.
			bool bSiblingsSafe = true;
			for (const FString& Sibling : Entry.Siblings)
			{
				if (!Sibling.StartsWith(MountRoot))
				{
					bSiblingsSafe = false;
					break;
				}
			}
			if (!IsValidArtifactHash(Entry.SourceHash) || !bRecipeSafe || !Entry.Primary.StartsWith(MountRoot) || !bSiblingsSafe)
			{
				UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Skipping malformed cache entry in %ls (hash/recipe/primary/siblings failed validation).", *Dir);
				continue;
			}
			// Identity must be self-consistent: the key and the folder both
			// derive from (hash, recipe). A crafted entry.json claiming an
			// unrelated artifact's key would otherwise overwrite the
			// legitimate map entry (TMap::Add replaces) and serve attacker
			// content under a trusted identity on a shared volume.
			if (Key != MakeKey(Entry.SourceHash, Entry.Recipe)
				|| Dir != FString::Printf(TEXT("%s_%s"), *Entry.SourceHash.Left(12), *Entry.Recipe))
			{
				UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Skipping cache entry with mismatched identity in %ls.", *Dir);
				continue;
			}
			if (!Key.IsEmpty() && !Entry.Primary.IsEmpty())
			{
				Entries.Add(Key, Entry);
			}
		}
	}
}

void UUnrealCanvasAssetConversionCache::SweepEntriesWithMissingSources()
{
	if (CurrentDiskRoot.IsEmpty())
	{
		return;
	}
	// The storage root is the parent of unreal-cache/ — blobs/ and index/ are
	// its siblings, so any source under it is owned by Unreal Canvas's artifact
	// store and its absence is authoritative deletion, not a moved drive.
	const FString StorageRoot = FPaths::GetPath(CurrentDiskRoot);
	int32 Swept = 0;
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		const FUnrealCanvasCacheEntry& Entry = It->Value;
		if (Entry.SourceFile.IsEmpty() || !FPaths::IsUnderDirectory(Entry.SourceFile, StorageRoot))
		{
			continue;
		}
		if (IFileManager::Get().FileExists(*Entry.SourceFile))
		{
			continue;
		}
		// Resident = currently displayed by a punch (or mid-load): deleting
		// under it would force-purge a healthy package. Same gate LRU
		// eviction uses — primary AND siblings — a resident sibling (a
		// material still referenced by loaded content after its primary was
		// GC'd) must protect the entry just like a resident primary. A later
		// scan collects it once released.
		if (IsEntryLoaded(Entry))
		{
			continue;
		}
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Sweeping %ls — source artifact %ls no longer exists.",
			*It.Key(), *Entry.SourceFile);
		DeleteEntryFiles(Entry);
		It.RemoveCurrent();
		++Swept;
	}
	if (Swept > 0)
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Swept %d cache entr%ls whose source artifacts were deleted.",
			Swept, Swept == 1 ? TEXT("y") : TEXT("ies"));
	}
}

void UUnrealCanvasAssetConversionCache::NotifyLoadFailed(const FString& Hash, const FString& Recipe)
{
	// A load issued within a few frames of a fresh mount can fail before the
	// loader notices the mount — the entry is fine; dropping it here turned
	// that race into a full re-import every session. The caller's heal path
	// re-resolves next tick, which succeeds once the mount settles.
	if (bMounted && GFrameCounter - LastMountFrame <= 5)
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Load raced the fresh mount for %ls — keeping the entry for retry.", *MakeKey(Hash, Recipe));
		return;
	}
	const FString Key = MakeKey(Hash, Recipe);
	if (const FUnrealCanvasCacheEntry* Entry = Entries.Find(Key))
	{
		if (Entry->EngineVersion != FEngineVersion::Current().ToString())
		{
			UE_LOGF(LogUnrealCanvasAssetCache, Warning,
				"Entry %ls failed to load (written by engine %ls, this is %ls) — dropping for regeneration.",
				*Key, *Entry->EngineVersion, *FEngineVersion::Current().ToString());
		}
		else
		{
			UE_LOGF(LogUnrealCanvasAssetCache, Warning,
				"Entry %ls failed to load (same engine version — bad or foreign package on disk) — dropping for regeneration.", *Key);
		}
		DeleteEntryFiles(*Entry);
		Entries.Remove(Key);
	}
}

// The same semantic the web bakes with recenterGlb before a GLB import, and the
// punch applies as a display transform.
void UUnrealCanvasAssetConversionCache::RecenterStaticMeshesAtGround(TConstArrayView<UStaticMesh*> StaticMeshes)
{
	FBox Bounds(ForceInit);
	for (UStaticMesh* StaticMesh : StaticMeshes)
	{
		const FMeshDescription* Lod0 = StaticMesh ? StaticMesh->GetMeshDescription(0) : nullptr;
		if (!Lod0)
		{
			continue;
		}
		FStaticMeshConstAttributes Lod0Attrs(*Lod0);
		TVertexAttributesConstRef<FVector3f> Lod0Positions = Lod0Attrs.GetVertexPositions();
		for (const FVertexID V : Lod0->Vertices().GetElementIDs())
		{
			Bounds += FVector(Lod0Positions[V]);
		}
	}
	if (!Bounds.IsValid)
	{
		return;
	}
	const FVector Center = Bounds.GetCenter();
	const FVector3f Offset(-Center.X, -Center.Y, -Bounds.Min.Z);
	if (Offset.IsNearlyZero())
	{
		return;
	}

	for (UStaticMesh* StaticMesh : StaticMeshes)
	{
		if (!StaticMesh)
		{
			continue;
		}
		for (int32 LodIdx = 0; LodIdx < StaticMesh->GetNumSourceModels(); ++LodIdx)
		{
			FMeshDescription* MD = StaticMesh->GetMeshDescription(LodIdx);
			if (!MD)
			{
				continue;
			}
			FStaticMeshAttributes Attrs(*MD);
			TVertexAttributesRef<FVector3f> Positions = Attrs.GetVertexPositions();
			for (const FVertexID V : MD->Vertices().GetElementIDs())
			{
				Positions[V] += Offset;
			}
			StaticMesh->CommitMeshDescription(LodIdx);
		}

		// Simple collision moves with the surface it approximates.
		if (UBodySetup* Body = StaticMesh->GetBodySetup())
		{
			const FVector Delta(Offset);
			for (FKSphereElem& E : Body->AggGeom.SphereElems) { E.Center += Delta; }
			for (FKBoxElem& E : Body->AggGeom.BoxElems) { E.Center += Delta; }
			for (FKSphylElem& E : Body->AggGeom.SphylElems) { E.Center += Delta; }
			for (FKConvexElem& E : Body->AggGeom.ConvexElems)
			{
				for (FVector& P : E.VertexData) { P += Delta; }
				E.UpdateElemBox();
			}
			Body->InvalidatePhysicsData();
		}

		StaticMesh->Build(/*bSilent*/ true);
		StaticMesh->PostEditChange();
		StaticMesh->MarkPackageDirty();
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Recentered %ls by (%.1f, %.1f, %.1f)",
			*StaticMesh->GetName(), Offset.X, Offset.Y, Offset.Z);
	}
}

bool UUnrealCanvasAssetConversionCache::LoadEntryMeshParts(const FString& Key, TArray<UStaticMesh*>& OutParts) const
{
	OutParts.Reset();
	if (const FUnrealCanvasCacheEntry* Entry = Entries.Find(Key))
	{
		for (const FString& Sibling : Entry->Siblings)
		{
			UObject* Asset = FSoftObjectPath(Sibling).TryLoad();
			if (!Asset)
			{
				return false;
			}
			if (UStaticMesh* Part = Cast<UStaticMesh>(Asset))
			{
				OutParts.Add(Part);
			}
		}
	}
	return true;
}

bool UUnrealCanvasAssetConversionCache::PromoteEntry(
	const FString& Kind, const FString& SourceFilePath, const FString& Hash,
	const FString& DestFolder, const FString& DestName,
	const FString& RequiredPrimaryClass, bool bCenterAtGround, bool bReplaceExisting, TArray<UObject*>& OutAssets)
{
	// Promotion can be the FIRST cache touch of a session (nothing punched
	// yet): the lazy mount must happen here too, or a warm on-disk cache
	// silently falls back to a full re-import.
	EnsureMountForArtifact(SourceFilePath);
	const FString Recipe = RecipeForKind(Kind);
	if (Recipe.IsEmpty() || !IsValidArtifactHash(Hash) || !bMounted || !GEditor)
	{
		return false;
	}
	const FUnrealCanvasCacheEntry* Entry = Entries.Find(MakeKey(Hash, Recipe));
	if (!Entry || !FPackageName::DoesPackageExist(FSoftObjectPath(Entry->Primary).GetLongPackageName()))
	{
		return false;
	}
	UEditorAssetSubsystem* Assets = GEditor->GetEditorSubsystem<UEditorAssetSubsystem>();
	if (!Assets)
	{
		return false;
	}

	// Class gate: the cache converted with its own pipeline (skinned GLBs come
	// out skeletal, plain ones static). If the caller demands the OTHER class,
	// only the real importer (which can force the type) can satisfy it.
	UObject* Primary = FSoftObjectPath(Entry->Primary).TryLoad();
	if (!Primary)
	{
		return false;
	}
	if (!RequiredPrimaryClass.IsEmpty() && Primary->GetClass()->GetName() != RequiredPrimaryClass)
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "Promotion: entry %ls is %ls, caller wants %ls — falling back to import.",
			*MakeKey(Hash, Recipe), *Primary->GetClass()->GetName(), *RequiredPrimaryClass);
		return false;
	}

	const FString SrcFolder = EntryFolder(Hash, Recipe);
	const FString DstFolder = DestFolder / DestName;
	if (Assets->DoesDirectoryExist(DstFolder) && Assets->DoesDirectoryContainAssets(DstFolder, /*bRecursive*/ true))
	{
		if (!bReplaceExisting)
		{
			// Occupied destination without overwrite consent: fall back to the
			// regular import path (whose own guard rejects the collision).
			return false;
		}
		// Overwrite consented (interactive AllowButWarn dialog, or explicit
		// AllowOverwrite): replace the previous promotion rather than letting
		// a fallback re-import mint a second, divergent copy beside it.
		if (!Assets->DeleteDirectory(DstFolder))
		{
			UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Promotion: could not clear occupied destination %ls.", *DstFolder);
			return false;
		}
	}

	// Flatten one level when the entry nests its assets under the import's
	// source-name folder (Interchange layout: <entry>/<srcname>/Materials/...)
	// so the user gets <DestFolder>/<DestName>/Materials/... rather than an
	// extra "<srcname>" directory they never asked for.
	FString DupSrcRoot = SrcFolder;
	{
		FString RelPrimary = Entry->Primary;
		if (RelPrimary.RemoveFromStart(SrcFolder + TEXT("/")))
		{
			int32 SlashIdx = INDEX_NONE;
			if (RelPrimary.FindChar(TEXT('/'), SlashIdx))
			{
				DupSrcRoot = SrcFolder / RelPrimary.Left(SlashIdx);
			}
		}
	}

	// The registry's scan of a freshly-registered mount is ASYNC: promoting
	// right after the lazy mount (first cache touch of the session) would
	// give DuplicateDirectory an apparently-EMPTY source. Force the source
	// scan to completion first; TryLoad-by-path (the punch) never needed
	// this, but directory enumeration does.
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	Registry.ScanPathsSynchronous({ DupSrcRoot }, /*bForceRescan*/ true);

	if (!Assets->DuplicateDirectory(DupSrcRoot, DstFolder))
	{
		UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Promotion: DuplicateDirectory %ls -> %ls failed.", *DupSrcRoot, *DstFolder);
		return false;
	}

	// DuplicateDirectory copies asset-by-asset with NO reference retargeting:
	// the duplicates still reference the <ConversionCacheMountRoot> ORIGINALS, which are
	// deny-listed, never source-controlled, and evictable — a promoted mesh
	// would lose its materials the day its cache entry is reclaimed. Build the
	// original→duplicate map by relative path and rewrite every reference.
	Registry.ScanPathsSynchronous({ DstFolder }, /*bForceRescan*/ true);

	TArray<FAssetData> SrcAssets;
	Registry.GetAssetsByPath(FName(*DupSrcRoot), SrcAssets, /*bRecursive*/ true);
	TMap<UObject*, UObject*> ReplacementMap;
	FString PromotedPrimaryPath;
	for (const FAssetData& Src : SrcAssets)
	{
		FString Rel = Src.GetObjectPathString();
		if (!Rel.RemoveFromStart(DupSrcRoot))
		{
			continue;
		}
		const FString DstPath = DstFolder + Rel;
		UObject* SrcObj = Src.GetAsset();
		UObject* DstObj = FSoftObjectPath(DstPath).TryLoad();
		if (SrcObj && DstObj)
		{
			ReplacementMap.Add(SrcObj, DstObj);
			if (Src.GetObjectPathString() == Entry->Primary)
			{
				PromotedPrimaryPath = DstPath;
			}
		}
	}
	for (const TPair<UObject*, UObject*>& Pair : ReplacementMap)
	{
		FArchiveReplaceObjectRef<UObject> ReplaceAr(Pair.Value, ReplacementMap);
	}

	if (PromotedPrimaryPath.IsEmpty())
	{
		// Clean up the half-promoted duplicate: leaving it would make every
		// future promotion to this destination hit the occupied-destination
		// check and fall back to re-import forever.
		UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Promotion: primary %ls not found under duplicate %ls — deleting the partial copy.", *Entry->Primary, *DstFolder);
		Assets->DeleteDirectory(DstFolder);
		return false;
	}

	// Rename the primary to the user's chosen asset name; siblings keep their
	// names here — the caller runs the same MI_/T_ rename pass a real import
	// gets, so the two paths produce identical naming.
	FString Promoted = PromotedPrimaryPath;
	if (FSoftObjectPath(Promoted).GetAssetName() != DestName)
	{
		const FString PkgDir = FPackageName::GetLongPackagePath(FSoftObjectPath(Promoted).GetLongPackageName());
		if (!Assets->RenameAsset(Promoted, PkgDir / DestName))
		{
			// A silently mis-named primary would diverge from what every real
			// import produces; clean up and let the regular importer run.
			UE_LOGF(LogUnrealCanvasAssetCache, Warning, "Promotion: rename %ls -> %ls failed — deleting the partial copy.", *Promoted, *DestName);
			Assets->DeleteDirectory(DstFolder);
			return false;
		}
		Promoted = FString::Printf(TEXT("%s/%s.%s"), *PkgDir, *DestName, *DestName);
	}

	// No save here: the caller saves after its sibling renames, exactly like a
	// real import (saving twice would persist pre-rename names + redirectors).
	OutAssets.Reset();
	UObject* PromotedPrimary = FSoftObjectPath(Promoted).TryLoad();
	if (PromotedPrimary)
	{
		OutAssets.Add(PromotedPrimary); // primary first — callers report [0]
	}
	for (const TPair<UObject*, UObject*>& Pair : ReplacementMap)
	{
		if (Pair.Value != PromotedPrimary)
		{
			OutAssets.Add(Pair.Value);
		}
	}
	// On the duplicates only: the cache entry stays as-authored, so one entry
	// serves both states of the toggle.
	if (bCenterAtGround)
	{
		TArray<UStaticMesh*> PromotedMeshes;
		for (UObject* Asset : OutAssets)
		{
			if (UStaticMesh* PromotedMesh = Cast<UStaticMesh>(Asset))
			{
				PromotedMeshes.Add(PromotedMesh);
			}
		}
		RecenterStaticMeshesAtGround(PromotedMeshes);
	}
	UE_LOGF(LogUnrealCanvasAssetCache, Log, "Promoted %ls -> %ls (%d assets, refs retargeted)",
		*MakeKey(Hash, Recipe), *Promoted, OutAssets.Num());
	return true;
}

// ── Eviction ────────────────────────────────────────────────────────────────


void UUnrealCanvasAssetConversionCache::EnforceSizeCap()
{
	const int64 Cap = static_cast<int64>(FMath::Max(0, CVarUnrealCanvasCacheMaxSizeMB.GetValueOnGameThread())) * 1024 * 1024;
	int64 Total = 0;
	for (const auto& Pair : Entries)
	{
		Total += Pair.Value.SizeBytes;
	}

	while (Total > Cap)
	{
		// Least-recently-used entry whose assets are not loaded.
		const FString* VictimKey = nullptr;
		double OldestAccess = TNumericLimits<double>::Max();
		for (const auto& Pair : Entries)
		{
			if (Pair.Value.LastAccessAt < OldestAccess && !IsEntryLoaded(Pair.Value))
			{
				OldestAccess = Pair.Value.LastAccessAt;
				VictimKey = &Pair.Key;
			}
		}
		if (!VictimKey)
		{
			break; // everything remaining is in use
		}
		const FString Key = *VictimKey;
		UE_LOGF(LogUnrealCanvasAssetCache, Log, "LRU eviction: %ls (%.1f MB)", *Key, Entries[Key].SizeBytes / (1024.0 * 1024.0));
		Total -= Entries[Key].SizeBytes;
		// DeleteEntryFiles removes the whole entry folder, entry.json included
		// — other editors' scans stop seeing it; no shared index to update.
		DeleteEntryFiles(Entries[Key]);
		Entries.Remove(Key);
	}
}

bool UUnrealCanvasAssetConversionCache::IsEntryLoaded(const FUnrealCanvasCacheEntry& Entry)
{
	const FString PackageName = FSoftObjectPath(Entry.Primary).GetLongPackageName();
	if (FindPackage(nullptr, *PackageName))
	{
		return true;
	}
	for (const FString& Sibling : Entry.Siblings)
	{
		if (FindPackage(nullptr, *FSoftObjectPath(Sibling).GetLongPackageName()))
		{
			return true;
		}
	}
	return false;
}

bool UUnrealCanvasAssetConversionCache::DeleteEntryFiles(const FUnrealCanvasCacheEntry& Entry) const
{
	// PURGE residents first. This delete runs exactly when a load FAILED
	// (drop-for-regeneration), and a failed load leaves partially-loaded
	// packages resident. Left alone they (a) blocked the on-disk delete and
	// (b) squatted on the package NAMES, so the re-import's save was refused
	// ("cannot be saved as it has only been partially loaded") — the disk
	// silently kept the old files and the drop repeated EVERY session (the
	// cross-engine cache never actually converged). Reset their loaders and
	// rename them out of the way; the re-import then creates fresh packages
	// at the clean names. (LRU eviction never reaches this with loaded
	// entries — its victim filter skips them — so the purge is a no-op there.)
	PurgeResidentCachePackages(Entry.Primary, Entry.Siblings);

	// The KEYED entry folder, not the primary's package path — Interchange
	// nests subfolders, so the primary may sit a level below the entry root
	// and deleting its immediate folder would strand siblings.
	const FString Folder = EntryFolder(Entry.SourceHash, Entry.Recipe);
	const FString DiskPath = FPaths::ConvertRelativePathToFull(
		FPackageName::LongPackageNameToFilename(Folder + TEXT("/")));
	if (!DiskPath.IsEmpty())
	{
		IFileManager::Get().DeleteDirectory(*DiskPath, /*RequireExists*/ false, /*Tree*/ true);
	}
	return true;
}

int64 UUnrealCanvasAssetConversionCache::DiskSizeOfPackageFolder(const FString& LongPackageFolder)
{
	const FString DiskPath = FPaths::ConvertRelativePathToFull(
		FPackageName::LongPackageNameToFilename(LongPackageFolder + TEXT("/")));
	int64 Total = 0;
	IFileManager::Get().IterateDirectoryRecursively(*DiskPath,
		[&Total](const TCHAR* Path, bool bIsDir) -> bool
		{
			if (!bIsDir)
			{
				Total += IFileManager::Get().FileSize(Path);
			}
			return true;
		});
	return Total;
}
