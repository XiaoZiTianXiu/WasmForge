// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/WorldPartitionBlueprintLibrary.h"
#include "WorldPartition/DataLayer/DataLayerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldPartitionBlueprintLibrary)

#if WITH_EDITOR
#include "Subsystems/UnrealEditorSubsystem.h"
#include "Engine/World.h" // UWorld::GetWorldPartition()
#include "Internationalization/Internationalization.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/LoaderAdapter/LoaderAdapterActorList.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionHelpers.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "Editor.h"
#include "WorldPartition/WorldPartitionHandle.h"
#endif

#define LOCTEXT_NAMESPACE "WorldPartitionBlueprintLibrary"

#if WITH_EDITOR
namespace UE::WorldPartitionBlueprintLibrary::Private
{
	/** First descriptor with this GUID, searching the level instances' containers too. Null when no container has it. */
	const FWorldPartitionActorDescInstance* FindActorDescInstance(const UWorldPartition* WorldPartition, const FGuid& ActorGuid)
	{
		const FWorldPartitionActorDescInstance* FoundActorDescInstance = nullptr;
		WorldPartition->ForEachActorDescContainerInstanceBreakable([&ActorGuid, &FoundActorDescInstance](const UActorDescContainerInstance* ContainerInstance)
		{
			FoundActorDescInstance = ContainerInstance->GetActorDescInstance(ActorGuid);
			return FoundActorDescInstance == nullptr;
		}, /*bRecursive=*/true);
		return FoundActorDescInstance;
	}

	bool ReportIfPlayInEditor()
	{
		if (GEditor && GEditor->IsPlaySessionInProgress())
		{
			FWorldPartitionHelpers::ReportScriptError(LOCTEXT("UnavailableInPIE", "Not available while PIE is active."));
			return true;
		}
		return false;
	}
}
#endif

FActorDesc::FActorDesc()
	: NativeClass(nullptr)
	, Bounds(ForceInit)
	, bIsSpatiallyLoaded(false)
	, bActorIsEditorOnly(false)
{}

#if WITH_EDITOR
FActorDesc::FActorDesc(const FWorldPartitionActorDescInstance& InActorDesc)
{
	Guid = InActorDesc.GetGuid();

	const UActorDescContainerInstance* ContainerInstance = InActorDesc.GetContainerInstance();
	InstanceGuid = ContainerInstance ? ContainerInstance->GetContainerID().GetActorGuid(Guid) : Guid;

	// Always recorded: an invalid guid means the actor is not inside a level instance. A level instance's
	// container has no parent container instance when the world isn't World Partition, and its owner is then in
	// the main container.
	ParentInstanceGuid = FGuid();
	if (ContainerInstance && ContainerInstance->GetContainerActorGuid().IsValid())
	{
		const UActorDescContainerInstance* ParentContainerInstance = ContainerInstance->GetParentContainerInstance();
		ParentInstanceGuid = (ParentContainerInstance ? ParentContainerInstance->GetContainerID() : FActorContainerID())
			.GetActorGuid(ContainerInstance->GetContainerActorGuid());
	}

	NativeClass = InActorDesc.GetActorNativeClass();

	if (!InActorDesc.GetBaseClass().IsNull())
	{
		Class = FSoftObjectPath(InActorDesc.GetBaseClass(), {});
	}
	else
	{
		Class = FSoftObjectPath(InActorDesc.GetActorNativeClass());
	}

	Name = InActorDesc.GetActorName();
	Label = InActorDesc.GetActorLabel();
	Bounds = InActorDesc.GetEditorBounds();
	RuntimeGrid = InActorDesc.GetRuntimeGrid();
	bIsSpatiallyLoaded = InActorDesc.GetIsSpatiallyLoaded();
	bActorIsEditorOnly = InActorDesc.GetActorIsEditorOnly();
	ActorPackage = InActorDesc.GetActorPackage();

	DataLayerAssets.Reserve(InActorDesc.GetDataLayers().Num());
	for (FName DataLayerAssetPath : InActorDesc.GetDataLayers())
	{
		DataLayerAssets.Add(FSoftObjectPath(DataLayerAssetPath.ToString()));
	}
	
	ActorPath = *InActorDesc.GetActorSoftPath().ToString();

	FolderPath = InActorDesc.GetFolderPath();
}

TMap<UWorldPartition*, TUniquePtr<FLoaderAdapterActorList>> UWorldPartitionBlueprintLibrary::LoaderAdapterActorListMap;
FDelegateHandle UWorldPartitionBlueprintLibrary::OnWorldPartitionUninitializedHandle;

UWorld* UWorldPartitionBlueprintLibrary::GetEditorWorld()
{
	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();
	return UnrealEditorSubsystem ? UnrealEditorSubsystem->GetEditorWorld() : nullptr;
}

