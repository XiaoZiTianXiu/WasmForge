// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsActorDescFactory.h"

#include "Editor.h"
#include "EditorActorFolders.h"
#include "ActorDesc/ActorDescElementData.h"
#include "ActorDesc/TedsActorDescColumns.h"
#include "ActorDesc/TedsActorDescUtils.h"
#include "ActorFolders/TedsActorFolderUtils.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Columns/TypedElementHandleColumn.h"
#include "Elements/Columns/TypedElementLabelColumns.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Columns/TypedElementTypeInfoColumns.h"
#include "Elements/Columns/TypedElementUIColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Framework/TypedElementQueryContext.h"
#include "Elements/Interfaces/TypedElementDataStorageCompatibilityInterface.h"
#include "Factories/TedsEditorHierarchyFactory.h"
#include "GameFramework/Actor.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "Misc/FileHelper.h"
#include "WorldPartition/ActorDescContainer.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TedsActorDescFactory)

#define LOCTEXT_NAMESPACE "TedsUnloadedActorFactory"

namespace UE::Editor::DataStorage::UnloadedActor
{
	// Mirrors UE::Editor::DataStorage::ActorCompatibility::StandardActorTableName in TedsActorTableNames.h.
	// Declared locally to avoid a circular dependency on TedsActorCompatibility.
	static const FName StandardActorTableName(TEXT("Editor_StandardActorTable"));

	static bool bRegisterActorDescsInTeds = false;
	
	// CVar to control registration of actor descs in TEDS
	static FAutoConsoleVariableRef CvarRegisterActorDescsInTeds(
		TEXT("TEDS.Feature.UnloadedActors"),
		bRegisterActorDescsInTeds,
		TEXT("Populate Unloaded Actors in TEDS. Must be set at startup."));

	// Check the TEDS state of a parent actor. When an actor is being unloaded, its UObject pointer briefly remains valid,
	// but the FTypedElementUObjectColumn has already been removed from its row
	static bool IsParentActorRowLive(AActor* ParentActor)
	{
		if (ParentActor)
		{
			const ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
			const ICompatibilityProvider* Compatibility = GetMutableDataStorageFeature<ICompatibilityProvider>(CompatibilityFeatureName);
			if (!Storage || !Compatibility)
			{
				return true;
			}
			
			if (const RowHandle ParentActorRow = Compatibility->FindRowWithCompatibleObject(ParentActor); ParentActorRow != InvalidRowHandle)
			{
				return Storage->HasColumns<FTypedElementUObjectColumn>(ParentActorRow);
			}
		}
		return false;
	}

