// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelToolset.h"

#include "ActorEditorUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AsyncFunctionResultEditor/ScopedCaptureStep.h"
#include "Algo/AnyOf.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "DataLayer/DataLayerEditorSubsystem.h"
#include "DataLayer/DataLayerFactory.h"
#include "Editor.h"
#include "EditorToolsetHelpers.h"
#include "Engine/Blueprint.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/Level.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetScriptingUtils.h"
#include "Components/SceneComponent.h"
#include "Containers/Ticker.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "FileHelpers.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelEditorSubsystem.h"
#include "LevelInstance/LevelInstanceActor.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "StaticMeshEditorSubsystem.h"
#include "StaticMeshEditorSubsystemHelpers.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Interface.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "WorldPartition/ActorDescContainer.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/ActorDescContainerInstanceCollection.h"
#include "WorldPartition/DataLayer/DataLayerAsset.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDesc.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionActorDescUtils.h"

namespace
{
	// Trace geometry constants for SnapToGround. The trace starts just above the actor and runs
	// down. The start offset scales with actor height but stays tight so it can't catch a
	// ceiling; the trace length is a world distance so it doesn't shrink to nothing for small
	// actors. Both have a floor so zero-extent actors still produce a trace.
	constexpr float SnapStartOffsetFraction = 0.1f;
	constexpr float SnapMinStartOffset = 10.0f;
	constexpr float SnapTraceLengthFactor = 10.0f;
	constexpr float SnapMinTraceLength = 100000.0f;

	// The environmental actor classes a level is expected to contain at most one of. A second
	// instance of any of these triggers "MapCheck: Multiple X actors active" warnings and visual
	// artifacts (double-bright sun, fighting fog), so AddActor refuses to create a duplicate
	// unless bAllowSingletonDuplicate is set. PostProcessVolume is intentionally excluded: only an
	// unbounded PPV is a singleton, and a freshly spawned PPV is bounded, so the class alone can't
	// identify the duplicate case here.
	const TArray<UClass*>& SingletonActorClasses()
	{
		static const TArray<UClass*> Classes = {
			ADirectionalLight::StaticClass(),
			ASkyLight::StaticClass(),
			ASkyAtmosphere::StaticClass(),
			AExponentialHeightFog::StaticClass(),
			AVolumetricCloud::StaticClass(),
		};
		return Classes;
	}

	// Null during PIE, when the editor world and its World Partition descriptors can't be queried.
	UWorld* ResolveEditorWorld()
	{
		UUnrealEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>() : nullptr;
		if (!Subsystem || Subsystem->GetGameWorld())
		{
			return nullptr;
		}
		return Subsystem->GetEditorWorld();
	}

	// The play world while PIE is active, otherwise the editor world, which is null during PIE.
	UWorld* ResolveActiveWorld()
	{
		UUnrealEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>() : nullptr;
		if (!Subsystem)
		{
			return nullptr;
		}
		UWorld* GameWorld = Subsystem->GetGameWorld();
		return GameWorld ? GameWorld : Subsystem->GetEditorWorld();
	}

	TOptional<FTraceWorldHit> MakeTraceWorldHit(const TOptional<FHitResult>& Hit)
	{
		if (!Hit.IsSet())
		{
			return TOptional<FTraceWorldHit>();
		}
		FTraceWorldHit Result;
		Result.Distance = Hit->Distance;
		Result.bStartPenetrating = Hit->bStartPenetrating;
		Result.Actor = Hit->HitObjectHandle.GetManagingActor();
		Result.Component = Hit->GetComponent();
		Result.Location = Hit->ImpactPoint;
		Result.Normal = Hit->ImpactNormal;
		return Result;
	}

	// Also recurses into each actor's own child container (e.g. a level instance's sub-level). The
	// bRecursive callers and this recursion can reach the same container, so callers dedupe.
	bool ForEachContainerInstanceActorDesc(
		UActorDescContainerInstance* ContainerInstance,
		TFunctionRef<void(UActorDescContainerInstance*, const FWorldPartitionActorDescInstance&)> Visit)
	{
		bool bResult = true;
		for (UActorDescContainerInstance::TConstIterator<> Iterator(ContainerInstance); Iterator; ++Iterator)
		{
			Visit(ContainerInstance, **Iterator);
			if (Iterator->IsChildContainerInstance())
			{
				FWorldPartitionActorDesc::FContainerInstance ChildContainerInstance;
				if (Iterator->GetChildContainerInstance(ChildContainerInstance))
				{
					bResult &= ForEachContainerInstanceActorDesc(ChildContainerInstance.ContainerInstance, Visit);
				}
				else
				{
					bResult = false;
				}
			}
		}
		return bResult;
	}

	// The instance guid of the level instance whose container holds the container's descriptors, which
	// is invalid for the world's own containers.
	FGuid GetContainerOwnerInstanceGuid(const UActorDescContainerInstance* Container)
	{
		const UActorDescContainerInstance* Parent = Container->GetParentContainerInstance();
		return Parent ? Parent->GetContainerID().GetActorGuid(Container->GetContainerActorGuid()) : FGuid();
	}

	// A container reached twice can report no parent in one place, so a valid owner is never replaced.
	void RecordOwner(TMap<FGuid, FGuid>& Owners, const FGuid& InstanceGuid, const FGuid& Owner)
	{
		FGuid& Recorded = Owners.FindOrAdd(InstanceGuid);
		if (!Recorded.IsValid())
		{
			Recorded = Owner;
		}
	}

	// Dedupes on InstanceGuid because Guid is shared by every placement of a repeated level.
	bool GetWorldPartitionActorDescs(TArray<FActorDesc>& OutDescs)
	{
		UWorld* World = ResolveEditorWorld();
		UWorldPartition* WorldPartition = World ? World->GetWorldPartition() : nullptr;
		if (!WorldPartition)
		{
			return false;
		}
		bool bResult = true;
		TSet<FGuid> SeenInstanceGuids;
		WorldPartition->ForEachActorDescContainerInstance(
			[&OutDescs, &SeenInstanceGuids, &bResult](UActorDescContainerInstance* ContainerInstance)
			{
				bResult &= ForEachContainerInstanceActorDesc(ContainerInstance,
					[&OutDescs, &SeenInstanceGuids](UActorDescContainerInstance* Container, const FWorldPartitionActorDescInstance& DescInstance)
					{
						// Containers are visited more than once; only the first visit builds a descriptor.
						bool bAlreadySeen = false;
						SeenInstanceGuids.Add(Container->GetContainerID().GetActorGuid(DescInstance.GetGuid()), &bAlreadySeen);
						if (!bAlreadySeen)
						{
							OutDescs.Emplace(DescInstance);
						}
					});
			},
			/*bRecursive=*/true);
		return bResult;
	}

	// The loaded actors among the given instance guids, keyed by instance guid; actor paths are shared by
	// repeated placements of a level. Only matches are stored, and the walk stops once all are found.
	TMap<FGuid, AActor*> FindLoadedActors(const TSet<FGuid>& InstanceGuids)
	{
		TMap<FGuid, AActor*> Actors;
		UWorld* World = ResolveActiveWorld();
		if (!World || InstanceGuids.IsEmpty())
		{
			return Actors;
		}
		// Includes hidden levels, whose actors are still loaded.
		for (TActorIterator<AActor> It(World, AActor::StaticClass(), EActorIteratorFlags::SkipPendingKill); It; ++It)
		{
			// An actor without a guid can't be told apart from any other, so it can't be looked up.
			const FGuid& InstanceGuid = It->GetActorInstanceGuid();
			if (InstanceGuid.IsValid() && InstanceGuids.Contains(InstanceGuid))
			{
				Actors.Add(InstanceGuid, *It);
				if (Actors.Num() == InstanceGuids.Num())
				{
					break;
				}
			}
		}
		return Actors;
	}

	// A destroyed actor keeps its descriptor until its emptied package is saved; unloading neither marks
	// the actor garbage nor dirties its package, which is what separates the two.
	bool IsDestroyedPendingSave(const AActor* Actor)
	{
		if (!Actor || IsValid(Actor))
		{
			return false;
		}

		const UPackage* Package = Actor->GetPackage();
		return Package && Package->IsDirty();
	}

	bool IsDestroyedPendingSave(const FString& ActorPath, FName ActorPackage)
	{
		if (ActorPath.IsEmpty())
		{
			return false;
		}

		if (IsDestroyedPendingSave(FindObject<AActor>(nullptr, *ActorPath)))
		{
			return true;
		}

		if (ActorPackage.IsNone())
		{
			return false;
		}

		// Once the destroyed actor is collected there is no object left to ask, but its emptied external
		// package stays loaded and dirty until the removal is saved. IsEmptyPackage would fully load a
		// partly-loaded package, so a query never reaches it.
		UPackage* Package = FindPackage(nullptr, *ActorPackage.ToString());
		return Package && Package->IsDirty() && Package->IsFullyLoaded() && UPackage::IsEmptyPackage(Package);
	}

	// The instance guid of the level instance that directly holds the actor's level, or an invalid guid
	// for actors in the world's own levels.
	FGuid GetOwnerInstanceGuid(AActor* Actor)
	{
		UWorld* World = Actor->GetWorld();
		ULevelInstanceSubsystem* Subsystem = World ? World->GetSubsystem<ULevelInstanceSubsystem>() : nullptr;
		const AActor* Owner = Subsystem ? Cast<AActor>(Subsystem->GetOwningLevelInstance(Actor->GetLevel())) : nullptr;
		return Owner ? Owner->GetActorInstanceGuid() : FGuid();
	}

	// A level instance being edited reports as not loaded, but its actors are in memory.
	bool IsLevelInstanceContentLoaded(const ILevelInstanceInterface& Interface)
	{
		return Interface.IsInAnyEditMode() || Interface.IsLoaded();
	}

	// Descriptors built by callers may leave InstanceGuid unset.
	FGuid GetInstanceGuid(const FActorDesc& Desc)
	{
		return Desc.InstanceGuid.IsValid() ? Desc.InstanceGuid : Desc.Guid;
	}

	// What the folder verbs need to know about the scene, gathered once per call. Folders and their
	// members are keyed by owner: the instance guid of the level instance that holds them, or an
	// invalid guid for the world's own. Descriptor pointers stay valid only for the call.
	struct FFolderSnapshot
	{
		struct FMember
		{
			FGuid Owner;
			FString Folder;
			// Either a loaded actor or, for one that isn't, its descriptor.
			AActor* Actor = nullptr;
			const FWorldPartitionActorDescInstance* Desc = nullptr;
		};

