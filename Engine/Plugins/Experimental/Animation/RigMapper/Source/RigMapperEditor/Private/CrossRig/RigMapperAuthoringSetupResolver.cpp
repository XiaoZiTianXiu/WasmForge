// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperAuthoringSetupResolver.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/PoseAsset.h"
#include "Animation/PreviewAssetAttachComponent.h"
#include "Animation/Skeleton.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "RigMapperAssetAccess.h"
#include "Subsystems/ImportSubsystem.h"
#include "UObject/UnrealType.h"

namespace UE::RigMapper::PoseAuthoring
{
	struct FMeshDefaultsCacheEntry
	{
		FRigMapperAuthoringMeshDefaults Defaults;
		uint32 Fingerprint = 0;
	};

	static TMap<FString, FMeshDefaultsCacheEntry> GMeshDefaultsCache;

	/**
	 * Whether the user can see a mesh, as of the last check. Slate polls discovery every frame and the check runs a
	 * project's object path delegates, so its result is reused. A change to the folder or class permission lists drops
	 * every result at once. A delegate gives no notice of a change, so a result is reused for this long at most.
	 * Code that acts on defaults invalidates the mesh first, and so always checks again.
	 */
	static constexpr double MeshVisibilityLifetimeSeconds = 1.0;

	struct FMeshVisibilityCacheEntry
	{
		bool bVisible = false;
		double CheckedAtSeconds = 0.0;
	};

	static TMap<FString, FMeshVisibilityCacheEntry> GMeshVisibilityCache;

	static void InvalidateMeshDefaultsCache(const FSoftObjectPath& InMeshPath)
	{
		const FString Key = InMeshPath.ToString();
		GMeshDefaultsCache.Remove(Key);
		GMeshVisibilityCache.Remove(Key);
	}

	static bool IsMeshVisible(const FString& InKey, const USkeletalMesh& InMesh)
	{
		const double NowSeconds = FPlatformTime::Seconds();
		if (const FMeshVisibilityCacheEntry* Cached = GMeshVisibilityCache.Find(InKey))
		{
			if (NowSeconds - Cached->CheckedAtSeconds < MeshVisibilityLifetimeSeconds)
			{
				return Cached->bVisible;
			}
		}
		FString UnusedError;
		FMeshVisibilityCacheEntry Entry;
		Entry.bVisible = UE::RigMapper::AssetAccess::CanReadAsset(InMesh, UnusedError);
		Entry.CheckedAtSeconds = NowSeconds;
		GMeshVisibilityCache.Add(InKey, Entry);
		return Entry.bVisible;
	}

	static void ResetMeshVisibilityCache()
	{
		GMeshVisibilityCache.Reset();
	}

	static FDelegateHandle GReimportHandle;
	static FDelegateHandle GPropertyChangedHandle;
	static FDelegateHandle GTransactedHandle;
	static FDelegateHandle GFolderPermissionsChangedHandle;
	static FDelegateHandle GClassPermissionsChangedHandle;
	static TWeakObjectPtr<UImportSubsystem> GBoundImportSubsystem;
	// Weak: AssetTools owns the lists and may be gone by the time this module shuts down.
	static TWeakPtr<FPathPermissionList> GBoundFolderPermissions;
	static TWeakPtr<FPathPermissionList> GBoundClassPermissions;
	// Set by module shutdown so a late poll cannot re-bind lambdas whose code is about to unload.
	static bool GMeshDefaultsInvalidationShutDown = false;

