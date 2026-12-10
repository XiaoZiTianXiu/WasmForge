// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorDesc/TedsActorDescWorldPartitionSubPackageQueries.h"

#include "ActorDesc/TedsActorDescColumns.h"
#include "Columns/TedsActorWorldPartitionColumns.h"
#include "DataStorage/Queries/Types.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TedsActorDescWorldPartitionSubPackageQueries)

void UActorDescWorldPartitionSubPackageDataStorageFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage::Queries;
	using namespace UE::Editor::DataStorage;

	DataStorage.RegisterQuery(
		Select(
			TEXT("Actor Desc World Partition Sub Package to new Column"),
			FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn)
			{
				if (const FWorldPartitionActorDescInstance* Desc = *HandleColumn.Handle)
				{
					const FName LevelPackage = Desc->GetChildContainerPackage();
					if (!LevelPackage.IsNone())
					{
						Context.AddColumn(Row, FWorldPartitionSubPackageColumn{ .SubPackage = LevelPackage.ToString() });
					}
				}
			})
		.Where()
			.All<FActorDescTag, FTypedElementSyncFromWorldTag>()
			.None<FWorldPartitionSubPackageColumn>()
		.Compile()
	);

	DataStorage.RegisterQuery(
		Select(
			TEXT("Actor Desc World Partition Sub Package to Column"),
			FProcessor(EQueryTickPhase::PrePhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn, FWorldPartitionSubPackageColumn& SubPackageColumn)
			{
				if (const FWorldPartitionActorDescInstance* Desc = *HandleColumn.Handle)
				{
					const FName LevelPackage = Desc->GetChildContainerPackage();
					if (!LevelPackage.IsNone())
					{
						SubPackageColumn.SubPackage = LevelPackage.ToString();
					}
					else
					{
						Context.RemoveColumns<FWorldPartitionSubPackageColumn>(Row);
					}
				}
			})
		.Where()
			.All<FActorDescTag, FTypedElementSyncFromWorldTag>()
		.Compile()
	);
}
