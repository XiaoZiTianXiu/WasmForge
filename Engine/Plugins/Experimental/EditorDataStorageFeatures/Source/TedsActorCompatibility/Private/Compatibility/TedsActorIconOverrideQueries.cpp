// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compatibility/TedsActorIconOverrideQueries.h"

#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Columns/TypedElementIconOverrideColumns.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "TedsActorTableNames.h"
#include "GameFramework/Actor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TedsActorIconOverrideQueries)

void UActorIconOverrideDataStorageFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage::Queries;
	using namespace UE::Editor::DataStorage::ActorCompatibility;

	DataStorage.RegisterQuery(
		Select(
			TEXT("Add icon override column to actor"),
			FProcessor(EQueryTickPhase::PrePhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FTypedElementUObjectColumn& ActorColumn)
			{
				if (const AActor* Actor = Cast<AActor>(ActorColumn.Object))
				{
					if (FName IconName = Actor->GetCustomIconName(); !IconName.IsNone())
					{
						Context.AddColumn(Row, FTypedElementIconOverrideColumn{ .IconName = IconName });
					}
				}
			})
		.From(StandardActorTableName)
		.Where()
			.All<FTypedElementSyncFromWorldTag>()
			.None<FTypedElementIconOverrideColumn>()
		.Compile());

	DataStorage.RegisterQuery(
		Select(
			TEXT("Update/remove icon override column to actor"),
			FProcessor(EQueryTickPhase::PrePhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[]( IQueryContext& Context, 
				RowHandle Row, 
				const FTypedElementUObjectColumn& ActorColumn, 
				FTypedElementIconOverrideColumn& IconColumn)
			{
				if (const AActor* Actor = Cast<AActor>(ActorColumn.Object))
				{
					if (FName IconName = Actor->GetCustomIconName(); !IconName.IsNone())
					{
						IconColumn.IconName = IconName;
					}
					else
					{
						Context.RemoveColumns<FTypedElementIconOverrideColumn>(Row);
					}
				}
			})
		.From(StandardActorTableName)
		.Where()
			.All<FTypedElementSyncFromWorldTag>()
		.Compile());
}