		// Every folder path in use, including intermediate parents.
		TMap<FGuid, TSet<FString>> PathsByOwner;
		// The outliner's loaded actors that have a folder, and the descriptors of unloaded actors that do.
		TArray<FMember> Members;
		// Instance guids of the loaded actors the outliner lists, whether or not they have a folder.
		TSet<FGuid> ListedActors;
		TMap<FGuid, AActor*> LoadedActors;
		TMap<FGuid, const FWorldPartitionActorDescInstance*> Descriptors;
	};

	FFolderSnapshot BuildFolderSnapshot()
	{
		FFolderSnapshot Snapshot;
		auto AddPath = [&Snapshot](const FGuid& Owner, const FString& Path)
		{
			TSet<FString>& Paths = Snapshot.PathsByOwner.FindOrAdd(Owner);
			TArray<FString> Parts;
			Path.ParseIntoArray(Parts, TEXT("/"), false);
			FString Accum;
			for (int32 Index = 0; Index < Parts.Num(); ++Index)
			{
				Accum = (Index == 0) ? Parts[0] : (Accum + TEXT("/") + Parts[Index]);
				Paths.Add(Accum);
			}
		};

		// The PIE world while it runs. Like the outliner, transient actors are listed only if they
		// belong to a level instance.
		if (UWorld* World = ResolveActiveWorld())
		{
			TMap<const ULevel*, FGuid> OwnerByLevel;
			for (TActorIterator<AActor> It(World, AActor::StaticClass(), EActorIteratorFlags::SkipPendingKill); It; ++It)
			{
				AActor* Actor = *It;
				if (Actor->GetActorInstanceGuid().IsValid())
				{
					Snapshot.LoadedActors.Add(Actor->GetActorInstanceGuid(), Actor);
				}
				if (!FActorEditorUtils::IsActorDisplayable(Actor)
					|| (Actor->HasAnyFlags(RF_Transient) && !Actor->IsInLevelInstance()))
				{
					continue;
				}
				Snapshot.ListedActors.Add(Actor->GetActorInstanceGuid());
				const FName Folder = Actor->GetFolderPath();
				if (Folder.IsNone())
				{
					continue;
				}
				const FGuid* CachedOwner = OwnerByLevel.Find(Actor->GetLevel());
				const FGuid Owner = CachedOwner ? *CachedOwner : OwnerByLevel.Add(Actor->GetLevel(), GetOwnerInstanceGuid(Actor));
				AddPath(Owner, Folder.ToString());
				Snapshot.Members.Add({Owner, Folder.ToString(), Actor, nullptr});
			}
		}

		UWorld* EditorWorld = ResolveEditorWorld();
		UWorldPartition* WorldPartition = EditorWorld ? EditorWorld->GetWorldPartition() : nullptr;
		if (!WorldPartition)
		{
			return Snapshot;
		}
		TMap<FGuid, FGuid> Owners;
		WorldPartition->ForEachActorDescContainerInstance(
			[&Snapshot, &Owners](UActorDescContainerInstance* ContainerInstance)
			{
				ForEachContainerInstanceActorDesc(ContainerInstance,
					[&Snapshot, &Owners](UActorDescContainerInstance* Container, const FWorldPartitionActorDescInstance& DescInstance)
					{
						// Guid is shared by every placement of a repeated level, so key on the instance guid.
						const FGuid InstanceGuid = Container->GetContainerID().GetActorGuid(DescInstance.GetGuid());
						RecordOwner(Owners, InstanceGuid, GetContainerOwnerInstanceGuid(Container));
						if (!Snapshot.Descriptors.Contains(InstanceGuid))
						{
							Snapshot.Descriptors.Add(InstanceGuid, &DescInstance);
						}
					});
			},
			/*bRecursive=*/true);
		for (const TPair<FGuid, const FWorldPartitionActorDescInstance*>& Entry : Snapshot.Descriptors)
		{
			const FName Folder = Entry.Value->GetFolderPath();
			if (Folder.IsNone() || 
				Snapshot.ListedActors.Contains(Entry.Key) || // Its live folder is already listed, the descriptor could differ if unsaved.
				IsDestroyedPendingSave(Entry.Value->GetActorSoftPath().ToString(), Entry.Value->GetActorPackage()))
			{
				continue;
			}
			const FGuid Owner = Owners.FindRef(Entry.Key);
			AddPath(Owner, Folder.ToString());
			Snapshot.Members.Add({Owner, Folder.ToString(), nullptr, Entry.Value});
		}
		return Snapshot;
	}

	// Raises if FolderPath does not exist under the given level instance (none for the world's own
	// folders). Returns false when it raised.
	bool RequireFolder(const FFolderSnapshot& Snapshot, const FString& FolderPath, const FActorDesc& LevelInstance = FActorDesc())
	{
		const FGuid Owner = GetInstanceGuid(LevelInstance);
		const TSet<FString>* Paths = Snapshot.PathsByOwner.Find(Owner);
		if (Paths && Paths->Contains(FolderPath))
		{
			return true;
		}
		UKismetSystemLibrary::RaiseScriptError(Owner.IsValid()
			? FString::Printf(TEXT("Folder does not exist in level instance %s: %s"), *LevelInstance.Label.ToString(), *FolderPath)
			: FString::Printf(TEXT("Folder does not exist: %s"), *FolderPath));
		return false;
	}

	// Returns the first descriptor Find returns from the editor world's containers, or null if there is none.
	const FWorldPartitionActorDescInstance* FindInContainerInstances(
		TFunctionRef<const FWorldPartitionActorDescInstance*(UActorDescContainerInstance*)> Find)
	{
		UWorld* World = ResolveEditorWorld();
		UWorldPartition* WorldPartition = World ? World->GetWorldPartition() : nullptr;
		const FWorldPartitionActorDescInstance* Found = nullptr;
		if (WorldPartition)
		{
			WorldPartition->ForEachActorDescContainerInstanceBreakable(
				[&](UActorDescContainerInstance* ContainerInstance)
				{
					Found = Find(ContainerInstance);
					return !Found;
				},
				/*bRecursive=*/true);
		}
		return Found;
	}

	// Returns the descriptor of the level instance actor with the given instance guid, or null if the editor
	// world has none or the level instance has no child container, as when it streams its level. The pointer is
	// only good until the descriptors next change.
	const FWorldPartitionActorDescInstance* FindLevelInstanceDesc(const FGuid& InstanceGuid)
	{
		return FindInContainerInstances(
			[&InstanceGuid](UActorDescContainerInstance* ContainerInstance) -> const FWorldPartitionActorDescInstance*
			{
				// A child container is keyed by the guid of the actor that owns it.
				for (const TPair<FGuid, TObjectPtr<UActorDescContainerInstance>>& Child : ContainerInstance->GetChildContainerInstances())
				{
					if (ContainerInstance->GetContainerID().GetActorGuid(Child.Key) == InstanceGuid)
					{
						return ContainerInstance->GetActorDescInstance(Child.Key);
					}
				}
				return nullptr;
			});
	}

	// Returns the descriptor of the actor with the given instance guid, or null if the editor world has none.
	// Finds what FindLevelInstanceDesc can't, but searches every descriptor, so use it as a last resort. The
	// pointer is only good until the descriptors next change.
	const FWorldPartitionActorDescInstance* FindActorDescByInstanceGuid(const FGuid& InstanceGuid)
	{
		return FindInContainerInstances(
			[&InstanceGuid](UActorDescContainerInstance* ContainerInstance) -> const FWorldPartitionActorDescInstance*
			{
				for (UActorDescContainerInstance::TConstIterator<> It(ContainerInstance); It; ++It)
				{
					if (ContainerInstance->GetContainerID().GetActorGuid(It->GetGuid()) == InstanceGuid)
					{
						return *It;
					}
				}
				return nullptr;
			});
	}
}

TArray<FName> ULevelToolset::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider->IsRestricted())
	{
		return {
			// Unconfined new-asset write path, and destroys the source actors.
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, MergeActors),
			// Level instances are an internal-only workflow, not a creator-facing feature.
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, CreateLevelInstance),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, EditLevelInstance),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, CommitLevelInstance),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, LoadLevelInstance),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, UnloadLevelInstance),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, IsLevelInstanceLoaded),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, GetParentLevelInstance),
			GET_FUNCTION_NAME_CHECKED(ULevelToolset, GetLevelInstanceLevel),
		};
	}
	return {};
}

void ULevelToolset::LoadLevel(const FString& LevelPath, ELevelEditorUnsavedChangesPolicy UnsavedChangesPolicy)
{
	if (!UE::ToolsetRegistry::AssetExists(LevelPath))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Cannot load %s: level does not exist."), *LevelPath));
		return;
	}
	// UnsavedChangesPolicy covers the open level. Any other target with unsaved changes stays loaded through the map
	// transition, so it would open from memory instead of from disk.
	const FString TargetPackagePath = UE::ToolsetRegistry::ToPackagePath(LevelPath);
	const UWorld* EditorWorld = ResolveEditorWorld();
	const bool bIsOpenLevel = EditorWorld && Algo::AnyOf(EditorWorld->GetLevels(), [&TargetPackagePath](const ULevel* Level)
	{
		return Level && Level->GetPackage()->GetName() == TargetPackagePath;
	});
	if (!bIsOpenLevel && UE::ToolsetRegistry::AssetIsDirty(LevelPath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Cannot load %s: the level has unsaved changes. Save the level before loading it."), *LevelPath));
		return;
	}
	Les()->LoadLevel(LevelPath, UnsavedChangesPolicy);
}

void ULevelToolset::CreateLevel(const FString& LevelPath, bool bWorldPartition)
{
	if (UE::ToolsetRegistry::AssetExists(LevelPath))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Cannot create %s: an asset already exists at that path."), *LevelPath));
		return;
	}
	// NewLevel below calls GEditor->NewMap() before it ever checks whether LevelPath is writable,
	// replacing/closing the currently-open level unconditionally. If the write-access check then
	// fails, NewLevel returns false without undoing that replacement, leaving the editor on a fresh
	// unsaved /Temp/Untitled_N level with whatever was previously open now gone. Pre-validate here
	// so a doomed request never reaches NewMap() in the first place.
	if (!UToolsetLibrary::IsPathWritable(LevelPath))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Cannot create %s: the path is not writable."), *LevelPath));
		return;
	}
	if (!Les()->NewLevel(LevelPath, bWorldPartition))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to create level %s."), *LevelPath));
	}
}