UWorldPartition* UWorldPartitionBlueprintLibrary::GetWorldPartition()
{
	if (UWorld* World = GetEditorWorld())
	{
		return World->GetWorldPartition();
	}
	return nullptr;
}

void UWorldPartitionBlueprintLibrary::OnWorldPartitionUninitialized(UWorldPartition* InWorldPartition)
{
	if (LoaderAdapterActorListMap.Remove(InWorldPartition) && LoaderAdapterActorListMap.IsEmpty())
	{
		InWorldPartition->GetWorld()->OnWorldPartitionUninitialized().Remove(OnWorldPartitionUninitializedHandle);
	}
}

bool UWorldPartitionBlueprintLibrary::GetActorDescs(const UWorldPartition* InWorldPartition, TArray<FActorDesc>& OutActorDescs)
{
	bool bResult = true;

	InWorldPartition->ForEachActorDescContainerInstance([&](const UActorDescContainerInstance* InContainerInstance)
	{
		bResult &= GetActorDescs(InContainerInstance, OutActorDescs);
	});
	
	return bResult;
}

bool UWorldPartitionBlueprintLibrary::GetActorDescs(const UActorDescContainerInstance* InContainerInstance, TArray<FActorDesc>& OutActorDescs)
{
	bool bResult = true;

	for (UActorDescContainerInstance::TConstIterator<> Iterator(InContainerInstance); Iterator; ++Iterator)
	{
		OutActorDescs.Emplace(**Iterator);

		if (Iterator->IsChildContainerInstance())
		{
			FWorldPartitionActorDesc::FContainerInstance ContainerInstance;
			if (Iterator->GetChildContainerInstance(ContainerInstance))
			{
				bResult &= GetActorDescs(ContainerInstance.ContainerInstance, OutActorDescs);
			}
			else
			{
				bResult = false;
			}
		}
	}

	return bResult;
}

bool UWorldPartitionBlueprintLibrary::HandleIntersectingActorDesc(const FWorldPartitionActorDescInstance* ActorDescInstance, const FBox& InBox, TArray<FActorDesc>& OutActorDescs)
{
	bool bResult = true;

	OutActorDescs.Emplace(*ActorDescInstance);

	if (ActorDescInstance->IsChildContainerInstance())
	{
		FWorldPartitionActorDesc::FContainerInstance ContainerInstance;
		if (ActorDescInstance->GetChildContainerInstance(ContainerInstance))
		{
			bResult &= GetIntersectingActorDescs(ContainerInstance.ContainerInstance, InBox, OutActorDescs);
		}
		else
		{
			bResult = false;
		}
	}
	
	return bResult;
}

bool UWorldPartitionBlueprintLibrary::GetIntersectingActorDescs(UWorldPartition* WorldPartition, const FBox& InBox, TArray<FActorDesc>& OutActorDescs)
{
	bool bResult = true;

	FWorldPartitionHelpers::ForEachIntersectingActorDescInstance(WorldPartition, InBox, [&bResult, &InBox, &OutActorDescs](const FWorldPartitionActorDescInstance* ActorDesc)
	{
		bResult &= HandleIntersectingActorDesc(ActorDesc, InBox, OutActorDescs);
		return true;
	});

	return bResult;
}

bool UWorldPartitionBlueprintLibrary::GetIntersectingActorDescs(const UActorDescContainerInstance* InContainerInstance, const FBox& InBox, TArray<FActorDesc>& OutActorDescs)
{
	bool bResult = true;

	for (UActorDescContainerInstance::TConstIterator<> Iterator(InContainerInstance); Iterator; ++Iterator)
	{
		if (Iterator->GetEditorBounds().Intersect(InBox))
		{
			bResult &= HandleIntersectingActorDesc(*Iterator, InBox, OutActorDescs);
		}
	}

	return bResult;
}
#endif

FBox UWorldPartitionBlueprintLibrary::GetEditorWorldBounds()
{
#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		return WorldPartition->GetEditorWorldBounds();
	}
#endif
	return FBox(ForceInit);
}

FBox UWorldPartitionBlueprintLibrary::GetRuntimeWorldBounds()
{
#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		return WorldPartition->GetRuntimeWorldBounds();
	}
#endif
	return FBox(ForceInit);
}

void UWorldPartitionBlueprintLibrary::LoadActors(const TArray<FGuid>& InActorsToLoad)
{
#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		if (LoaderAdapterActorListMap.IsEmpty())
		{
			OnWorldPartitionUninitializedHandle = WorldPartition->GetWorld()->OnWorldPartitionUninitialized().AddStatic(&UWorldPartitionBlueprintLibrary::OnWorldPartitionUninitialized);
		}

		TUniquePtr<FLoaderAdapterActorList>& LoaderAdapterActorList = LoaderAdapterActorListMap.FindOrAdd(WorldPartition, MakeUnique<FLoaderAdapterActorList>(WorldPartition->GetWorld()));

		LoaderAdapterActorList->AddActors(InActorsToLoad);
	}
#endif
}

