// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Queries/ActorDescPackagePathToColumnQueries.h"

#include "ActorDesc/TedsActorDescColumns.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TedsRevisionControlColumns.h"
#include "Elements/Columns/TypedElementPackageColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHandle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ActorDescPackagePathToColumnQueries)

namespace UE::Editor::RevisionControl::Private
{
	using namespace UE::Editor::DataStorage;

	static void ResolveActorDescPackageReference(
		IQueryContext& Context,
		RowHandle Row,
		RowHandle PackageRow,
		const FString& LongPackageName,
		const FString& FullFilePathOnDisk)
	{
		FTypedElementPackageReference PackageReference;
		PackageReference.Row = PackageRow;
		Context.AddColumn(Row, MoveTemp(PackageReference));

		FTypedElementPackagePathColumn PathColumn;
		PathColumn.Path = LongPackageName;
		Context.AddColumn(PackageRow, MoveTemp(PathColumn));

		FTypedElementPackageFilePathOnDiskColumn FilePathOnDiskColumn;
		FilePathOnDiskColumn.FilePathOnDisk = FullFilePathOnDisk;
		Context.AddColumn(PackageRow, MoveTemp(FilePathOnDiskColumn));

		// External-actor (OFPA) packages contain exactly one object — the actor itself — so tag the row as the primary.
		Context.AddColumns<FTedsPrimaryPackageObjectTag>(Row);

		Context.SetParentRow(Row, PackageRow);
	}

	// Returns false if the handle is not yet usable (row was created but FWorldPartitionHandleColumn not yet populated
	// with a valid handle), in which case the processor will retry on a later tick.
	static bool TryGetActorDescPackagePaths(
		const FWorldPartitionHandleColumn& HandleColumn,
		FString& OutLongPackageName,
		FString& OutFullFilePathOnDisk)
	{
		if (!HandleColumn.Handle.IsValid())
		{
			return false;
		}

		FWorldPartitionActorDescInstance* DescInstance = *HandleColumn.Handle;
		if (DescInstance == nullptr)
		{
			return false;
		}

		const FName PackageName = DescInstance->GetActorPackage();
		if (PackageName.IsNone())
		{
			return false;
		}

		OutLongPackageName = PackageName.ToString();

		FString PackageFilename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(OutLongPackageName, PackageFilename, FPackageName::GetAssetPackageExtension()))
		{
			return false;
		}

		FPaths::NormalizeFilename(PackageFilename);
		OutFullFilePathOnDisk = FPaths::ConvertRelativePathToFull(PackageFilename);
		return true;
	}
} // namespace UE::Editor::RevisionControl::Private

void UTypedElementActorDescPackagePathFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	struct FRegisterPackageRowCommand
	{
		void operator()()
		{
			if (CoreProvider)
			{
				// Re-check in case another row pre-empted us between the queue and the flush.
				if (const RowHandle PackageRow = CoreProvider->LookupMappedRow(UE::Editor::RevisionControl::MappingDomain, FMapKey(PackagePathname));
					!CoreProvider->IsRowAvailable(PackageRow))
				{
					if (const TableHandle PackageTable = CoreProvider->FindTable(PackageTableName); PackageTable != InvalidTableHandle)
					{
						const RowHandle Row = CoreProvider->AddRow(PackageTable);
						CoreProvider->MapRow(UE::Editor::RevisionControl::MappingDomain, FMapKey(PackagePathname), Row);
					}
				}
			}
		}
		FString PackagePathname;
		ICoreProvider* CoreProvider = nullptr;
	};

	SyncActorDescPackageInfo = DataStorage.RegisterQuery(
		Select(
			TEXT("Sync actor desc package info to new rows"),
			FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn)
			{
				using namespace UE::Editor::RevisionControl::Private;

				FString LongPackageName;
				FString FullFilePathOnDisk;
				if (!TryGetActorDescPackagePaths(HandleColumn, LongPackageName, FullFilePathOnDisk))
				{
					return;
				}

				const RowHandle PackageRow = Context.LookupMappedRow(
					UE::Editor::RevisionControl::MappingDomain, FMapKeyView(FullFilePathOnDisk));
				if (Context.IsRowAvailable(PackageRow))
				{
					ResolveActorDescPackageReference(Context, Row, PackageRow, LongPackageName, FullFilePathOnDisk);
				}
				else
				{
					FTypedElementPackageUnresolvedReference UnresolvedPackageReference;
					UnresolvedPackageReference.PathOnDisk = FullFilePathOnDisk;
					Context.AddColumn(Row, MoveTemp(UnresolvedPackageReference));

					FRegisterPackageRowCommand Command
					{
						.PackagePathname = FullFilePathOnDisk,
						.CoreProvider = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName),
					};
					Context.PushCommand(Command);
				}
			})
		.AccessesHierarchy(PackageHierarchyName)
		.Where()
			.All<FActorDescTag>()
			.None<FTypedElementPackageReference, FTypedElementPackageUnresolvedReference>()
		.Compile());

	ResolveActorDescPackageRef = DataStorage.RegisterQuery(
		Select(
			TEXT("Resolve actor desc package references"),
			FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn, const FTypedElementPackageUnresolvedReference& UnresolvedPackageReference)
			{
				using namespace UE::Editor::RevisionControl::Private;

				const RowHandle PackageRow = Context.LookupMappedRow(
					UE::Editor::RevisionControl::MappingDomain, FMapKeyView(UnresolvedPackageReference.PathOnDisk));
				if (!Context.IsRowAvailable(PackageRow))
				{
					return;
				}

				FString LongPackageName;
				FString FullFilePathOnDisk;
				if (!TryGetActorDescPackagePaths(HandleColumn, LongPackageName, FullFilePathOnDisk))
				{
					return;
				}

				Context.RemoveColumns(Row, { FTypedElementPackageUnresolvedReference::StaticStruct() });
				ResolveActorDescPackageReference(Context, Row, PackageRow, LongPackageName, FullFilePathOnDisk);
			})
		.AccessesHierarchy(PackageHierarchyName)
		.Where()
			.All<FActorDescTag>()
		.Compile());
}
