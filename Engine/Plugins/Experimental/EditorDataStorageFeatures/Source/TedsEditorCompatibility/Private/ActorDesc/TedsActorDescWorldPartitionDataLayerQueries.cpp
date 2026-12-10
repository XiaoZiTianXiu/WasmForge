// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorDesc/TedsActorDescWorldPartitionDataLayerQueries.h"

#include "Algo/Find.h"
#include "ActorDesc/TedsActorDescColumns.h"
#include "Columns/TedsActorWorldPartitionColumns.h"
#include "DataStorage/Queries/Types.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/DataLayer/DataLayerManager.h"
#include "WorldPartition/DataLayer/ExternalDataLayerInstance.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TedsActorDescWorldPartitionDataLayerQueries)

namespace UE::Editor::DataStorage::Private
{
	/** Builds the comma-separated data layer display string for an unloaded actor, mirroring the loaded-actor formatting. */
	static FString BuildDataLayerStringFromDesc(const FWorldPartitionActorDescInstance* Desc)
	{
		if (!Desc)
		{
			return {};
		}

		if (const UActorDescContainerInstance* Container = Desc->GetContainerInstance())
		{
			if(UWorld* World = Container->GetTypedOuter<UWorld>())
			{
				if (const UDataLayerManager* Manager = UDataLayerManager::GetDataLayerManager(World))
				{
					const TArray<const UDataLayerInstance*> DataLayerInstances = Manager->GetDataLayerInstances(Desc->GetDataLayerInstanceNames().ToArray());

					TStringBuilder<128> Builder;
					TSet<FString> DataLayerShortNames;

					// External Data Layer (if any) goes first
					{
						const UDataLayerInstance* const* ExternalDataLayerInstance = Algo::FindByPredicate(DataLayerInstances, [](const UDataLayerInstance* DataLayerInstance) 
						{ 
							return DataLayerInstance && DataLayerInstance->IsA<UExternalDataLayerInstance>();
						});
						if (ExternalDataLayerInstance)
						{
							Builder += (*ExternalDataLayerInstance)->GetDataLayerShortName();
						}
					}

					for (const UDataLayerInstance* DataLayerInstance : DataLayerInstances)
					{
						if (!DataLayerInstance || DataLayerInstance->IsA<UExternalDataLayerInstance>())
						{
							continue;
						}

						bool bIsAlreadyInSet = false;
						DataLayerShortNames.Add(DataLayerInstance->GetDataLayerShortName(), &bIsAlreadyInSet);
						if (!bIsAlreadyInSet)
						{
							if (Builder.Len())
							{
								Builder += TEXT(", ");
							}
							Builder += DataLayerInstance->GetDataLayerShortName();
						}
					}

					return Builder.ToString();
				}
			}
		}

		return {};
	}
} // namespace UE::Editor::DataStorage::Private

void UActorDescWorldPartitionDataLayerDataStorageFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage::Queries;
	using namespace UE::Editor::DataStorage;

	DataStorage.RegisterQuery(
		Select(
			TEXT("Actor Desc WP Data Layer to new Column"),
			FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn)
			{
				if (const FWorldPartitionActorDescInstance* ActorDesc = *HandleColumn.Handle)
				{
					if(!ActorDesc->GetDataLayers().IsEmpty())
					{
						Context.AddColumn(Row, FWorldPartitionDataLayerColumn{ .DataLayers = UE::Editor::DataStorage::Private::BuildDataLayerStringFromDesc(ActorDesc) });
					}
				}
			})
		.Where()
			.All<FActorDescTag, FTypedElementSyncFromWorldTag>()
			.None<FWorldPartitionDataLayerColumn>()
		.Compile()
	);

	DataStorage.RegisterQuery(
		Select(
			TEXT("Actor Desc WP Data Layer to Column"),
			FProcessor(EQueryTickPhase::PrePhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn, FWorldPartitionDataLayerColumn& DataLayerColumn)
			{
				if (const FWorldPartitionActorDescInstance* ActorDesc = *HandleColumn.Handle)
				{
					if(!ActorDesc->GetDataLayers().IsEmpty())
					{
						DataLayerColumn.DataLayers = UE::Editor::DataStorage::Private::BuildDataLayerStringFromDesc(ActorDesc);
					}
					else
					{
						Context.RemoveColumns<FWorldPartitionDataLayerColumn>(Row);
					}
				}
			})
		.Where()
			.All<FActorDescTag, FTypedElementSyncFromWorldTag>()
		.Compile()
	);
}