	// Get the first logical parent for an actor desc in the editor
	bool GetEditorParentForActorDesc(const FWorldPartitionActorDescInstance* ActorDescInstance, UWorld* World, FName& OutParentMappingDomain, FMapKey& OutParentMappingKey)
	{
		if (!World)
		{
			return false;
		}

		// Parent folder
		const FFolder ActorDescFolder = FActorFolders::GetActorDescInstanceFolder(*World, ActorDescInstance);
		if (!ActorDescFolder.IsNone())
		{
			OutParentMappingDomain = ActorFolders::GetFolderMappingDomain(ActorDescFolder);
			OutParentMappingKey = ActorFolders::GetFolderIndex(ActorDescFolder);
			return true;
		}
		
		// Parent Actor (Actor attachement / parenting)
		const FGuid& ParentActorGuid = ActorDescInstance->GetSceneOutlinerParent();
		if (ParentActorGuid.IsValid())
		{
			if (UActorDescContainerInstance* ContainerInstance = ActorDescInstance->GetContainerInstance())
			{
				if (const FWorldPartitionActorDescInstance* ParentActorDesc = ContainerInstance->GetActorDescInstance(ParentActorGuid))
				{
					// If parent actor is loaded and its row still has the FTypedElementUObjectColumn
					constexpr bool bEvenIfPendingKill = false;
					if (AActor* ParentActor = ParentActorDesc->GetActor(bEvenIfPendingKill))
					{
						if (IsValid(ParentActor) && !ParentActor->HasAnyFlags(RF_BeginDestroyed) && IsParentActorRowLive(ParentActor))
						{
							OutParentMappingDomain = ICompatibilityProvider::ObjectMappingDomain;
							OutParentMappingKey = FMapKey(ParentActor);
							return true;
						}
					}

					// Fall back to the parent's desc row: either the parent isn't loaded, or its row is mid-tear-down and binding to it would orphan this row
					OutParentMappingDomain = GetActorDescMappingDomain();
					OutParentMappingKey = GetActorDescMappingKey(ParentActorDesc);
					return true;
				}
			}
		}
		// Parent container
		else if (UActorDescContainerInstance* ContainerInstance = ActorDescInstance->GetContainerInstance())
		{
			if (const ULevelInstanceSubsystem* LevelInstanceSubsystem = UWorld::GetSubsystem<ULevelInstanceSubsystem>(World))
			{
				UWorld* OuterWorld = ContainerInstance->GetTypedOuter<UWorld>();
				// If parent actor is loaded and its row still carries FTypedElementUObjectColumn.
				if (AActor* ParentActor = OuterWorld ? Cast<AActor>(LevelInstanceSubsystem->GetOwningLevelInstance(OuterWorld->PersistentLevel)) : nullptr)
				{
					if (IsValid(ParentActor) && !ParentActor->HasAnyFlags(RF_BeginDestroyed) && IsParentActorRowLive(ParentActor))
					{
						OutParentMappingDomain = ICompatibilityProvider::ObjectMappingDomain;
						OutParentMappingKey = FMapKey(ParentActor);
						return true;
					}
				}
			}
			// If parent actor is not loaded
			if (UActorDescContainerInstance* ParentContainerInstance = Cast<UActorDescContainerInstance>(ContainerInstance->GetOuter()))
			{
				if (const FWorldPartitionActorDescInstance* ParentActorDescInstance = ParentContainerInstance->GetActorDescInstance(ContainerInstance->GetContainerActorGuid()))
				{
					OutParentMappingDomain = GetActorDescMappingDomain();
					OutParentMappingKey = GetActorDescMappingKey(ParentActorDescInstance);
					return true;
				}
			}
		}
		
		// Fallback to parent world
		OutParentMappingDomain = ICompatibilityProvider::ObjectMappingDomain;
		OutParentMappingKey = FMapKey(World);
		return true;
	}

	struct FPropagateSyncCommand
	{
		void operator()() const
		{
			if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
			{
				const FHierarchyHandle Hierarchy = Storage->FindHierarchyByName(UTedsEditorHierarchyFactory::EditorObjectHierarchyName);
				if (!Storage->IsValidHierarchyHandle(Hierarchy))
				{
					return;
				}
				Storage->IterateChildren(Hierarchy, Row,
					[&Storage](const ICoreProvider&, RowHandle Child) -> bool
					{
						Storage->AddColumn<FPendingActorDescSyncTag>(Child);
						return true;
					});
			}
		}

		RowHandle Row = InvalidRowHandle;
	};
}

void UTedsActorDescFactory::RegisterTables(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage::Queries;
	using namespace UE::Editor::DataStorage::UnloadedActor;

	TableHandle ActorDescTable = DataStorage.RegisterTable<FActorDescTag, FTypedElementLabelColumn, FUObjectIdNameColumn, FTypedElementClassTypeInfoColumn,
	FTypedElementWorldColumn, FLevelColumn, FWorldPartitionHandleColumn, FGuidColumn, Compatibility::FTypedElementColumn>(
		GetActorDescTableName());
	
	DataStorage.RegisterTableForeignKey(ActorDescTable, FName("Serialization"), 
			[](TConstQueryContext<CurrentBatchInfo> Context, TResult<FForeignKey>& Result, TConstBatch<FWorldPartitionHandleColumn> HandleColumns)
			{
				Context.ForEachRow([&Result](RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn)
					{
						if (const FWorldPartitionActorDescInstance* const ActorDescInstance = *HandleColumn.Handle)
						{
							return GetActorDescMappingKey(ActorDescInstance);
						}
						
						return FForeignKey(FKeyIssue(TEXT("Row doesn't contain a valid actor desc.")));
					}, HandleColumns);
			});
}

void UTedsActorDescFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage::Queries;
	using namespace UE::Editor::DataStorage::UnloadedActor;
	
	if (!CvarRegisterActorDescsInTeds->GetBool())
	{
		return;
	}
	
	// Since getting the FWorldPartitionActorDescInstance is the expensive part and locked to the game thread, we have a single processor handling
	// all the updates
	DataStorage.RegisterQuery(
		Select(
			TEXT("Sync actor desc data from world to TEDS"),
			FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncDataStorageToExternal))
				.SetExecutionMode(EExecutionMode::GameThread),
				[](IQueryContext& Context, RowHandle ActorDescRow, const FWorldPartitionHandleColumn& ActorDescColumn, FGuidColumn& GuidColumn,
					FTypedElementLabelColumn& LabelColumn, FTypedElementClassTypeInfoColumn& TypeInfoColumn, const FTypedElementWorldColumn& WorldColumn)
				{
					if (const FWorldPartitionActorDescInstance* const ActorDescInstance = *ActorDescColumn.Handle)
					{
						// Sync label
						{
							LabelColumn.Label  = ActorDescInstance->GetActorLabelString();
						}
						
						// Sync type info
						{
							TypeInfoColumn.TypeInfo = ActorDescInstance->GetActorNativeClass();
						}
						
						// Sync GUID
						{
							GuidColumn.Guid = ActorDescInstance->GetGuid();
						}
						
						// Sync parent row
						RowHandle ResolvedParentRow = InvalidRowHandle;
						{
							FMapKey IdKey;
							FName MappingDomain;
										
							if (UnloadedActor::GetEditorParentForActorDesc(ActorDescInstance, WorldColumn.World.Get(), MappingDomain, IdKey))
							{
								ResolvedParentRow = Context.LookupMappedRow(MappingDomain, IdKey);

								if (Context.IsRowAvailable(ResolvedParentRow))
								{
									Context.SetParentRow(ActorDescRow, ResolvedParentRow);
								}
								else
								{
									Context.SetUnresolvedParent(ActorDescRow, IdKey, MappingDomain);
								}
							}
							else
							{
								Context.SetParentRow(ActorDescRow, InvalidRowHandle);
							}
						}

						// Sync Hide state
						{
							// When unloaded, the IsLoaded state on the ActorDesc is updated at a later time,
							// so we have to check directly instead of using that function
							bool bActorIsLoaded = false;
							bool bWasDeleted = false;
							bool bVisibleParent = true;

							if (const AActor* Actor = ActorDescInstance->GetActor(/*bEvenIfPendingKill*/ true))
							{
								// Check if it was deleted instead of unloaded
								bWasDeleted = !IsValid(Actor) || Actor->HasAnyInternalFlags(EInternalObjectFlags::Garbage);
								if (!bWasDeleted)
								{
									const RowHandle ActorRow = Context.LookupMappedRow(ICompatibilityProvider::ObjectMappingDomain, FMapKeyView(Actor));
									bActorIsLoaded = Context.IsRowAvailable(ActorRow) && Context.HasColumn<FTypedElementUObjectColumn>(ActorRow);
								}
							}
							else
							{
								// If we are unable to successfully get the actor parent, we can fallback to if the parent(if any) is visible
								if (Context.IsRowAvailable(ResolvedParentRow))
								{
									bVisibleParent = !Context.HasColumn<FHideRowFromUITag>(ResolvedParentRow);
								}
							}
							
							if (bVisibleParent && ActorDescInstance->IsListedInSceneOutliner() && !bWasDeleted && !bActorIsLoaded &&
								(ActorDescInstance->GetActorIsRuntimeOnly() || ActorDescInstance->IsEditorRelevant()))
							{
								Context.RemoveColumns<FHideRowFromUITag>(ActorDescRow);
							}
							else
							{
								Context.AddColumns<FHideRowFromUITag>(ActorDescRow);
							}
						}
						
						Context.RemoveColumns<FPendingActorDescSyncTag>(ActorDescRow);
					}
				}
			)
		.AccessesHierarchy("EditorObjectHierarchy")
		.Where(TColumn<FActorDescTag>() && TColumn<FTypedElementSyncFromWorldTag>())
		.Compile()
		);
	
	// Actor descs always exist in memory even if the actual actor is loaded, so we match that lifecycle in TEDS.
	// If the actual actor is loaded, we hide the actor desc from UI and if the actual actor is unloaded we show the actor desc in UI
	// We'll simply use TEDS to track the lifecycle of the actors.
	DataStorage.RegisterQuery(
		Select(
			TEXT("Hide actor desc on actor loaded"),
			FObserver::OnAdd<FTypedElementUObjectColumn>().SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FTypedElementUObjectColumn& ObjectColumn)
			{
				RowHandle ActorDescRow = InvalidRowHandle;
				if (AActor* Actor = Cast<AActor>(ObjectColumn.Object))
				{
					if (UWorldPartition* WorldPartition = FWorldPartitionHelpers::GetWorldPartition(Actor))
					{
						const FGuid& ActorGuid = Actor->GetActorGuid();
						if (FWorldPartitionActorDescInstance* ActorDescInstance = WorldPartition->GetActorDescInstance(ActorGuid))
						{
							ActorDescRow = Context.LookupMappedRow(GetActorDescMappingDomain(), GetActorDescMappingKey(ActorDescInstance));
							Context.AddColumns<FHideRowFromUITag>(ActorDescRow);
						}
					}
				}

				// Walk descendants from both the actor row and the desc row since children may currently be parented to the desc row
				// (because they synced before this actor finished loading) or to the actor row (because they synced after).
				// Marking both covers either case so the affected descs re-resolve their parent column against the now-loaded actor.
				Context.PushCommand(FPropagateSyncCommand{ .Row = Row });
				if (ActorDescRow != InvalidRowHandle)
				{
					Context.PushCommand(FPropagateSyncCommand{ .Row = ActorDescRow });
				}
			})
		.From(StandardActorTableName)
		.Compile());

	DataStorage.RegisterQuery(
		Select(
			TEXT("Show actor desc on actor unloaded"),
			FObserver::OnRemove<FTypedElementUObjectColumn>().SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FTypedElementUObjectColumn& ObjectColumn)
			{
				RowHandle ActorDescRow = InvalidRowHandle;
				if (AActor* Actor = Cast<AActor>(ObjectColumn.Object.Get(true)))
				{
					if (UWorldPartition* WorldPartition = FWorldPartitionHelpers::GetWorldPartition(Actor))
					{
						const FGuid& ActorGuid = Actor->GetActorGuid();
						if (FWorldPartitionActorDescInstance* ActorDescInstance = WorldPartition->GetActorDescInstance(ActorGuid))
						{
							ActorDescRow = Context.LookupMappedRow(GetActorDescMappingDomain(), GetActorDescMappingKey(ActorDescInstance));

							// Also sync data before showing the actor desc in case it's needed
							Context.AddColumns<FTypedElementSyncFromWorldTag>(ActorDescRow);
						}
					}
				}
					
				// Walk descendants from both the actor row and the desc row since children may currently be parented to either one
				// depending on whether they synced before or after this actor's row was set up. Marking both covers either layout
				// so children re-resolve against the now-unloaded parent.
				Context.PushCommand(FPropagateSyncCommand{ .Row = Row });
				if (ActorDescRow != InvalidRowHandle)
				{
					Context.PushCommand(FPropagateSyncCommand{ .Row = ActorDescRow });
				}
			})
		.From(StandardActorTableName)
		.Compile());

	DataStorage.RegisterQuery(
		Select(
			TEXT("Propagate hidden state to Level Instance children on add"),
			FObserver::OnAdd<FHideRowFromUITag>().SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row)
			{
				Context.PushCommand(FPropagateSyncCommand{ .Row = Row });
			})
		.Where(TColumn<FActorDescTag>())
		.Compile());

	DataStorage.RegisterQuery(
		Select(
			TEXT("Propagate show state to Level Instance children on add"),
			FObserver::OnRemove<FHideRowFromUITag>().SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row)
			{
				Context.PushCommand(FPropagateSyncCommand{ .Row = Row });
			})
		.Where(TColumn<FActorDescTag>())
		.Compile());
	
	DataStorage.RegisterQuery(
		Select(
			TEXT("Re-stamp sync tag for deferred Actor Desc children"),
			FProcessor(EQueryTickPhase::PrePhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
				.SetExecutionMode(EExecutionMode::GameThread),
			[](IQueryContext& Context, RowHandle Row, const FWorldPartitionHandleColumn& HandleColumn)
			{
				if (const FWorldPartitionActorDescInstance* ActorDesc = *HandleColumn.Handle)
				{
					if (const UActorDescContainerInstance* Container = ActorDesc->GetContainerInstance(); Container && Container->IsInitialized())
					{
						Context.AddColumns<FTypedElementSyncFromWorldTag>(Row);
					}
				}
			})
		.Where(TColumn<FPendingActorDescSyncTag>())
		.Compile());

	const FHierarchyHandle EditorObjectHierarchy = DataStorage.FindHierarchyByName(UTedsEditorHierarchyFactory::EditorObjectHierarchyName);
	const UScriptStruct* EditorObjectHierarchyChildTag = DataStorage.IsValidHierarchyHandle(EditorObjectHierarchy)
		? DataStorage.GetChildTagType(EditorObjectHierarchy)
		: nullptr;

	// Unloaded actors within a hierarchy can get orphaned by having a mix of loaded and unloaded parents,
	// here we can ensure that if it is orphaned, it gets cleaned up
	if (EditorObjectHierarchyChildTag)
	{
		DataStorage.RegisterQuery(
			Select(
				TEXT("Resolve parent for orphaned actor desc rows"),
				FProcessor(EQueryTickPhase::DuringPhysics, DataStorage.GetQueryTickGroupName(EQueryTickGroups::SyncExternalToDataStorage))
					.SetExecutionMode(EExecutionMode::GameThread),
				[](IQueryContext& Context, RowHandle Row,
					const FWorldPartitionHandleColumn& HandleColumn,
					const FTypedElementWorldColumn& WorldColumn)
				{
					const FWorldPartitionActorDescInstance* ActorDescInstance = *HandleColumn.Handle;
					if (!ActorDescInstance)
					{
						return;
					}

					FMapKey IdKey;
					FName MappingDomain;
					if (!UnloadedActor::GetEditorParentForActorDesc(ActorDescInstance, WorldColumn.World.Get(), MappingDomain, IdKey))
					{
						return;
					}

					const RowHandle ParentRow = Context.LookupMappedRow(MappingDomain, IdKey);
					if (Context.IsRowAvailable(ParentRow))
					{
						Context.SetParentRow(Row, ParentRow);
					}
					else
					{
						Context.SetUnresolvedParent(Row, IdKey, MappingDomain);
					}
				})
			.AccessesHierarchy(UTedsEditorHierarchyFactory::EditorObjectHierarchyName)
			.Where()
				.All<FActorDescTag>()
				.None(EditorObjectHierarchyChildTag)
			.Compile());
	}
}