FString ULevelToolset::GetCurrentLevel()
{
	if (ReportIfPlayInEditor())
	{
		return FString();
	}
	ULevel* CurrentLevel = Les()->GetCurrentLevel();
	return CurrentLevel ? CurrentLevel->GetOutermost()->GetName() : FString();
}

TArray<TEnumAsByte<EObjectTypeQuery>> ULevelToolset::GetCollisionChannels()
{
	TArray<TEnumAsByte<EObjectTypeQuery>> Result;
	UCollisionProfile* Profile = UCollisionProfile::Get();
	for (int32 ChannelIndex = 0; ChannelIndex < ECC_MAX; ++ChannelIndex)
	{
		const EObjectTypeQuery ObjectType = Profile->ConvertToObjectType((ECollisionChannel)ChannelIndex);
		if (ObjectType != EObjectTypeQuery::ObjectTypeQuery_MAX)
		{
			Result.AddUnique(ObjectType);
		}
	}
	return Result;
}

TArray<FActorDesc> ULevelToolset::FindActors(const FActorSearchFilter& Filter)
{
	AActor* Root = Filter.Root;
	UClass* ActorType = Filter.ActorType;

	// Stored data layer references are canonical object paths (e.g. "/Game/DL/Audio.Audio"), so
	// resolve the content path to one for comparison.
	FString DataLayerPath;
	if (!Filter.DataLayer.IsEmpty())
	{
		UDataLayerAsset* Asset = ResolveDataLayerAsset(Filter.DataLayer);
		if (!Asset)
		{
			return {};
		}
		DataLayerPath = Asset->GetPathName();
	}

	if (!Filter.LevelPackage.IsEmpty())
	{
		if (Root || !Filter.Tag.IsEmpty() || !Filter.CollisionChannels.IsEmpty() || Filter.bLoadedOnly)
		{
			UKismetSystemLibrary::RaiseScriptError(
				TEXT("LevelPackage can't be combined with Root, Tag, CollisionChannels or bLoadedOnly, which need loaded actors."));
			return {};
		}
		// The path is resolved as LoadLevel resolves it, so object paths and content browser virtual paths name the
		// same level, and a level the caller can't see reads as missing rather than listing its actors.
		// FName asserts on names of NAME_SIZE characters or more, and the virtual path conversion and the checks after
		// it build one. The external actors check reads the asset registry without loading the package, and a level
		// that keeps its actors inside its own package has no descriptors to read. It also scans the package into the
		// asset registry, so it runs before the visibility check, which only applies asset class rules to known assets.
		FString LevelPackage;
		const bool bIsSavedExternalActorsLevel = Filter.LevelPackage.Len() < NAME_SIZE
			&& AssetScriptingUtils::TryConvertToInternalPath(
				UE::ToolsetRegistry::ToPackagePath(Filter.LevelPackage), LevelPackage)
			&& LevelPackage.Len() < NAME_SIZE && ULevel::GetExternalActorsPath(LevelPackage).Len() < NAME_SIZE
			&& FPackageName::IsValidLongPackageName(LevelPackage)
			&& FPackageName::DoesPackageExist(LevelPackage)
			&& ULevel::GetIsLevelUsingExternalActorsFromPackage(FName(*LevelPackage))
			&& UE::ToolsetRegistry::IsPathVisible(LevelPackage);
		if (!bIsSavedExternalActorsLevel)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%s isn't a saved level that uses external actors (one file per actor)."), *Filter.LevelPackage));
			return {};
		}
		return QuerySavedLevelActors(LevelPackage, Filter.Name, ActorType, Filter.Bounds, DataLayerPath);
	}

	TArray<FActorDesc> Descs = QueryLoadedActors(
		Root, Filter.Name, ActorType, Filter.Tag, Filter.Bounds, Filter.CollisionChannels, DataLayerPath);
	// Unloaded actors can only be filtered on descriptor-available fields, so the filters that
	// need a live actor (Root, Tag, CollisionChannels) restrict the result to loaded actors when
	// any is set. The descriptors belong to the editor world, which is not queryable during PIE.
	if (!IsPie() && !Filter.bLoadedOnly && !Root && Filter.Tag.IsEmpty() && Filter.CollisionChannels.IsEmpty())
	{
		Descs.Append(QueryUnloadedActors(Filter.Name, ActorType, Filter.Bounds, DataLayerPath));
	}
	return Descs;
}

AActor* ULevelToolset::AddToSceneFromClass(
	UClass* ActorType, const FString& Name, const FTransform& Xform,
	AActor* Parent, bool bSnapToGround, bool bAllowSingletonDuplicate)
{
	AActor* NewActor = AddActor(Name, ActorType, nullptr, Xform, Parent, bAllowSingletonDuplicate);
	if (NewActor && bSnapToGround)
	{
		SnapToGround(NewActor);
	}
	return NewActor;
}

AActor* ULevelToolset::AddToSceneFromAsset(
	const FString& AssetPath, const FString& Name, const FTransform& Xform,
	AActor* Parent, bool bSnapToGround, bool bAllowSingletonDuplicate)
{
	UObject* Obj = UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(AssetPath));
	if (!Obj)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Could not load asset at path: %s"), *AssetPath));
		return nullptr;
	}
	AActor* NewActor = AddActor(Name, nullptr, Obj, Xform, Parent, bAllowSingletonDuplicate);
	if (NewActor && bSnapToGround)
	{
		SnapToGround(NewActor);
	}
	return NewActor;
}

TArray<AActor*> ULevelToolset::ReplaceActorsWithClass(const TArray<AActor*>& Actors, UClass* ActorType)
{
	if (ReportIfPlayInEditor())
	{
		return {};
	}
	for (AActor* Actor : Actors)
	{
		if (!UE::EditorToolset::RequireEditable(Actor))
		{
			return {};
		}
	}
	TArray<AActor*> NewActors = Eas()->ReplaceActorsWithClass(Actors, ActorType);
	if (NewActors.Num() != Actors.Num())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to replace %d actor(s) with %s; see the log for details."),
			Actors.Num(), ActorType ? *ActorType->GetName() : TEXT("null")));
		return {};
	}
	return NewActors;
}

TArray<AActor*> ULevelToolset::ReplaceActorsWithAsset(
	const TArray<AActor*>& Actors, const FString& AssetPath, bool bCopySourceProperties)
{
	if (ReportIfPlayInEditor())
	{
		return {};
	}
	for (AActor* Actor : Actors)
	{
		if (!UE::EditorToolset::RequireEditable(Actor))
		{
			return {};
		}
	}
	UObject* Obj = UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(AssetPath));
	if (!Obj)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Could not load asset at path: %s"), *AssetPath));
		return {};
	}
	TArray<AActor*> NewActors = Eas()->ReplaceActorsWithAsset(Actors, Obj, bCopySourceProperties);
	if (NewActors.Num() != Actors.Num())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to replace %d actor(s) with %s; see the log for details."), Actors.Num(), *AssetPath));
		return {};
	}
	return NewActors;
}

bool ULevelToolset::RemoveFromScene(AActor* Actor)
{
	if (ReportIfPlayInEditor())
	{
		return false;
	}
	if (!UE::EditorToolset::RequireEditable(Actor))
	{
		return false;
	}
	return Eas()->DestroyActor(Actor);
}

TArray<FSceneFolderGroup> ULevelToolset::GetFolders(const FString& Name)
{
	const FFolderSnapshot Snapshot = BuildFolderSnapshot();
	TArray<FSceneFolderGroup> Result;
	for (const TPair<FGuid, TSet<FString>>& Entry : Snapshot.PathsByOwner)
	{
		TArray<FString> Paths;
		for (const FString& Path : Entry.Value)
		{
			if (Name.IsEmpty() || Path.Contains(Name, ESearchCase::IgnoreCase))
			{
				Paths.Add(Path);
			}
		}
		if (Paths.IsEmpty())
		{
			continue;
		}
		FActorDesc Owner;
		if (Entry.Key.IsValid())
		{
			if (AActor* const* Loaded = Snapshot.LoadedActors.Find(Entry.Key))
			{
				Owner = ActorToDesc(*Loaded);
			}
			else if (const FWorldPartitionActorDescInstance* const* Described = Snapshot.Descriptors.Find(Entry.Key))
			{
				Owner = FActorDesc(**Described);
			}
			else
			{
				continue;
			}
		}
		Paths.Sort();
		FSceneFolderGroup& Group = Result.AddDefaulted_GetRef();
		Group.LevelInstance = MoveTemp(Owner);
		Group.Paths = MoveTemp(Paths);
	}
	// The world's own folders first, then each level instance's.
	Result.Sort([](const FSceneFolderGroup& A, const FSceneFolderGroup& B)
	{
		const bool bAInInstance = GetInstanceGuid(A.LevelInstance).IsValid();
		const bool bBInInstance = GetInstanceGuid(B.LevelInstance).IsValid();
		if (bAInInstance != bBInInstance)
		{
			return !bAInInstance;
		}
		if (const int32 LabelOrder = A.LevelInstance.Label.Compare(B.LevelInstance.Label))
		{
			return LabelOrder < 0;
		}
		return GetInstanceGuid(A.LevelInstance) < GetInstanceGuid(B.LevelInstance);
	});
	return Result;
}

TArray<FActorDesc> ULevelToolset::GetActorsInFolder(
	const FString& FolderPath, bool bRecursive, const FActorDesc& LevelInstance)
{
	const FFolderSnapshot Snapshot = BuildFolderSnapshot();
	if (!RequireFolder(Snapshot, FolderPath, LevelInstance))
	{
		return {};
	}
	// A folder belongs to the level instance that holds it; same-named folders elsewhere are separate.
	const FGuid Owner = GetInstanceGuid(LevelInstance);
	TArray<FActorDesc> Result;
	for (const FFolderSnapshot::FMember& Member : Snapshot.Members)
	{
		if (Member.Owner == Owner
			&& (Member.Folder == FolderPath || (bRecursive && Member.Folder.StartsWith(FolderPath + TEXT("/")))))
		{
			Result.Add(Member.Actor ? ActorToDesc(Member.Actor) : FActorDesc(*Member.Desc));
		}
	}
	return Result;
}

