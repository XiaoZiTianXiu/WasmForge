// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "WorldPartition/WorldPartitionUtils.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionRuntimeHash.h"
#include "WorldPartition/Cook/WorldPartitionCookPackageContext.h"
#include "WorldPartition/ContentBundle/ContentBundleEditor.h"
#include "WorldPartition/ContentBundle/ContentBundleWorldSubsystem.h"
#include "WorldPartition/DataLayer/DataLayerManager.h"
#include "WorldPartition/DataLayer/ExternalDataLayerManager.h"
#include "WorldPartition/WorldPartitionLog.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "WorldPartition"

FWorldPartitionUtils::FSimulateCookedSession::FSimulateCookedSession(UWorld* InWorld, const FSimulateCookSessionParams& Params)
	: CookContext(nullptr)
{
	UE_CLOGF(!InWorld, LogWorldPartition, Error, "FSimulateCookedSession was given an invalid world.");
	UE_CLOGF(InWorld && !InWorld->IsPartitionedWorld(), LogWorldPartition, Warning, "FSimulateCookedSession was given a non-partitioned world.");
	
	if (InWorld)
	{
		WorldPartition = InWorld->GetWorldPartition();
		if (WorldPartition.IsValid())
		{
			bSimulationSucceeded = SimulateCook(Params);
		}
	}

	UE_CLOGF(!IsValid(), LogWorldPartition, Warning, "FSimulateCookedSession failed to generate streaming.");
}

bool FWorldPartitionUtils::FSimulateCookedSession::CanSimulateCook(const UWorldPartition* InWorldPartition, FText& OutReason)
{
	if (!InWorldPartition->CanGenerateStreaming())
	{
		OutReason = FText::Format(LOCTEXT("SimulateCookStreamingGenerated", "Streaming is already generated for world '{0}', as it is for the Play In Editor world and for the editor world while playing."), FText::FromString(GetNameSafe(InWorldPartition->GetWorld())));
		return false;
	}

	if (IsRunningGame() || InWorldPartition->GetWorld()->IsGameWorld())
	{
		OutReason = FText::Format(LOCTEXT("SimulateCookGameWorld", "A cook of world '{0}' can't be simulated in a game or a game world."), FText::FromString(GetNameSafe(InWorldPartition->GetWorld())));
		return false;
	}

	if (IsRunningCookCommandlet())
	{
		OutReason = LOCTEXT("SimulateCookWhileCooking", "A cook can't be simulated while cooking.");
		return false;
	}

	return true;
}

bool FWorldPartitionUtils::FSimulateCookedSession::SimulateCook(const FSimulateCookSessionParams& InParams)
{
	check(WorldPartition.IsValid());
	FText Reason;
	if (!CanSimulateCook(WorldPartition.Get(), Reason))
	{
		UE_LOGF(LogWorldPartition, Warning, "FSimulateCookedSession cannot generate streaming: %ls", *Reason.ToString());
		return false;
	}

	// Simulate cook
	check(!CookContext);
	CookContext = new FWorldPartitionCookPackageContext;
	WorldPartition->BeginCook(*CookContext);

	FWorldPartitionCookPackageContextParams Params;
	Params.FilteredClasses = InParams.FilteredClasses;

	if (!CookContext->GatherPackagesToCook(Params))
	{
		return false;
	}

	// Simulate Content Bundles injection
	TArray<TSharedPtr<FContentBundleEditor>> ContentBundles;
	WorldPartition->GetWorld()->ContentBundleManager->GetEditorContentBundle(ContentBundles);
	for (TSharedPtr<FContentBundleEditor>& ContentBundle : ContentBundles)
	{
		if (ContentBundle->HasCookedContent())
		{
			URuntimeHashExternalStreamingObjectBase* ExternalStreamingObject = ContentBundle->GetStreamingObject();
			WorldPartition->RuntimeHash->InjectExternalStreamingObject(ExternalStreamingObject);
			InjectedStreamingObjects.Add(ExternalStreamingObject);
		}
	}

	// Simulate EDL injection
	UExternalDataLayerManager* EDLManager = WorldPartition->GetExternalDataLayerManager();
	for (const UDataLayerInstance* Instance : WorldPartition->GetWorld()->GetDataLayerManager()->GetDataLayerInstances())
	{	
		if (const UExternalDataLayerInstance* ExternalInstance = Cast<const UExternalDataLayerInstance>(Instance))
		{
			if (URuntimeHashExternalStreamingObjectBase* EDLStreamingObject = EDLManager->GetExternalStreamingObjectForDataLayerAsset(CastChecked<const UExternalDataLayerAsset>(ExternalInstance->GetAsset())))
			{
				WorldPartition->RuntimeHash->InjectExternalStreamingObject(EDLStreamingObject);
				InjectedStreamingObjects.Add(EDLStreamingObject);
			}
		}
	}

	return true;
}

FWorldPartitionUtils::FSimulateCookedSession::~FSimulateCookedSession()
{
	if (CookContext)
	{
		// Clean-up External Streaming Objects injection
		for(URuntimeHashExternalStreamingObjectBase* InjectedStreamingObject : InjectedStreamingObjects)
		{
			WorldPartition->RuntimeHash->RemoveExternalStreamingObject(InjectedStreamingObject);
			// Trash external streaming object
			InjectedStreamingObject->Rename(*MakeUniqueObjectName(GetTransientPackage(), URuntimeHashExternalStreamingObjectBase::StaticClass()).ToString(), GetTransientPackage(), REN_NonTransactional | REN_DontCreateRedirectors | REN_DoNotDirty);
		}		

		WorldPartition->EndCook(*CookContext);
		delete CookContext;
	}
}

bool FWorldPartitionUtils::FSimulateCookedSession::ForEachStreamingCells(TFunctionRef<void(const IWorldPartitionCell*)> Func)
{
	if (!WorldPartition.IsValid() || !WorldPartition->RuntimeHash)
	{
		return false;
	}

	WorldPartition->RuntimeHash->ForEachStreamingCells([Func](const UWorldPartitionRuntimeCell* Cell)
	{
		if (Cell)
		{
			Func(Cell);
		}
		return true;
	});

	return true;
}

bool FWorldPartitionUtils::FSimulateCookedSession::GetIntersectingCells(const TArray<FWorldPartitionStreamingQuerySource>& InSources, TArray<const IWorldPartitionCell*>& OutCells)
{
	if (WorldPartition.IsValid())
	{
		return WorldPartition->GetIntersectingCells(InSources, OutCells);
	}
	return false;
}
	
#undef LOCTEXT_NAMESPACE
	
#endif