void UTedsActorDescFactory::PreRegister(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	if (UE::Editor::DataStorage::UnloadedActor::CvarRegisterActorDescsInTeds->GetBool())
	{
		UE::Editor::DataStorage::UnloadedActor::RegisterActorDescElementType();
		
		UActorDescContainerInstance::OnActorDescInstanceAddedToContainer.AddUObject(this, &UTedsActorDescFactory::RegisterActorDesc);
		UActorDescContainerInstance::OnActorDescInstanceRemovedFromContainer.AddUObject(this, &UTedsActorDescFactory::UnregisterActorDesc);
		FWorldPartitionActorDescInstance::OnActorDescUpdated.AddUObject(this, &UTedsActorDescFactory::OnActorDescUpdated);
	}
}

void UTedsActorDescFactory::PreShutdown(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	if (UE::Editor::DataStorage::UnloadedActor::CvarRegisterActorDescsInTeds->GetBool())
	{
		UE::Editor::DataStorage::UnloadedActor::CleanUpActorDescElementStore();

		UActorDescContainerInstance::OnActorDescInstanceAddedToContainer.RemoveAll(this);
		UActorDescContainerInstance::OnActorDescInstanceRemovedFromContainer.RemoveAll(this);
		FWorldPartitionActorDescInstance::OnActorDescUpdated.RemoveAll(this);
	}
}