void ULevelToolset::SetActorFolder(AActor* Actor, const FString& FolderPath)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return;
	}
	if (!UE::EditorToolset::RequireEditable(Actor))
	{
		return;
	}
	Actor->SetFolderPath(FolderPath.IsEmpty() ? NAME_None : FName(*FolderPath));
}

bool ULevelToolset::IsActorHidden(AActor* Actor)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return false;
	}
	return Actor->IsTemporarilyHiddenInEditor();
}

void ULevelToolset::SetActorHidden(AActor* Actor, bool bHidden)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return;
	}
	if (!UE::EditorToolset::RequireEditable(Actor))
	{
		return;
	}
	Actor->SetIsTemporarilyHiddenInEditor(bHidden);
}

int32 ULevelToolset::RenameFolder(const FString& OldPath, const FString& NewPath)
{
	if (ReportIfPlayInEditor())
	{
		return 0;
	}
	const FFolderSnapshot Snapshot = BuildFolderSnapshot();
	if (!RequireFolder(Snapshot, OldPath))
	{
		return 0;
	}
	if (NewPath.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("NewPath must not be empty."));
		return 0;
	}

	TArray<FString> OldFolders;
	for (const FString& Path : Snapshot.PathsByOwner.FindRef(FGuid()))
	{
		if (Path == OldPath || Path.StartsWith(OldPath + TEXT("/")))
		{
			OldFolders.Add(Path);
		}
	}
	// Deepest first, so a parent folder isn't deleted (rerooting its remaining contents) before
	// its own sub-folders have been processed.
	OldFolders.Sort([](const FString& A, const FString& B) { return A > B; });

	int32 Count = 0;
	for (AActor* Actor : Eas()->GetAllLevelActors())
	{
		if (GetOwnerInstanceGuid(Actor).IsValid())
		{
			continue;
		}
		const FString Path = GetActorFolder(Actor);
		if (Path == OldPath || Path.StartsWith(OldPath + TEXT("/")))
		{
			const FString Updated = NewPath + Path.Mid(OldPath.Len());
			Actor->SetFolderPath(FName(*Updated));
			++Count;
		}
	}
	ULevelEditorSubsystem* LevelEditorSubsystem = Les();
	for (const FString& OldFolder : OldFolders)
	{
		LevelEditorSubsystem->DeleteActorFolder(FName(*OldFolder));
	}
	return Count;
}

int32 ULevelToolset::DeleteFolder(const FString& FolderPath)
{
	if (ReportIfPlayInEditor())
	{
		return 0;
	}
	if (!RequireFolder(BuildFolderSnapshot(), FolderPath))
	{
		return 0;
	}
	FString Parent;
	int32 SlashIndex;
	if (FolderPath.FindLastChar(TEXT('/'), SlashIndex))
	{
		Parent = FolderPath.Left(SlashIndex);
	}

	int32 Count = 0;
	for (AActor* Actor : Eas()->GetAllLevelActors())
	{
		if (GetOwnerInstanceGuid(Actor).IsValid())
		{
			continue;
		}
		const FString Path = GetActorFolder(Actor);
		if (Path == FolderPath)
		{
			Actor->SetFolderPath(Parent.IsEmpty() ? NAME_None : FName(*Parent));
			++Count;
		}
		else if (Path.StartsWith(FolderPath + TEXT("/")))
		{
			const FString SubPath = Path.Mid(FolderPath.Len() + 1);
			const FString NewPath = Parent.IsEmpty() ? SubPath : (Parent + TEXT("/") + SubPath);
			Actor->SetFolderPath(FName(*NewPath));
			++Count;
		}
	}
	Les()->DeleteActorFolder(FName(*FolderPath));
	return Count;
}

TOptional<FTraceWorldHit> ULevelToolset::TraceWorld(
	const FVector& Start, const FVector& End, TOptional<TArray<AActor*>> ActorsToIgnore, TOptional<FString> CollisionProfile)
{
	return MakeTraceWorldHit(TraceWorldInternal(GetActiveWorld(), Start, End, ActorsToIgnore.Get({}), 0.0f, 0.0f, CollisionProfile.GetPtrOrNull()));
}

TOptional<FTraceWorldHit> ULevelToolset::SweepWorld(
	const FVector& Start, const FVector& End, float Radius, TOptional<float> HalfHeight,
	TOptional<TArray<AActor*>> ActorsToIgnore, TOptional<FString> CollisionProfile)
{
	const bool bValidRadius = FMath::IsFinite(Radius) && Radius > FCollisionShape::MinCapsuleRadius();
	const bool bValidHalfHeight = !HalfHeight.IsSet() || (FMath::IsFinite(*HalfHeight) && *HalfHeight >= Radius);
	if (!bValidRadius || !bValidHalfHeight)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Radius must be greater than 0, and HalfHeight must be at least Radius."));
		return TOptional<FTraceWorldHit>();
	}
	return MakeTraceWorldHit(TraceWorldInternal(GetActiveWorld(), Start, End, ActorsToIgnore.Get({}), Radius, HalfHeight.Get(Radius), CollisionProfile.GetPtrOrNull()));
}

AStaticMeshActor* ULevelToolset::MergeActors(
	const TArray<AStaticMeshActor*>& Actors, const FString& OutputPath, const FString& Name, bool bDestroySourceActors)
{
	if (ReportIfPlayInEditor())
	{
		return nullptr;
	}
	bool bHasMesh = false;
	for (AStaticMeshActor* Actor : Actors)
	{
		if (Actor && Actor->GetStaticMeshComponent() && Actor->GetStaticMeshComponent()->GetStaticMesh())
		{
			bHasMesh = true;
			break;
		}
	}
	if (!bHasMesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT(
			"MergeActors needs at least one actor with a static mesh assigned; merging actors that have no "
			"mesh produces no geometry and crashes the merge tool. Assign meshes or pass different actors."));
		return nullptr;
	}

	FMergeStaticMeshActorsOptions Options;
	Options.BasePackageName = OutputPath;
	if (!Name.IsEmpty())
	{
		Options.NewActorLabel = Name;
	}
	else
	{
		int32 SlashIndex;
		Options.NewActorLabel = OutputPath.FindLastChar(TEXT('/'), SlashIndex) ? OutputPath.Mid(SlashIndex + 1) : OutputPath;
	}
	Options.bDestroySourceActors = bDestroySourceActors;
	Options.bSpawnMergedActor = true;

	UStaticMeshEditorSubsystem* Smes = GEditor ? GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>() : nullptr;
	AStaticMeshActor* Merged = nullptr;
	const bool bSuccess = Smes && Smes->MergeStaticMeshActors(Actors, Options, Merged);
	if (!bSuccess || !Merged)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("MergeActors failed to produce a merged actor."));
		return nullptr;
	}
	return Merged;
}

bool ULevelInstanceAsyncResult::SetValue(ALevelInstance* InValue)
{
	return MaybeBroadcastSuccessfulCompletion(TObjectPtr<ALevelInstance>(InValue), Value);
}

ULevelInstanceAsyncResult* ULevelToolset::CreateLevelInstance(
	const FString& LevelPath, const FString& Name, const FTransform& Xform, AActor* Parent)
{
	using namespace UE::AsyncFunctionResult;

	// Checked before the asset lookups below, which log errors while PIE is active.
	if (IsPie())
	{
		return MakeErrorResult<ULevelInstanceAsyncResult>(TEXT("Cannot create actors while PIE is active."));
	}
	if (!UE::ToolsetRegistry::AssetExists(LevelPath))
	{
		return MakeErrorResult<ULevelInstanceAsyncResult>(
			FString::Printf(TEXT("Cannot create level instance: %s does not exist."), *LevelPath));
	}
	UObject* WorldObject = UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(LevelPath));
	UWorld* WorldAsset = Cast<UWorld>(WorldObject);
	if (!WorldAsset)
	{
		return MakeErrorResult<ULevelInstanceAsyncResult>(
			FString::Printf(TEXT("Could not load level asset at path: %s"), *LevelPath));
	}
	// AddActor raises its own errors; report them on the result instead of raising them here.
	FScopedScriptExceptionCapture AddActorErrors;
	AActor* Actor = AddActor(Name, ALevelInstance::StaticClass(), nullptr, Xform, Parent, false);
	AddActorErrors.StopCapturing();
	if (!Actor)
	{
		const FString AddActorError = AddActorErrors.GetCapturedMessage();
		return MakeErrorResult<ULevelInstanceAsyncResult>(AddActorError.IsEmpty()
			? FString::Printf(TEXT("Failed to create a level instance actor named %s."), *Name)
			: AddActorError);
	}
	ALevelInstance* LevelInstanceActor = CastChecked<ALevelInstance>(Actor);
	if (!LevelInstanceActor->SetWorldAsset(TSoftObjectPtr<UWorld>(WorldAsset)))
	{
		Eas()->DestroyActor(Actor);
		return MakeErrorResult<ULevelInstanceAsyncResult>(
			FString::Printf(TEXT("Failed to assign level %s to the level instance."), *LevelPath));
	}

	ULevelInstanceAsyncResult* Result = NewObject<ULevelInstanceAsyncResult>();

	// Nothing to wait for if loading is disabled; the level instance simply stays unloaded.
	if (!LevelInstanceActor->IsLoadingEnabled())
	{
		Result->SetValue(LevelInstanceActor);
		return Result;
	}

	// SetWorldAsset only assigns the asset; requesting the load is what the editor's own placement
	// does next. The subsystem performs it on a later streaming update, so complete once it has.
	LevelInstanceActor->LoadLevelInstance();
	constexpr double LoadTimeoutSeconds = 30.0;
	const double Deadline = FPlatformTime::Seconds() + LoadTimeoutSeconds;
	FTSTicker::GetCoreTicker().AddTicker(TEXT("LevelToolset.CreateLevelInstance"), 0.0f,
		[Result = TStrongObjectPtr<ULevelInstanceAsyncResult>(Result),
		 WeakLevelInstance = TWeakObjectPtr<ALevelInstance>(LevelInstanceActor), Deadline, LevelPath](float) mutable
		{
			ALevelInstance* LevelInstance = WeakLevelInstance.Get();
			if (!LevelInstance)
			{
				Result->SetError(TEXT("The level instance was destroyed before its level finished loading."));
				return false;
			}
			if (IsLevelInstanceContentLoaded(*LevelInstance))
			{
				Result->SetValue(LevelInstance);
				return false;
			}
			// Only give up once the subsystem has stopped loading it; a slow load isn't a failure.
			const UWorld* World = LevelInstance->GetWorld();
			const ULevelInstanceSubsystem* Subsystem = World ? World->GetSubsystem<ULevelInstanceSubsystem>() : nullptr;
			const bool bLoading = Subsystem && Subsystem->IsLoading(LevelInstance);
			if (!bLoading && FPlatformTime::Seconds() > Deadline)
			{
				bool bRemoved = false;
				{
					UE::AsyncFunctionResult::FScopedCaptureStep CaptureStep(Result.Get());
					// Refused while PIE is active, which can start during the wait.
					bRemoved = Eas()->DestroyActor(LevelInstance);
				}
				Result->SetError(FString::Printf(
					TEXT("Level %s did not finish loading in time; the level instance %s."), *LevelPath,
					bRemoved ? TEXT("was removed") : TEXT("could not be removed and is still in the level")));
				return false;
			}
			return true;
		});
	return Result;
}