void UWorldPartitionBlueprintLibrary::UnloadActors(const TArray<FGuid>& InActorsToUnload)
{
#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		if (TUniquePtr<FLoaderAdapterActorList>* LoaderAdapterActorList = LoaderAdapterActorListMap.Find(WorldPartition))
		{
			(*LoaderAdapterActorList)->RemoveActors(InActorsToUnload);
		}
	}
#endif
}

void UWorldPartitionBlueprintLibrary::PinActors(const TArray<FGuid>& InActorsToPin)
{
#if WITH_EDITOR
	if (UE::WorldPartitionBlueprintLibrary::Private::ReportIfPlayInEditor())
	{
		return;
	}
	UWorldPartition* WorldPartition = GetWorldPartition();
	if (!WorldPartition)
	{
		return;
	}

	TArray<FWorldPartitionHandle> PinnableActors;
	TArray<FText> Refusals;
	for (const FGuid& ActorGuid : InActorsToPin)
	{
		FWorldPartitionHandle ActorHandle(WorldPartition, ActorGuid);
		if (ActorHandle.IsValid())
		{
			PinnableActors.Add(MoveTemp(ActorHandle));
			continue;
		}
		if (const FWorldPartitionActorDescInstance* ActorDescInstance = UE::WorldPartitionBlueprintLibrary::Private::FindActorDescInstance(WorldPartition, ActorGuid))
		{
			Refusals.Add(FText::Format(LOCTEXT("ActorInLevelInstance", "{0} ({1}): inside a level instance, it cannot be pinned individually. It loads and unloads with its level instance."),
				FText::FromName(ActorDescInstance->GetActorLabelOrName()), FText::FromString(ActorGuid.ToString())));
		}
		else
		{
			Refusals.Add(FText::Format(LOCTEXT("UnknownActorGuid", "{0}: the editor world has no actor descriptor with that GUID."), FText::FromString(ActorGuid.ToString())));
		}
	}

	WorldPartition->PinActors(InActorsToPin);

	for (const FWorldPartitionHandle& ActorHandle : PinnableActors)
	{
		if (!ActorHandle->IsLoaded())
		{
			Refusals.Add(FText::Format(LOCTEXT("ActorPinnedUnloaded", "{0} ({1}): pinned but still unloaded ({2})."),
				FText::FromName(ActorHandle->GetActorLabelOrName()), FText::FromString(ActorHandle->GetGuid().ToString()), ActorHandle->GetUnloadedReason()));
		}
	}
	if (!Refusals.IsEmpty())
	{
		FWorldPartitionHelpers::ReportScriptError(FText::Format(LOCTEXT("PinActorsLeftUnloaded", "PinActors left {0} of {1} actors unloaded:\n{2}"),
			FText::AsNumber(Refusals.Num()), FText::AsNumber(InActorsToPin.Num()), FText::Join(INVTEXT("\n"), Refusals)));
	}
#endif
}

void UWorldPartitionBlueprintLibrary::UnpinActors(const TArray<FGuid>& InActorsToUnpin)
{
#if WITH_EDITOR
	if (UE::WorldPartitionBlueprintLibrary::Private::ReportIfPlayInEditor())
	{
		return;
	}
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		WorldPartition->UnpinActors(InActorsToUnpin);
	}
#endif
}

bool UWorldPartitionBlueprintLibrary::GetActorDescs(TArray<FActorDesc>& OutActorDescs)
{
#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		return GetActorDescs(WorldPartition, OutActorDescs);
	}
#endif
	return false;
}

bool UWorldPartitionBlueprintLibrary::GetIntersectingActorDescs(const FBox& InBox, TArray<FActorDesc>& OutActorDescs)
{
#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		return GetIntersectingActorDescs(WorldPartition, InBox, OutActorDescs);
	}
#endif
	return false;
}

bool UWorldPartitionBlueprintLibrary::GetActorDescsForActors(const TArray<AActor*>& InActors, TArray<FActorDesc>& OutActorDescs)
{
	bool bResult = false;

#if WITH_EDITOR
	if (UWorldPartition* WorldPartition = GetWorldPartition())
	{
		for (AActor* Actor : InActors)
		{
			if (FWorldPartitionActorDescInstance* ActorDescInstance = WorldPartition->GetActorDescInstance(Actor->GetActorGuid()))
			{
				OutActorDescs.Emplace(*ActorDescInstance);
				bResult = true;
			}
		}
	}
#endif

	return bResult;
}

UDataLayerManager* UWorldPartitionBlueprintLibrary::GetDataLayerManager(class UObject* WorldContextObject)
{
	return UDataLayerManager::GetDataLayerManager(WorldContextObject);
}

UDataLayerManager* UWorldPartitionBlueprintLibrary::GetDataLayerManagerForObject(class UObject* Object)
{
	return UDataLayerManager::GetDataLayerManager(Object);
}

#undef LOCTEXT_NAMESPACE