void UTedsActorDescFactory::RegisterActorDesc(UActorDescContainerInstance* ContainerInstance, FWorldPartitionActorDescInstance* ActorDescInstance)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::UnloadedActor;
	
	if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
	{
		TableHandle ActorDescTable = Storage->FindTable(GetActorDescTableName());
		
		if (Storage->IsTableValid(ActorDescTable))
		{
			FMapKey Key = GetActorDescMappingKey(ActorDescInstance);
			FName MappingDomain = GetActorDescMappingDomain();
			
			// The same actor desc can get here multiple times, e.g with level instances since we create another container instance when
			// we load the level instance's world. However from a data standpoint, those two actors descs are exactly the same so we can just
			// ignore the duplicate
			if (!Storage->IsRowAvailable(Storage->LookupMappedRow(MappingDomain, Key)))
			{
				RowHandle ActorDescRowHandle = Storage->AddRow(ActorDescTable);
				Storage->MapRow(MappingDomain, Key, ActorDescRowHandle);
					
				// These are columns that we either need immediately or require local data to initialize
				Storage->AddColumn(ActorDescRowHandle, FWorldPartitionHandleColumn{.Handle = FWorldPartitionHandle(ActorDescInstance)});
				Storage->AddColumn(ActorDescRowHandle, FUObjectIdNameColumn{.IdName = ActorDescInstance->GetActorName()});
				{
					UWorld* World = ContainerInstance->GetWorld();
					Storage->AddColumn(ActorDescRowHandle, FTypedElementWorldColumn{.World = World});
					if (World)
					{
						Storage->AddColumn(ActorDescRowHandle, FLevelColumn{.Level = World->PersistentLevel});
					}
				}
				Storage->AddColumn(ActorDescRowHandle, Compatibility::FTypedElementColumn{
					.Handle = AcquireActorDescElementHandle(ActorDescInstance)
				});

				// Let processors sync the rest of the columns
				Storage->AddColumn<FTypedElementSyncFromWorldTag>(ActorDescRowHandle);
			}
		}
	}
}