namespace
{
	// UE 5.9: a destroyed actor, or one whose world is being torn down, is refused like a non-level-instance
	// actor: the level instance subsystem of a world being unloaded must not be asked to load, unload or edit it.
	template <typename ActorType>
	auto CastUsableLevelInstance(ActorType* LevelInstance) -> decltype(Cast<ILevelInstanceInterface>(LevelInstance))
	{
		if (!IsValid(LevelInstance) || LevelInstance->IsUnreachable())
		{
			return nullptr;
		}
		const UWorld* World = LevelInstance->GetWorld();
		if (!World || World->bIsTearingDown)
		{
			return nullptr;
		}
		return Cast<ILevelInstanceInterface>(LevelInstance);
	}
}

void ULevelToolset::EditLevelInstance(AActor* LevelInstance)
{
	ILevelInstanceInterface* Interface = CastUsableLevelInstance(LevelInstance);
	if (!Interface)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("LevelInstance must be a valid actor, in a world that is not being unloaded, that implements LevelInstanceInterface."));
		return;
	}
	ULevelInstanceSubsystem* Subsystem = UWorld::GetSubsystem<ULevelInstanceSubsystem>(LevelInstance->GetWorld());
	bool bEntered = false;
	if (Subsystem)
	{
		if (Subsystem->IsEditingLevelInstance(Interface))
		{
			bEntered = true;
		}
		else if (Subsystem->CanEditLevelInstance(Interface))
		{
			Subsystem->EditLevelInstance(Interface);
			bEntered = true;
		}
	}
	if (!bEntered)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to enter edit mode for level instance '%s'. Another level instance may already be in edit mode."),
			*LevelInstance->GetName()));
	}
}

void ULevelToolset::CommitLevelInstance(AActor* LevelInstance, bool bDiscard)
{
	ILevelInstanceInterface* Interface = CastUsableLevelInstance(LevelInstance);
	if (!Interface)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("LevelInstance must be a valid actor, in a world that is not being unloaded, that implements LevelInstanceInterface."));
		return;
	}
	if (!bDiscard)
	{
		// Pre-save so the commit's save dialog isn't silently declined in unattended
		// environments, leaving edit mode active. Deliberately blanket (every dirty package in
		// the editor, not just this level instance's own): no safe way to narrow this to just the
		// level instance's own packages exists today.
		UEditorLoadingAndSavingUtils::SaveDirtyPackages(true, true);
	}

	ULevelInstanceSubsystem* Subsystem = UWorld::GetSubsystem<ULevelInstanceSubsystem>(LevelInstance->GetWorld());
	auto TryCommit = [Subsystem, Interface](bool bDiscardEdits)
	{
		return Subsystem && Subsystem->CanCommitLevelInstance(Interface)
			&& Subsystem->CommitLevelInstance(Interface, bDiscardEdits);
	};

	if (!TryCommit(bDiscard))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to commit '%s'. The level instance may not be in edit mode."),
			*LevelInstance->GetActorLabel()));
		return;
	}
	// A save commit (bDiscard=false) does not always exit edit mode synchronously. If the level
	// instance is still in edit mode after saving, force-exit by discarding - safe because all
	// changes were already written to disk above.
	if (!bDiscard && Subsystem && Subsystem->IsEditingLevelInstance(Interface))
	{
		if (!TryCommit(true))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Failed to exit edit mode for '%s' after saving."), *LevelInstance->GetActorLabel()));
		}
	}
}

namespace
{
	// Neither loaded nor on its way to being loaded.
	bool IsLevelInstanceUnloaded(const AActor* LevelInstance, const ILevelInstanceInterface& Interface)
	{
		const UWorld* World = LevelInstance->GetWorld();
		const ULevelInstanceSubsystem* Subsystem = World ? World->GetSubsystem<ULevelInstanceSubsystem>() : nullptr;
		return !Interface.IsLoaded() && !(Subsystem && Subsystem->IsLoading(&Interface));
	}

	// Completes Result once the level instance is loaded (bLoaded) or fully unloaded.
	void CompleteWhenLevelInstanceLoaded(UAsyncFunctionResultVoid* Result, AActor* LevelInstance, bool bLoaded)
	{
		constexpr double TimeoutSeconds = 30.0;
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("LevelToolset.LevelInstanceLoadState"), 0.0f,
			[Result = TStrongObjectPtr<UAsyncFunctionResultVoid>(Result),
			 WeakLevelInstance = TWeakObjectPtr<AActor>(LevelInstance), bLoaded, Deadline](float)
			{
				const AActor* Actor = WeakLevelInstance.Get();
				const ILevelInstanceInterface* Interface = CastUsableLevelInstance(Actor);
				if (!Interface)
				{
					Result->SetError(TEXT("The level instance was destroyed, or its world unloaded, before the operation finished."));
					return false;
				}
				if (bLoaded ? IsLevelInstanceContentLoaded(*Interface) : IsLevelInstanceUnloaded(Actor, *Interface))
				{
					Result->SetCompleted();
					return false;
				}
				// A load still in progress isn't a failure, however long it takes.
				const UWorld* World = Actor->GetWorld();
				const ULevelInstanceSubsystem* Subsystem = World ? World->GetSubsystem<ULevelInstanceSubsystem>() : nullptr;
				const bool bStillLoading = bLoaded && Subsystem && Subsystem->IsLoading(Interface);
				if (!bStillLoading && FPlatformTime::Seconds() > Deadline)
				{
					Result->SetError(bLoaded ? TEXT("The level instance did not finish loading in time.")
						: TEXT("The level instance did not finish unloading in time."));
					return false;
				}
				return true;
			});
	}
}

UAsyncFunctionResultVoid* ULevelToolset::LoadLevelInstance(AActor* LevelInstance)
{
	using namespace UE::AsyncFunctionResult;

	if (IsPie())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Cannot load level instances while PIE is active."));
	}
	ILevelInstanceInterface* Interface = CastUsableLevelInstance(LevelInstance);
	if (!Interface)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(
			TEXT("LevelInstance must be a valid actor, in a world that is not being unloaded, that implements LevelInstanceInterface."));
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (Interface->IsInAnyEditMode())
	{
		Result->SetCompleted();
		return Result;
	}
	if (!Interface->IsLoadingEnabled())
	{
		if (Interface->IsLoaded())
		{
			Result->SetCompleted();
		}
		else
		{
			Result->SetError(FString::Printf(TEXT("Loading is disabled for level instance '%s'."), *LevelInstance->GetName()));
		}
		return Result;
	}
	// Requested even when already loaded, which cancels an unload that hasn't run yet.
	Interface->LoadLevelInstance();
	if (Interface->IsLoaded())
	{
		Result->SetCompleted();
		return Result;
	}
	CompleteWhenLevelInstanceLoaded(Result, LevelInstance, /*bLoaded=*/true);
	return Result;
}

UAsyncFunctionResultVoid* ULevelToolset::UnloadLevelInstance(AActor* LevelInstance)
{
	using namespace UE::AsyncFunctionResult;

	if (IsPie())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Cannot unload level instances while PIE is active."));
	}
	ILevelInstanceInterface* Interface = CastUsableLevelInstance(LevelInstance);
	if (!Interface)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(
			TEXT("LevelInstance must be a valid actor, in a world that is not being unloaded, that implements LevelInstanceInterface."));
	}
	// Checked first because an instance being edited reports as not loaded.
	if (Interface->IsInAnyEditMode() || Interface->HasChildEdit() || Interface->HasDirtyChildren())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(FString::Printf(
			TEXT("Cannot unload level instance '%s' while it, or a level instance inside it, is being edited."),
			*LevelInstance->GetName()));
	}
	// Requested even when not loaded, which cancels a load that hasn't run yet.
	Interface->UnloadLevelInstance();
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (IsLevelInstanceUnloaded(LevelInstance, *Interface))
	{
		Result->SetCompleted();
		return Result;
	}
	CompleteWhenLevelInstanceLoaded(Result, LevelInstance, /*bLoaded=*/false);
	return Result;
}

bool ULevelToolset::IsLevelInstanceLoaded(AActor* LevelInstance)
{
	const ILevelInstanceInterface* Interface = CastUsableLevelInstance(LevelInstance);
	if (!Interface)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("LevelInstance must be a valid actor, in a world that is not being unloaded, that implements LevelInstanceInterface."));
		return false;
	}
	return IsLevelInstanceContentLoaded(*Interface);
}

