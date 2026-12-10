// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorDesc/TedsActorDescWorldPartitionContentBundleQueries.h"

#include "ActorDesc/TedsActorDescColumns.h"
#include "Columns/TedsActorWorldPartitionColumns.h"
#include "DataStorage/Queries/Types.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "WorldPartition/ContentBundle/ContentBundleDescriptor.h"
#include "WorldPartition/ContentBundle/ContentBundleEngineSubsystem.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TedsActorDescWorldPartitionContentBundleQueries)

namespace UE::Editor::DataStorage::Private
{
	static FString BuildContentBundleStringFromGuid(const FGuid& ContentBundleGuid)
	{
		if (ContentBundleGuid.IsValid())
		{
			if (const UContentBundleEngineSubsystem* Subsystem = UContentBundleEngineSubsystem::Get())
			{
				if (const UContentBundleDescriptor* Descriptor = Subsystem->GetContentBundleDescriptor(ContentBundleGuid))
				{
					return Descriptor->GetDisplayName();
				}
			}
		}

		return {};
	}
} // namespace UE::Editor::DataStorage::Private

void UActorDescWorldPartitionContentBundleDataStorageFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage::Queries;
	using namespace UE::Editor::DataStorage;

	DataStorage.RegisterQuery(
		Select(
			TEXT("Actor Desc WP Content Bundle To new Column"),
			FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn)
			{
				if (const FWorldPartitionActorDescInstance* ActorDesc = *HandleColumn.Handle)
				{
					if (const FGuid Guid = ActorDesc->GetContentBundleGuid(); Guid.IsValid())
					{
						Context.AddColumn(Row, FWorldPartitionContentBundleColumn{
							.ContentBundle = UE::Editor::DataStorage::Private::BuildContentBundleStringFromGuid(Guid)
						});
					}
				}
			})
		.Where()
			.All<FActorDescTag, FTypedElementSyncFromWorldTag>()
			.None<FWorldPartitionContentBundleColumn>()
		.Compile()
	);

	DataStorage.RegisterQuery(
		Select(
			TEXT("Actor Desc WP Content Bundle to Column"),
			FProcessor(EQueryTickPhase::PrePhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn,
			   FWorldPartitionContentBundleColumn& ContentBundleColumn)
			{
				if (const FWorldPartitionActorDescInstance* ActorDesc = *HandleColumn.Handle)
				{
					if (const FGuid Guid = ActorDesc->GetContentBundleGuid(); Guid.IsValid())
					{
						ContentBundleColumn.ContentBundle =
							UE::Editor::DataStorage::Private::BuildContentBundleStringFromGuid(ActorDesc->GetContentBundleGuid());
					}
					else
					{
						Context.RemoveColumns<FWorldPartitionContentBundleColumn>(Row);
					}
				}
			})
		.Where()
			.All<FActorDescTag, FTypedElementSyncFromWorldTag>()
		.Compile()
	);
}