void UTedsActorDescFactory::UnregisterActorDesc(UActorDescContainerInstance* ContainerInstance, FWorldPartitionActorDescInstance* ActorDescInstance)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::UnloadedActor;

	if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
	{
		RowHandle ActorDescRow = Storage->LookupMappedRow(GetActorDescMappingDomain(), GetActorDescMappingKey(ActorDescInstance));
		
		// Similar to RegisterActorDesc, the same actor desc can get into this call multiple times e.g when a level instance container is unloaded
		// In that case the actual actor desc is still in memory and we don't want to remove the row, so we make sure that the actor desc being
		// unregistered is actually the one represented by this row and not the duplicate from a level instance container being unloaded
		const FWorldPartitionHandleColumn* HandleColumn = Storage->GetColumn<FWorldPartitionHandleColumn>(ActorDescRow);
		if (HandleColumn && *HandleColumn->Handle == ActorDescInstance)
		{
			DestroyActorDescElement(ActorDescInstance);
			Storage->RemoveRow(ActorDescRow);
		}
	}
}

void UTedsActorDescFactory::OnActorDescUpdated(FWorldPartitionActorDescInstance* ActorDescInstance)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::UnloadedActor;

	// When the actor desc is updated, the data in TEDS needs to be re-synced
	if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
	{
		RowHandle ActorDescRow = Storage->LookupMappedRow(GetActorDescMappingDomain(), GetActorDescMappingKey(ActorDescInstance));
		Storage->AddColumn<FTypedElementSyncFromWorldTag>(ActorDescRow);
	}
}

#undef LOCTEXT_NAMESPACE