FString ULevelToolset::GetLevelInstanceLevel(const FActorDesc& LevelInstance)
{
	if (!LevelInstance.NativeClass || !LevelInstance.NativeClass->ImplementsInterface(ULevelInstanceInterface::StaticClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s is not a level instance."), *LevelInstance.Label.ToString()));
		return FString();
	}

	FName LevelPackage;
	const FGuid InstanceGuid = GetInstanceGuid(LevelInstance);
	// A loaded level instance answers with its current level, unsaved changes included. A repeated level's descriptors
	// share an actor path, so this can find another placement's actor.
	const AActor* LoadedActor = Cast<AActor>(FSoftObjectPath(LevelInstance.ActorPath.ToString()).ResolveObject());
	if (!LoadedActor || LoadedActor->GetActorInstanceGuid() != InstanceGuid)
	{
		// Loading an actor inside a level instance can move it to another path, so it is looked up by instance guid. A copy
		// of a map keeps its actor guids, so the actor only answers from its own package, or from an instanced level, whose
		// package is a temporary one that can't be compared.
		const TMap<FGuid, AActor*> LoadedActors = FindLoadedActors({ InstanceGuid });
		AActor* const* Found = LoadedActors.Find(InstanceGuid);
		const bool bIsSameActor = Found && (LevelInstance.ActorPackage.IsNone()
			|| LevelInstance.ActorPackage == (*Found)->GetPackage()->GetFName()
			|| ((*Found)->GetLevel() && (*Found)->GetLevel()->IsInstancedLevel()));
		LoadedActor = bIsSameActor ? *Found : nullptr;
	}
	if (LoadedActor)
	{
		// The world asset's path, read without resolving the soft pointer, so nothing is loaded.
		const ILevelInstanceInterface* Interface = Cast<ILevelInstanceInterface>(LoadedActor);
		if (Interface && Interface->IsWorldAssetValid())
		{
			LevelPackage = FName(Interface->GetWorldAssetPackage());
		}
	}
	// A loaded actor without a valid world asset may still have a descriptor that names its level.
	if (LevelPackage.IsNone())
	{
		// A copy of a map keeps its actor guids, so an editor-world descriptor only answers when its package matches. The
		// package of an actor in an instanced level is a temporary one that can't be compared, so it matches any descriptor.
		const bool bIsTempPackage = !LevelInstance.ActorPackage.IsNone() && FPackageName::IsTempPackage(LevelInstance.ActorPackage.ToString());
		const auto IsSameActor = [&LevelInstance, bIsTempPackage](const FWorldPartitionActorDescInstance* Candidate)
		{
			return Candidate && (LevelInstance.ActorPackage.IsNone() || bIsTempPackage || LevelInstance.ActorPackage == Candidate->GetActorPackage());
		};
		const FWorldPartitionActorDescInstance* Desc = FindLevelInstanceDesc(InstanceGuid);
		if (IsSameActor(Desc))
		{
			LevelPackage = Desc->GetChildContainerPackage();
		}
		// The saved descriptor is checked before a search of every editor-world descriptor, which is slow on a large map.
		// It also answers for a level instance that isn't in the editor world, such as one FindActors read from a level
		// that isn't open. A temporary package has no saved descriptor.
		if (LevelPackage.IsNone() && !LevelInstance.ActorPackage.IsNone() && !bIsTempPackage)
		{
			TArray<FAssetData> AssetDataList;
			IAssetRegistry::GetChecked().GetAssetsByPackageName(LevelInstance.ActorPackage, AssetDataList, /*bIncludeOnlyOnDiskAssets=*/true);
			for (const FAssetData& AssetData : AssetDataList)
			{
				const TUniquePtr<FWorldPartitionActorDesc> SavedDesc = FWorldPartitionActorDescUtils::GetActorDescriptorFromAssetData(AssetData);
				if (SavedDesc && SavedDesc->GetGuid() == LevelInstance.Guid)
				{
					LevelPackage = SavedDesc->GetChildContainerPackage();
					break;
				}
			}
		}
		// A level instance that streams its level has no child container, and one without a package has no saved
		// descriptor to find, so only a search of every descriptor finds them.
		if (LevelPackage.IsNone())
		{
			Desc = FindActorDescByInstanceGuid(InstanceGuid);
			if (IsSameActor(Desc))
			{
				LevelPackage = Desc->GetChildContainerPackage();
			}
		}
	}

	if (LevelPackage.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No level found for level instance %s."), *LevelInstance.Label.ToString()));
		return FString();
	}
	return LevelPackage.ToString();
}

FActorDesc ULevelToolset::GetParentLevelInstance(const FActorDesc& Actor)
{
	// Every descriptor made by the toolset records its parent, so one that doesn't is malformed.
	if (!Actor.ParentInstanceGuid.IsSet())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("The descriptor of %s does not record its parent. Use a descriptor returned by a LevelToolset function, such as FindActors."),
			*Actor.Label.ToString()));
		return FActorDesc();
	}
	// An invalid parent means the actor is not inside a level instance.
	const FGuid ParentInstanceGuid = Actor.ParentInstanceGuid.GetValue();
	if (!ParentInstanceGuid.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Actor %s is not inside a level instance."), *Actor.Label.ToString()));
		return FActorDesc();
	}

	// The descriptor leads straight to the parent, whether or not it is loaded.
	if (const FWorldPartitionActorDescInstance* ParentDesc = FindLevelInstanceDesc(ParentInstanceGuid))
	{
		// A repeated level's descriptors share an actor path, so this can find another placement's actor.
		AActor* LoadedParent = ParentDesc->GetActor();
		return LoadedParent && LoadedParent->GetActorInstanceGuid() == ParentInstanceGuid
			? ActorToDesc(LoadedParent)
			: FActorDesc(*ParentDesc);
	}

	// Without a descriptor, as in PIE or a level that isn't World Partition, only a loaded parent can answer.
	const TMap<FGuid, AActor*> LoadedParents = FindLoadedActors({ParentInstanceGuid});
	if (AActor* const* LoadedParent = LoadedParents.Find(ParentInstanceGuid))
	{
		return ActorToDesc(*LoadedParent);
	}
	// A level instance that is unloaded and has no child container, as when it streams its level, still has its
	// own descriptor, which only a search of every descriptor finds.
	if (const FWorldPartitionActorDescInstance* ParentDesc = FindActorDescByInstanceGuid(ParentInstanceGuid))
	{
		return FActorDesc(*ParentDesc);
	}
	// Descriptors belong to the editor world, which isn't queryable during PIE.
	UKismetSystemLibrary::RaiseScriptError(IsPie()
		? FString::Printf(
			TEXT("Cannot look up the level instance of %s while PIE is active, because it is not loaded."),
			*Actor.Label.ToString())
		: FString::Printf(
			TEXT("No actor descriptor found for the level instance containing %s."), *Actor.Label.ToString()));
	return FActorDesc();
}

FString ULevelToolset::GetActorAssetPath(AActor* Actor)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return FString();
	}
	const FString PackagePath = Actor->GetPackage()->GetPathName();
	if (IsExternalActor(Actor))
	{
		return FString::Printf(TEXT("%s.%s"), *PackagePath, *Actor->GetName());
	}
	return PackagePath;
}

FString ULevelToolset::Diff(const FString& OldScenePath, const FString& NewScenePath)
{
	AActor* OldActor = LoadSceneActor(OldScenePath);
	if (!OldActor)
	{
		return FString();
	}
	AActor* NewActor = LoadSceneActor(NewScenePath);
	if (!NewActor)
	{
		return FString();
	}
	return UE::EditorToolset::DiffActors(OldActor, NewActor);
}

void ULevelToolset::SaveActor(AActor* Actor)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return;
	}
	if (!IsExternalActor(Actor))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("'%s' is not an external actor asset and cannot be saved individually. Save the level instead."),
			*Actor->GetActorLabel()));
		return;
	}
	// OFPA external actor packages live in __ExternalActors__/ and are not indexed by the
	// user-facing asset registry, so save the package directly.
	const TArray<UPackage*> Packages = {Actor->GetPackage()};
	if (!UEditorLoadingAndSavingUtils::SavePackages(Packages, false))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to save '%s'."), *Actor->GetActorLabel()));
	}
}

void ULevelToolset::SaveCurrentLevel()
{
	if (ReportIfPlayInEditor())
	{
		return;
	}
	// No IsPathWritable check: this saves the open level in place and takes no destination path.
	if (!Les()->SaveCurrentLevel())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to save the current level. Check the editor log for the reason."));
	}
}

UDataLayerAsset* ULevelToolset::CreateDataLayerAsset(const FString& AssetPath, bool bIsRuntime)
{
	if (UE::ToolsetRegistry::AssetExists(AssetPath))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Cannot create %s: an asset already exists at that path."), *AssetPath));
		return nullptr;
	}
	FString Folder, Name;
	AssetPath.Split(TEXT("/"), &Folder, &Name, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	UObject* Asset = UE::ToolsetRegistry::CreateAsset(Folder, Name, UDataLayerAsset::StaticClass(), NewObject<UDataLayerFactory>());
	UDataLayerAsset* DataLayerAsset = Cast<UDataLayerAsset>(Asset);
	if (!DataLayerAsset)
	{
		return nullptr; // CreateAsset already raised.
	}
	DataLayerAsset->SetType(bIsRuntime ? EDataLayerType::Runtime : EDataLayerType::Editor);
	return DataLayerAsset;
}

TArray<UDataLayerInstance*> ULevelToolset::GetDataLayers()
{
	return Dls()->GetAllDataLayers();
}

TArray<FActorDesc> ULevelToolset::GetActorsInDataLayer(const FString& AssetPath)
{
	UDataLayerInstance* Instance = RequireDataLayerInstance(AssetPath);
	if (!Instance)
	{
		return {};
	}
	TArray<FActorDesc> Result;
	for (AActor* Actor : Dls()->GetActorsFromDataLayer(Instance))
	{
		if (Actor)
		{
			Result.Add(ActorToDesc(Actor));
		}
	}
	return Result;
}

void ULevelToolset::AddActorsToDataLayer(const TArray<AActor*>& Actors, const FString& AssetPath)
{
	UDataLayerInstance* Instance = ResolveOrCreateInstance(AssetPath);
	if (!Instance)
	{
		return;
	}
	Dls()->AddActorsToDataLayers(Actors, {Instance});
}

void ULevelToolset::RemoveActorsFromDataLayer(const TArray<AActor*>& Actors, const FString& AssetPath)
{
	UDataLayerInstance* Instance = RequireDataLayerInstance(AssetPath);
	if (!Instance)
	{
		return;
	}
	Dls()->RemoveActorsFromDataLayers(Actors, {Instance});
}

UDataLayerEditorSubsystem* ULevelToolset::Dls()
{
	return UDataLayerEditorSubsystem::Get();
}

UEditorActorSubsystem* ULevelToolset::Eas()
{
	return GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;
}

UUnrealEditorSubsystem* ULevelToolset::Ues()
{
	return GEditor ? GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>() : nullptr;
}

ULevelEditorSubsystem* ULevelToolset::Les()
{
	return GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
}

bool ULevelToolset::IsPie()
{
	UUnrealEditorSubsystem* Subsystem = Ues();
	return Subsystem && Subsystem->GetGameWorld() != nullptr;
}

bool ULevelToolset::ReportIfPlayInEditor()
{
	if (IsPie())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Not available while PIE is active."));
		return true;
	}
	return false;
}

UWorld* ULevelToolset::GetActiveWorld()
{
	return ResolveActiveWorld();
}