	/**
	 * Cached defaults depend on the mesh (rig, post-process, attachments) and on each attached
	 * PoseAsset (its skeleton decides compatibility). A mesh change drops that mesh's entry; a
	 * PoseAsset change can affect any mesh it is attached to, so it drops the whole (small) cache.
	 */
	static void InvalidateForChangedObject(UObject* InObject)
	{
		if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(InObject))
		{
			InvalidateMeshDefaultsCache(FSoftObjectPath(Mesh));
		}
		else if (InObject && InObject->IsA<UPoseAsset>())
		{
			GMeshDefaultsCache.Reset();
		}
	}

	static void BindMeshDefaultsInvalidation()
	{
		// The fingerprint cannot see which object is attached (reading it would load it), so a
		// PoseAsset swapped onto the same socket relies on these hooks: reimport, property edits and
		// undo/redo (transactions do not broadcast OnObjectPropertyChanged). Each binding is retried
		// until it succeeds (the import subsystem may not exist on the first call); handles are kept
		// so ShutdownMeshDefaultsInvalidation can remove them before this module's code unloads.
		if (GMeshDefaultsInvalidationShutDown)
		{
			return;
		}
		if (!GReimportHandle.IsValid() && GEditor)
		{
			if (UImportSubsystem* ImportSubsystem = GEditor->GetEditorSubsystem<UImportSubsystem>())
			{
				GBoundImportSubsystem = ImportSubsystem;
				GReimportHandle = ImportSubsystem->OnAssetReimport.AddStatic(&InvalidateForChangedObject);
			}
		}
		if (!GPropertyChangedHandle.IsValid())
		{
			GPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
				[](UObject* Object, FPropertyChangedEvent& /*PropertyChangedEvent*/)
				{
					InvalidateForChangedObject(Object);
				});
		}
		if (!GTransactedHandle.IsValid())
		{
			GTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddLambda(
				[](UObject* Object, const FTransactionObjectEvent& /*TransactionEvent*/)
				{
					InvalidateForChangedObject(Object);
				});
		}
		if (!GFolderPermissionsChangedHandle.IsValid())
		{
			IAssetTools& AssetTools = IAssetTools::Get();
			const TSharedRef<FPathPermissionList> FolderPermissions = AssetTools.GetFolderPermissionList();
			const TSharedRef<FPathPermissionList> ClassPermissions = AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset);
			GBoundFolderPermissions = FolderPermissions;
			GBoundClassPermissions = ClassPermissions;
			GFolderPermissionsChangedHandle = FolderPermissions->OnFilterChanged().AddStatic(&ResetMeshVisibilityCache);
			GClassPermissionsChangedHandle = ClassPermissions->OnFilterChanged().AddStatic(&ResetMeshVisibilityCache);
		}
	}

	void ShutdownMeshDefaultsInvalidation()
	{
		GMeshDefaultsInvalidationShutDown = true;
		if (GTransactedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnObjectTransacted.Remove(GTransactedHandle);
			GTransactedHandle.Reset();
		}
		if (GReimportHandle.IsValid())
		{
			if (UImportSubsystem* ImportSubsystem = GBoundImportSubsystem.Get())
			{
				ImportSubsystem->OnAssetReimport.Remove(GReimportHandle);
			}
			GReimportHandle.Reset();
		}
		GBoundImportSubsystem.Reset();
		if (GPropertyChangedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(GPropertyChangedHandle);
			GPropertyChangedHandle.Reset();
		}
		if (const TSharedPtr<FPathPermissionList> FolderPermissions = GBoundFolderPermissions.Pin())
		{
			FolderPermissions->OnFilterChanged().Remove(GFolderPermissionsChangedHandle);
		}
		if (const TSharedPtr<FPathPermissionList> ClassPermissions = GBoundClassPermissions.Pin())
		{
			ClassPermissions->OnFilterChanged().Remove(GClassPermissionsChangedHandle);
		}
		GFolderPermissionsChangedHandle.Reset();
		GClassPermissionsChangedHandle.Reset();
		GBoundFolderPermissions.Reset();
		GBoundClassPermissions.Reset();
		GMeshDefaultsCache.Reset();
		GMeshVisibilityCache.Reset();
	}

	void InvalidateMeshDefaults(const FSoftObjectPath& InMeshPath)
	{
		InvalidateMeshDefaultsCache(InMeshPath);
	}

	static FSoftObjectPath AnimBlueprintPathFromClass(TSubclassOf<UAnimInstance> InClass)
	{
		if (!InClass)
		{
			return FSoftObjectPath();
		}
		if (UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(InClass->ClassGeneratedBy))
		{
			return FSoftObjectPath(Blueprint);
		}
		return FSoftObjectPath(InClass.Get());
	}

	/**
	 * Cheap identity of mesh-attached defaults, run on every cache hit (Slate polls this per frame):
	 * no LoadSynchronous and no string conversion. Catches edits that bypass the delegate hooks.
	 */
	static uint32 ComputeMeshDefaultsFingerprint(const USkeletalMesh& InMesh)
	{
		uint32 Hash = GetTypeHash(InMesh.GetDefaultAnimatingRig().ToSoftObjectPath());
		Hash = HashCombine(Hash, GetTypeHash(InMesh.GetPostProcessAnimBlueprint().Get()));
		const FPreviewAssetAttachContainer& Attached = InMesh.GetPreviewAttachedAssetContainer();
		Hash = HashCombine(Hash, GetTypeHash(Attached.Num()));
		for (int32 Index = 0; Index < Attached.Num(); ++Index)
		{
			Hash = HashCombine(Hash, GetTypeHash(Attached[Index].AttachedTo));
		}
		return Hash;
	}

	/**
	 * The defaults of a mesh, whether or not the user can see it: DiscoverMeshDefaults is what offers defaults. InMesh is
	 * the mesh at the path InKey if it is in memory, else null.
	 */
	static FRigMapperAuthoringMeshDefaults ReadMeshDefaults(const FString& InKey, const USkeletalMesh* InMesh)
	{
		// Cached per mesh: attachment accessors load synchronously and Slate polls this path every
		// frame, so the container walk must not repeat per paint. A cheap fingerprint of default-rig
		// path, post-process path, attached count and socket names drops a stale entry after reimport
		// or mesh-editor edits without a re-pick.
		BindMeshDefaultsInvalidation();
		if (const FMeshDefaultsCacheEntry* Cached = GMeshDefaultsCache.Find(InKey))
		{
			if (!InMesh || Cached->Fingerprint == ComputeMeshDefaultsFingerprint(*InMesh))
			{
				return Cached->Defaults;
			}
			GMeshDefaultsCache.Remove(InKey);
		}
		FRigMapperAuthoringMeshDefaults Defaults;
		if (!InMesh)
		{
			return Defaults;
		}

		const TSoftObjectPtr<UObject> DefaultRig = InMesh->GetDefaultAnimatingRig();
		if (!DefaultRig.IsNull())
		{
			Defaults.ControlRig = DefaultRig.ToSoftObjectPath();
		}

		Defaults.PostProcessAnimBlueprint = AnimBlueprintPathFromClass(InMesh->GetPostProcessAnimBlueprint());

		TSet<FSoftObjectPath> UniquePoseAssets;
		const FPreviewAssetAttachContainer& Attached = InMesh->GetPreviewAttachedAssetContainer();
		for (int32 Index = 0; Index < Attached.Num(); ++Index)
		{
			if (UPoseAsset* PoseAsset = Cast<UPoseAsset>(Attached[Index].GetAttachedObject()))
			{
				if (PoseAsset->GetSkeleton() && InMesh->GetSkeleton()
					&& InMesh->GetSkeleton()->IsCompatibleForEditor(PoseAsset->GetSkeleton()))
				{
					UniquePoseAssets.Add(FSoftObjectPath(PoseAsset));
				}
			}
		}
		Defaults.AttachedPoseAssetCount = UniquePoseAssets.Num();
		if (UniquePoseAssets.Num() == 1)
		{
			for (const FSoftObjectPath& Path : UniquePoseAssets)
			{
				Defaults.PoseAsset = Path;
			}
		}
		FMeshDefaultsCacheEntry Entry;
		Entry.Defaults = Defaults;
		Entry.Fingerprint = ComputeMeshDefaultsFingerprint(*InMesh);
		GMeshDefaultsCache.Add(InKey, MoveTemp(Entry));
		return Defaults;
	}

	FRigMapperAuthoringMeshDefaults DiscoverMeshDefaults(const FSoftObjectPath& InMeshPath)
	{
		// Before the first visibility check, so that a change to the permission lists drops its result.
		BindMeshDefaultsInvalidation();
		const FString Key = InMeshPath.ToString();
		const USkeletalMesh* Mesh = Cast<USkeletalMesh>(InMeshPath.ResolveObject());
		// A mesh the user cannot see offers no defaults, exactly as one that was never discovered. Checked before the
		// cache is read, and the entry dropped, or it would go on returning what was discovered while the mesh could be seen.
		if (Mesh && !IsMeshVisible(Key, *Mesh))
		{
			GMeshDefaultsCache.Remove(Key);
			return FRigMapperAuthoringMeshDefaults();
		}
		return ReadMeshDefaults(Key, Mesh);
	}

	static void ApplyInheritedDefaults(FRigMapperAuthoringRigSettings& InOutSettings)
	{
		const FRigMapperAuthoringMeshDefaults Defaults = DiscoverMeshDefaults(InOutSettings.Mesh);
		if (InOutSettings.Provider == ERigMapperAuthoringProvider::ControlCurves)
		{
			if (InOutSettings.ControlRig.IsNull())
			{
				InOutSettings.ControlRig = Defaults.ControlRig;
			}
		}
		else
		{
			InOutSettings.ControlRig.Reset();
		}
		// An empty post-process field runs none, so the mesh's own AnimBlueprint is filled in here. It wins over an attached PoseAsset because both set is
		// rejected and the post-process is what the mesh runs at game time.
		if (InOutSettings.PoseAsset.IsNull() && InOutSettings.PostProcessAnimBlueprint.IsNull())
		{
			InOutSettings.PostProcessAnimBlueprint = Defaults.PostProcessAnimBlueprint;
		}
		// PoseAsset fills only for providers that support it (Animation Frame rejects it).
		if (InOutSettings.Provider != ERigMapperAuthoringProvider::AnimationFrame
			&& InOutSettings.PoseAsset.IsNull() && InOutSettings.PostProcessAnimBlueprint.IsNull())
		{
			InOutSettings.PoseAsset = Defaults.PoseAsset;
		}
	}

	/**
	 * Discovery only resolves meshes already in memory. Code that acts on defaults loads the mesh
	 * first; quietly, because a missing mesh simply has no defaults. Null for a non-mesh object.
	 */
	static USkeletalMesh* LoadMeshQuietly(const FSoftObjectPath& InMeshPath)
	{
		// Also returns a mesh already in memory, after the same visibility check as one it loads.
		return UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(InMeshPath, static_cast<ELoadFlags>(LOAD_NoWarn | LOAD_Quiet));
	}

	static bool NeedsPostProcessMigration(const FRigMapperAuthoringRigSettings& InSettings)
	{
		return !InSettings.Mesh.IsNull() && InSettings.PostProcessAnimBlueprint.IsNull() && InSettings.PoseAsset.IsNull();
	}

	ERigMapperPostProcessMigration MigrateImplicitPostProcess(FRigMapperAuthoringRigSettings& InOutSettings)
	{
		if (!NeedsPostProcessMigration(InOutSettings))
		{
			return ERigMapperPostProcessMigration::Unchanged;
		}
		if (!LoadMeshQuietly(InOutSettings.Mesh))
		{
			return ERigMapperPostProcessMigration::MeshNotInspectable;
		}
		// Same rule as RefreshInheritedAssets: read defaults from the mesh just loaded, never from an
		// older cache entry. A wrong "Unchanged" here would be saved as "no post-process".
		InvalidateMeshDefaultsCache(InOutSettings.Mesh);
		InOutSettings.PostProcessAnimBlueprint = DiscoverMeshDefaults(InOutSettings.Mesh).PostProcessAnimBlueprint;
		return InOutSettings.PostProcessAnimBlueprint.IsNull()
			? ERigMapperPostProcessMigration::Unchanged
			: ERigMapperPostProcessMigration::Filled;
	}

	FRigMapperSessionMigration MigrateSessionToCurrentSchema(FRigMapperPoseAuthoringSession& InOutSession)
	{
		FRigMapperSessionMigration Result;
		if (InOutSession.LoadedSchemaVersion >= FRigMapperPoseAuthoringSession::SchemaVersion)
		{
			return Result;
		}
		Result.bWasOlder = true;
		TArray<FRigMapperAuthoringRigSettings*> AllSettings = { &InOutSession.Source.Settings, &InOutSession.Target.Settings };
		for (FRigMapperAuthoringExampleReplay& Replay : InOutSession.ExampleReplays)
		{
			AllSettings.Add(&Replay.SourceSettings);
			AllSettings.Add(&Replay.TargetSettings);
		}
		// Inspect before mutating. One version describes the whole session, so it is either fully
		// migrated or left untouched at its old version; a half-migrated session would mix both meanings
		// of an empty post-process field, and later edits saved under the old version would be misread.
		for (const FRigMapperAuthoringRigSettings* Settings : AllSettings)
		{
			if (NeedsPostProcessMigration(*Settings) && !LoadMeshQuietly(Settings->Mesh))
			{
				Result.UninspectableMeshes.AddUnique(Settings->Mesh.ToString());
			}
		}
		if (!Result.UninspectableMeshes.IsEmpty())
		{
			return Result;
		}
		for (FRigMapperAuthoringRigSettings* Settings : AllSettings)
		{
			if (MigrateImplicitPostProcess(*Settings) == ERigMapperPostProcessMigration::Filled)
			{
				++Result.FilledCount;
			}
		}
		InOutSession.LoadedSchemaVersion = FRigMapperPoseAuthoringSession::SchemaVersion;
		return Result;
	}

	void RefreshInheritedAssets(FRigMapperAuthoringRigSettings& InOutSettings, const FSoftObjectPath& InPreviousMesh)
	{
		// Both meshes must be in memory: an unresolved previous mesh would hide which values were its
		// auto-filled defaults, and they would carry over to the new mesh as if the user had chosen them.
		LoadMeshQuietly(InOutSettings.Mesh);
		if (InPreviousMesh != InOutSettings.Mesh)
		{
			LoadMeshQuietly(InPreviousMesh);
		}
		// Read the previous mesh's defaults before its cache entry is dropped below. Also when the user can no longer
		// see that mesh: its defaults are only compared against, and without them the values it filled in would be
		// taken for the user's own choices and carried over to the new mesh.
		const FRigMapperAuthoringMeshDefaults Previous = InPreviousMesh == InOutSettings.Mesh
			? FRigMapperAuthoringMeshDefaults()
			: ReadMeshDefaults(InPreviousMesh.ToString(), Cast<USkeletalMesh>(InPreviousMesh.ResolveObject()));
		InvalidateMeshDefaultsCache(InPreviousMesh);
		InvalidateMeshDefaultsCache(InOutSettings.Mesh);
		if (InPreviousMesh == InOutSettings.Mesh)
		{
			ApplyInheritedDefaults(InOutSettings);
			return;
		}
		if (!InOutSettings.ControlRig.IsNull() && InOutSettings.ControlRig == Previous.ControlRig)
		{
			InOutSettings.ControlRig.Reset();
		}
		if (!InOutSettings.PostProcessAnimBlueprint.IsNull()
			&& InOutSettings.PostProcessAnimBlueprint == Previous.PostProcessAnimBlueprint)
		{
			InOutSettings.PostProcessAnimBlueprint.Reset();
		}
		if (!InOutSettings.PoseAsset.IsNull() && InOutSettings.PoseAsset == Previous.PoseAsset)
		{
			InOutSettings.PoseAsset.Reset();
		}
		ApplyInheritedDefaults(InOutSettings);
	}

	bool PreflightProvider(const FRigMapperAuthoringRigSettings& InSettings, FString& OutError)
	{
		if (InSettings.Mesh.IsNull())
		{
			OutError = TEXT("Choose a skeletal mesh with a skeleton and at least one bone.");
			return false;
		}
		if (!InSettings.PoseAsset.IsNull() && !InSettings.PostProcessAnimBlueprint.IsNull())
		{
			OutError = TEXT("Choose a PoseAsset or a post-process AnimBlueprint, not both; applying both could deform the face twice.");
			return false;
		}
		if (InSettings.Provider == ERigMapperAuthoringProvider::AnimationFrame)
		{
			if (!InSettings.PoseAsset.IsNull())
			{
				OutError = TEXT("PoseAsset deformation currently supports Raw or Control Curves. Use those providers for this rig.");
				return false;
			}
			if (InSettings.Animation.IsNull())
			{
				OutError = TEXT("Choose an Animation Sequence compatible with the selected mesh skeleton.");
				return false;
			}
			OutError.Reset();
			return true;
		}
		if (InSettings.Provider == ERigMapperAuthoringProvider::ControlCurves)
		{
			const FSoftObjectPath EffectiveRig = InSettings.ControlRig.IsNull()
				? DiscoverMeshDefaults(InSettings.Mesh).ControlRig
				: InSettings.ControlRig;
			if (EffectiveRig.IsNull())
			{
				OutError = TEXT("Select a compiled Control Rig, or choose a mesh with a default animating rig.");
				return false;
			}
		}
		OutError.Reset();
		return true;
	}

	static FString DescribeAssetLine(const TCHAR* InLabel, const FSoftObjectPath& InValue, const FSoftObjectPath& InMeshDefault)
	{
		if (InValue.IsNull())
		{
			return FString::Printf(TEXT("%s: none"), InLabel);
		}
		return FString::Printf(TEXT("%s: %s%s"), InLabel, *InValue.GetAssetName(),
			InValue == InMeshDefault ? TEXT(" (from mesh)") : TEXT(""));
	}

	FString DescribeDeformationSetup(const FRigMapperAuthoringRigSettings& InSettings)
	{
		if (InSettings.Mesh.IsNull())
		{
			return FString();
		}
		const FRigMapperAuthoringMeshDefaults Defaults = DiscoverMeshDefaults(InSettings.Mesh);
		TArray<FString> Lines;
		Lines.Add(DescribeAssetLine(TEXT("Post-process"), InSettings.PostProcessAnimBlueprint, Defaults.PostProcessAnimBlueprint));
		Lines.Add(DescribeAssetLine(TEXT("PoseAsset"), InSettings.PoseAsset, Defaults.PoseAsset));
		if (InSettings.Provider == ERigMapperAuthoringProvider::ControlCurves)
		{
			// Preflight and the driver fall back to the mesh default rig when the field is empty; show that rig.
			const FSoftObjectPath& EffectiveRig = InSettings.ControlRig.IsNull() ? Defaults.ControlRig : InSettings.ControlRig;
			Lines.Add(DescribeAssetLine(TEXT("Control Rig"), EffectiveRig, Defaults.ControlRig));
		}
		// PoseAsset hints only where following them yields a valid setup: Animation Frame rejects any
		// PoseAsset, and a PoseAsset next to a post-process is rejected, so that case says to clear it first.
		const bool bPoseAssetSupported = InSettings.Provider != ERigMapperAuthoringProvider::AnimationFrame;
		if (bPoseAssetSupported && InSettings.PoseAsset.IsNull() && Defaults.AttachedPoseAssetCount > 0)
		{
			if (!InSettings.PostProcessAnimBlueprint.IsNull())
			{
				Lines.Add(Defaults.AttachedPoseAssetCount == 1
					? FString::Printf(TEXT("The mesh also has PoseAsset %s attached. To use it instead, clear the post-process "
						"and pick it in the PoseAsset field."), *Defaults.PoseAsset.GetAssetName())
					: FString::Printf(TEXT("The mesh also has %d compatible PoseAssets attached. To use one instead, clear the "
						"post-process and pick it in the PoseAsset field."), Defaults.AttachedPoseAssetCount));
			}
			else if (Defaults.AttachedPoseAssetCount > 1)
			{
				Lines.Add(TEXT("Multiple compatible PoseAssets are attached to the mesh; choose one."));
			}
		}
		return FString::Join(Lines, TEXT("\n"));
	}
}