UDataLayerAsset* ULevelToolset::ResolveDataLayerAsset(const FString& AssetPath)
{
	UDataLayerAsset* Asset = Cast<UDataLayerAsset>(UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(AssetPath)));
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No data layer asset found at %s."), *AssetPath));
		return nullptr;
	}
	return Asset;
}

UDataLayerInstance* ULevelToolset::RequireDataLayerInstance(const FString& AssetPath)
{
	UDataLayerAsset* Asset = ResolveDataLayerAsset(AssetPath);
	if (!Asset)
	{
		return nullptr;
	}
	UDataLayerInstance* Instance = Dls()->GetDataLayerInstance(Asset);
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Data layer %s has no instance in the current world. Assign it to an actor with "
			"AddActorsToDataLayer to create one."), *AssetPath));
		return nullptr;
	}
	return Instance;
}

UDataLayerInstance* ULevelToolset::ResolveOrCreateInstance(const FString& AssetPath)
{
	UDataLayerAsset* Asset = ResolveDataLayerAsset(AssetPath);
	if (!Asset)
	{
		return nullptr;
	}
	UDataLayerEditorSubsystem* Subsystem = Dls();
	UDataLayerInstance* Instance = Subsystem->GetDataLayerInstance(Asset);
	if (!Instance)
	{
		FDataLayerCreationParameters Params;
		Params.DataLayerAsset = Asset;
		Instance = Subsystem->CreateDataLayerInstance(Params);
		// A null asset on the parameters silently yields a private (asset-less) instance, so
		// confirm the asset bound rather than trusting the call.
		if (!Instance || Instance->GetAsset() != Asset)
		{
			UKismetSystemLibrary::RaiseScriptError(
				FString::Printf(TEXT("Failed to create a data layer instance for %s."), *AssetPath));
			return nullptr;
		}
	}
	return Instance;
}

TSet<FString> ULevelToolset::ActorDataLayerPaths(AActor* Actor)
{
	TSet<FString> Paths;
	for (const UDataLayerAsset* Asset : Actor->GetDataLayerAssets(false))
	{
		if (Asset)
		{
			Paths.Add(Asset->GetPathName());
		}
	}
	return Paths;
}

bool ULevelToolset::IsExternalActor(AActor* Actor)
{
	return Actor->GetPackage() != Actor->GetOuter()->GetOutermost();
}

bool ULevelToolset::RequireNoExistingSingleton(UClass* ActorClass)
{
	if (!ActorClass)
	{
		return true;
	}
	UClass* Base = nullptr;
	for (UClass* Singleton : SingletonActorClasses())
	{
		if (ActorClass->IsChildOf(Singleton))
		{
			Base = Singleton;
			break;
		}
	}
	if (!Base)
	{
		return true;
	}
	FActorSearchFilter Filter;
	Filter.ActorType = Base;
	const TArray<FActorDesc> Existing = FindActors(Filter);
	if (!Existing.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is a singleton-by-convention actor and the level already has one ('%s'). A second instance "
			"triggers \"MapCheck: Multiple %s actors active\" warnings and visual artifacts. Get the existing "
			"actor with FindActors(ActorType=...) and configure it, or pass bAllowSingletonDuplicate=true to "
			"force another instance."),
			*Base->GetName(), *Existing[0].Label.ToString(), *Base->GetName()));
		return false;
	}
	return true;
}

AActor* ULevelToolset::AddActor(
	const FString& Name, UClass* ActorClass, UObject* SourceObject, const FTransform& Transform,
	AActor* Parent, bool bAllowSingletonDuplicate)
{
	if (ReportIfPlayInEditor())
	{
		return nullptr;
	}

	// Guard against duplicating a singleton-by-convention actor, whether it is spawned from a
	// class or from an asset (e.g. a Blueprint) that derives from one. A non-actor asset resolves
	// to a class that matches no singleton, so the guard no-ops for it.
	if (!bAllowSingletonDuplicate)
	{
		UClass* CheckClass = ActorClass;
		if (!CheckClass && SourceObject)
		{
			// SourceObject can itself be a UClass (e.g. loaded from a native class path like
			// "/Script/Engine.DirectionalLight"), in which case it IS the class to check, not
			// SourceObject->GetClass() (which would return UClass's own metaclass).
			if (UClass* SourceClass = Cast<UClass>(SourceObject))
			{
				CheckClass = SourceClass;
			}
			else if (UBlueprint* Blueprint = Cast<UBlueprint>(SourceObject))
			{
				CheckClass = Blueprint->GeneratedClass.Get();
			}
			else
			{
				CheckClass = SourceObject->GetClass();
			}
		}
		if (!RequireNoExistingSingleton(CheckClass))
		{
			return nullptr;
		}
	}

	// The actor is spawned into the active world, and attaching it across worlds would leave it pointing
	// into one that is not saved with it - e.g. a parent resolved by path into a level that is not open.
	if (Parent && Parent->GetWorld() != GetActiveWorld())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Cannot attach to \"%s\": it is in %s, which is not the open level. Load that level first."),
			*Parent->GetActorLabel(), Parent->GetLevel() ? *Parent->GetLevel()->GetPackage()->GetName() : *Parent->GetPathName()));
		return nullptr;
	}
	UE::EditorToolset::ReconcileWorldTransform(Parent);

	// Spawn functions take a world-space position. When a parent is provided, Transform is
	// relative, so convert its translation to world space.
	const FVector ActorPosition = Parent
		? Parent->GetActorTransform().TransformPosition(Transform.GetTranslation())
		: Transform.GetTranslation();

	AActor* NewActor = ActorClass
		? Eas()->SpawnActorFromClass(ActorClass, ActorPosition)
		: Eas()->SpawnActorFromObject(SourceObject, ActorPosition);
	if (!NewActor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Cannot create Actor from %s."),
			ActorClass ? *ActorClass->GetPathName() : (SourceObject ? *SourceObject->GetPathName() : TEXT("null"))));
		return nullptr;
	}

	// When a parent is provided, attach first then set the transform as relative so Transform is
	// interpreted in the parent's local space. Without a parent, set world space.
	if (Parent)
	{
		NewActor->AttachToActor(Parent, FAttachmentTransformRules::KeepWorldTransform);
		UE::EditorToolset::SetActorTransform(NewActor, Transform, false);
	}
	else
	{
		UE::EditorToolset::SetActorTransform(NewActor, Transform, true);
	}

	// Sets the human-facing name.
	NewActor->SetActorLabel(Name);

	return NewActor;
}

TOptional<FHitResult> ULevelToolset::TraceWorldInternal(
	UWorld* World, const FVector& Start, const FVector& End, const TArray<AActor*>& ActorsToIgnore,
	float Radius, float HalfHeight, const FString* CollisionProfile)
{
	if (World == nullptr)
	{
		return TOptional<FHitResult>();
	}
	ECollisionChannel Channel = ECC_Visibility;
	FCollisionResponseParams ResponseParams;
	if (CollisionProfile != nullptr)
	{
		const UCollisionProfile* Profiles = UCollisionProfile::Get();
		// FNAME_Find, since a name that does not exist yet cannot be a profile.
		const FName ProfileName(**CollisionProfile, FNAME_Find);
		FCollisionResponseTemplate Profile;
		bool bFoundProfile = Profiles->GetProfileTemplate(ProfileName, Profile);
		if (!bFoundProfile)
		{
			// A name that is not a profile may be the old name of one, as in UCollisionProfile::GetChannelAndResponseParams.
			const FName* RedirectedName = Profiles->LookForProfileRedirect(ProfileName);
			bFoundProfile = RedirectedName != nullptr && Profiles->GetProfileTemplate(*RedirectedName, Profile);
		}
		if (!bFoundProfile)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a collision profile."), **CollisionProfile));
			return TOptional<FHitResult>();
		}
		if (!CollisionEnabledHasQuery(Profile.CollisionEnabled))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Collision profile '%s' has collision queries disabled."), **CollisionProfile));
			return TOptional<FHitResult>();
		}
		Channel = Profile.ObjectType;
		ResponseParams = FCollisionResponseParams(Profile.ResponseToChannels);
	}
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TraceWorld), CollisionProfile == nullptr);
	QueryParams.AddIgnoredActors(ActorsToIgnore);
	FHitResult Hit;
	// SweepSingleByChannel traces a line when the shape has no radius.
	const bool bHit = World->SweepSingleByChannel(
		Hit, Start, End, FQuat::Identity, Channel, FCollisionShape::MakeCapsule(Radius, HalfHeight),
		QueryParams, ResponseParams);
	return bHit ? TOptional<FHitResult>(Hit) : TOptional<FHitResult>();
}

FString ULevelToolset::GetActorFolder(AActor* Actor)
{
	const FName Folder = Actor->GetFolderPath();
	return Folder.IsNone() ? FString() : Folder.ToString();
}

bool ULevelToolset::IsInterfaceClass(UClass* ActorType)
{
	return ActorType && ActorType->IsChildOf(UInterface::StaticClass());
}

FActorDesc ULevelToolset::ActorToDesc(AActor* Actor)
{
	FActorDesc Desc;
	Desc.Guid = Actor->GetActorGuid();
	Desc.InstanceGuid = Actor->GetActorInstanceGuid();
	Desc.ParentInstanceGuid = GetOwnerInstanceGuid(Actor);
	UClass* NativeClass = Actor->GetClass();
	while (!NativeClass->IsNative())
	{
		NativeClass = NativeClass->GetSuperClass();
	}
	Desc.NativeClass = NativeClass;
	Desc.Class = FSoftObjectPath(Actor->GetClass()->GetPathName());
	Desc.Name = FName(*Actor->GetName());
	Desc.Label = FName(*Actor->GetActorLabel());
	Desc.Bounds = UE::EditorToolset::GetActorBounds(Actor);
	Desc.RuntimeGrid = Actor->GetRuntimeGrid();
	Desc.bIsSpatiallyLoaded = Actor->GetIsSpatiallyLoaded();
	Desc.bActorIsEditorOnly = Actor->IsEditorOnly();
	Desc.ActorPackage = Actor->GetPackage()->GetFName();
	Desc.ActorPath = FName(*Actor->GetPathName());
	Desc.FolderPath = Actor->GetFolderPath();
	for (const FString& DataLayerPath : ActorDataLayerPaths(Actor))
	{
		Desc.DataLayerAssets.Add(FSoftObjectPath(DataLayerPath));
	}
	return Desc;
}

TArray<FActorDesc> ULevelToolset::QueryLoadedActors(
	AActor* Root, const FString& Name, UClass* ActorType, const FString& Tag,
	const FBox& Bounds, const TArray<TEnumAsByte<EObjectTypeQuery>>& CollisionChannels,
	const FString& DataLayer)
{
	// An interface class (e.g. LevelInstanceInterface) is not in any actor's parent chain, so
	// IsChildOf never matches it. Interface types use the implements-interface checks.
	const bool bIsInterface = IsInterfaceClass(ActorType);

	auto MatchesClass = [ActorType, bIsInterface](AActor* Actor)
	{
		if (!ActorType)
		{
			return true;
		}
		if (bIsInterface)
		{
			return UKismetSystemLibrary::DoesClassImplementInterface(Actor->GetClass(), ActorType);
		}
		return UKismetMathLibrary::ClassIsChildOf(Actor->GetClass(), ActorType);
	};

	TOptional<TArray<AActor*>> Candidates;
	if (Root)
	{
		TArray<AActor*> Attached;
		Root->GetAttachedActors(Attached);
		Attached.Add(Root);
		Candidates = MoveTemp(Attached);
	}

	const bool bHasBounds = Bounds.IsValid != 0;
	TArray<AActor*> Actors;
	if (bHasBounds && !CollisionChannels.IsEmpty())
	{
		const FVector Center = (Bounds.Min + Bounds.Max) * 0.5;
		const FVector Extent = (Bounds.Max - Bounds.Min) * 0.5;
		// BoxOverlapActors filters by an IsA class test, which can't express an interface. For an
		// interface, overlap on all actors and post-filter with MatchesClass; otherwise the
		// overlap query already applied the class filter.
		UClass* ClassFilter = bIsInterface ? AActor::StaticClass() : (ActorType ? ActorType : AActor::StaticClass());
		TArray<AActor*> Overlapped;
		UKismetSystemLibrary::BoxOverlapActors(
			GetActiveWorld(), Center, Extent, CollisionChannels, ClassFilter, {}, Overlapped);
		const TSet<AActor*> OverlapSet(Overlapped);
		if (Candidates.IsSet())
		{
			for (AActor* Actor : *Candidates)
			{
				if (Actor && MatchesClass(Actor) && OverlapSet.Contains(Actor))
				{
					Actors.Add(Actor);
				}
			}
		}
		else if (bIsInterface)
		{
			for (AActor* Actor : Overlapped)
			{
				if (MatchesClass(Actor))
				{
					Actors.Add(Actor);
				}
			}
		}
		else
		{
			Actors = MoveTemp(Overlapped);
		}
	}
	else if (Candidates.IsSet())
	{
		for (AActor* Actor : *Candidates)
		{
			if (Actor && MatchesClass(Actor))
			{
				Actors.Add(Actor);
			}
		}
	}
	else if (UWorld* World = GetActiveWorld())
	{
		// Iterating by class walks only actors of that class, through the class hash. An interface
		// isn't in the hash, so every actor is walked and MatchesClass filters. Hidden levels are
		// included, since their actors are still loaded.
		UClass* IterationClass = (ActorType && !bIsInterface) ? ActorType : AActor::StaticClass();
		for (TActorIterator<AActor> It(World, IterationClass, EActorIteratorFlags::SkipPendingKill); It; ++It)
		{
			if (MatchesClass(*It))
			{
				Actors.Add(*It);
			}
		}
	}

	// The physics overlap already enforced bounds; otherwise test each actor's box.
	const bool bCheckBounds = bHasBounds && CollisionChannels.IsEmpty();
	const FName TagName = Tag.IsEmpty() ? NAME_None : FName(*Tag);
	TArray<FActorDesc> Result;
	for (AActor* Actor : Actors)
	{
		if (!Actor)
		{
			continue;
		}
		if (!Name.IsEmpty() && !Actor->GetActorLabel().Contains(Name, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!Tag.IsEmpty() && !Actor->ActorHasTag(TagName))
		{
			continue;
		}
		if (!DataLayer.IsEmpty() && !ActorDataLayerPaths(Actor).Contains(DataLayer))
		{
			continue;
		}
		const FActorDesc Desc = ActorToDesc(Actor);
		if (bCheckBounds && !Desc.Bounds.Intersect(Bounds))
		{
			continue;
		}
		Result.Add(Desc);
	}
	return Result;
}

TArray<FActorDesc> ULevelToolset::QueryUnloadedActors(
	const FString& Name, UClass* ActorType, const FBox& Bounds, const FString& DataLayer)
{
	TArray<FActorDesc> Descs;
	if (!GetWorldPartitionActorDescs(Descs) || Descs.IsEmpty())
	{
		return {};
	}
	TArray<FActorDesc> Result = FilterActorDescs(Descs, Name, ActorType, Bounds, DataLayer);

	// Skip currently-loaded actors, since the loaded query already returns them.
	TSet<FGuid> Candidates;
	for (const FActorDesc& Desc : Result)
	{
		Candidates.Add(GetInstanceGuid(Desc));
	}
	const TMap<FGuid, AActor*> LoadedActors = FindLoadedActors(Candidates);
	Result.RemoveAll([&LoadedActors](const FActorDesc& Desc)
	{
		return LoadedActors.Contains(GetInstanceGuid(Desc)) || IsDestroyedPendingSave(Desc.ActorPath.ToString(), Desc.ActorPackage);
	});
	return Result;
}

TArray<FActorDesc> ULevelToolset::QuerySavedLevelActors(
	const FString& LevelPackage, const FString& Name, UClass* ActorType, const FBox& Bounds, const FString& DataLayer)
{
	// A container instance of its own reads the level's saved descriptors without loading any actor.
	const TStrongObjectPtr<UActorDescContainerInstance> ContainerInstance(
		NewObject<UActorDescContainerInstance>(GetTransientPackage()));
	ContainerInstance->Initialize({ FName(*LevelPackage) });
	ON_SCOPE_EXIT
	{
		ContainerInstance->Uninitialize();
	};

	// The container skips the actors it can't read, such as one whose class is from a disabled plugin.
	const UActorDescContainer* Container = ContainerInstance->GetContainer();
	if (Container && !Container->GetInvalidActors().IsEmpty())
	{
		const TArray<FAssetData>& InvalidActors = Container->GetInvalidActors();
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Cannot read %d of the saved actors of %s, such as %s."),
			InvalidActors.Num(), *LevelPackage, *InvalidActors[0].PackageName.ToString()));
		return {};
	}

	TArray<FActorDesc> Descs;
	for (UActorDescContainerInstance::TConstIterator<> It(ContainerInstance.Get()); It; ++It)
	{
		Descs.Emplace(**It);
	}
	return FilterActorDescs(Descs, Name, ActorType, Bounds, DataLayer);
}

TArray<FActorDesc> ULevelToolset::FilterActorDescs(
	const TArray<FActorDesc>& Descs, const FString& Name, UClass* ActorType, const FBox& Bounds, const FString& DataLayer)
{
	const bool bIsInterface = IsInterfaceClass(ActorType);
	TSet<FTopLevelAssetPath> SubclassPaths;
	if (ActorType && !bIsInterface)
	{
		const FTopLevelAssetPath ClassPath = ActorType->GetClassPathName();
		SubclassPaths.Add(ClassPath);
		TSet<FTopLevelAssetPath> Derived;
		IAssetRegistry::GetChecked().GetDerivedClassNames({ClassPath}, {}, Derived);
		SubclassPaths.Append(Derived);
	}

	const bool bHasBounds = Bounds.IsValid != 0;
	TArray<FActorDesc> Result;
	for (const FActorDesc& Desc : Descs)
	{
		if (!Name.IsEmpty() && !Desc.Label.ToString().Contains(Name, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (bHasBounds && !Desc.Bounds.Intersect(Bounds))
		{
			continue;
		}
		if (bIsInterface)
		{
			if (!Desc.NativeClass || !UKismetSystemLibrary::DoesClassImplementInterface(Desc.NativeClass, ActorType))
			{
				continue;
			}
		}
		else if (ActorType && !SubclassPaths.Contains(Desc.Class.GetAssetPath()))
		{
			continue;
		}
		if (!DataLayer.IsEmpty())
		{
			bool bFound = false;
			for (const FSoftObjectPath& Path : Desc.DataLayerAssets)
			{
				if (Path.ToString() == DataLayer)
				{
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				continue;
			}
		}
		Result.Add(Desc);
	}
	return Result;
}

bool ULevelToolset::SnapToGround(AActor* Actor)
{
	FVector Origin, Extent;
	Actor->GetActorBounds(false, Origin, Extent);
	// Trace from just above the actor straight down; see the Snap* constants.
	const float StartOffset = FMath::Max(Extent.Z * SnapStartOffsetFraction, SnapMinStartOffset);
	const float TraceLength = FMath::Max(Extent.Z * SnapTraceLengthFactor, SnapMinTraceLength);
	const float Top = Origin.Z + Extent.Z;
	const FVector TraceStart(Origin.X, Origin.Y, Top + StartOffset);
	const FVector TraceEnd(Origin.X, Origin.Y, TraceStart.Z - TraceLength);
	const TOptional<FHitResult> Hit = TraceWorldInternal(GetActiveWorld(), TraceStart, TraceEnd, {Actor});
	if (!Hit.IsSet())
	{
		return false;
	}
	if (USceneComponent* Root = Actor->GetRootComponent())
	{
		Root->Modify();
	}
	const FVector Position = Actor->GetActorLocation();
	const FVector BoundsOffset = Position - Origin;
	// Land the box bottom on the hit: lift the origin extent.Z above it, then re-apply the
	// pivot's offset from the bounds center.
	const FVector VerticalExtent(0, 0, Extent.Z);
	Actor->SetActorLocation(Hit->Location + VerticalExtent + BoundsOffset, false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

AActor* ULevelToolset::LoadSceneActor(const FString& Path)
{
	UObject* Asset = UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(Path));
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not load scene asset: %s"), *Path));
		return nullptr;
	}
	if (Asset->IsA<UWorld>())
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Level (World) diff is not yet supported: %s"), *Path));
		return nullptr;
	}
	AActor* Actor = Cast<AActor>(Asset);
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Expected a single-actor scene package, got %s: %s"), *Asset->GetClass()->GetName(), *Path));
		return nullptr;
	}
	return Actor;
}
