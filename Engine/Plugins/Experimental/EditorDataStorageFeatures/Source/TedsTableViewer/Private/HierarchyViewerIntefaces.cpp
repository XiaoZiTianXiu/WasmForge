// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyViewerIntefaces.h"

#include "DataStorage/Features.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"

namespace UE::Editor::DataStorage
{
	FHierarchyViewerData::FHierarchyViewerData(ICoreProvider& Storage, FHierarchyHandle InHierarchyHandle)
		: HierarchyHandle(InHierarchyHandle)
	{
		RegisterQueries(Storage);
	}

	FHierarchyViewerData::~FHierarchyViewerData()
	{
		if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
		{
			UnRegisterQueries(*Storage);
		}
	}

	RowHandle FHierarchyViewerData::GetParent(const ICoreProvider& Storage, RowHandle InRow) const
	{
		return Storage.GetParentRow(HierarchyHandle, InRow);
	}

	void FHierarchyViewerData::WalkDepthFirst(const ICoreProvider& Storage, RowHandle InRow, ICoreProvider::FHierarchyIterationCallback VisitFn,
		ICoreProvider::ETraversalOrder TraversalOrder) const
	{
		Storage.WalkDepthFirst(HierarchyHandle, InRow, VisitFn, TraversalOrder);
	}

	FHierarchyHandle FHierarchyViewerData::GetHierarchy() const
	{
		return HierarchyHandle;
	}

	void FHierarchyViewerData::RegisterQueries(ICoreProvider& Storage)
	{
		using namespace UE::Editor::DataStorage::Queries;
		
		if (const UScriptStruct* ParentChangedColumn = Storage.GetParentChangedColumnType(HierarchyHandle))
		{
			ParentAddedQuery =
				Storage.RegisterQuery(
					Select(
						TEXT("On parent added to row"),
						FObserver(FObserver::EEvent::Add, ParentChangedColumn).SetExecutionMode(EExecutionMode::GameThread),
						[this](IQueryContext& Context, RowHandle Row)
						{
								ParentChangedEvent.Broadcast(Row);
						})
					.Compile());

			ParentRemovedQuery =
				Storage.RegisterQuery(
					Select(
						TEXT("On parent removed from row"),
						FObserver(FObserver::EEvent::Remove, ParentChangedColumn).SetExecutionMode(EExecutionMode::GameThread),
						[this](IQueryContext& Context, RowHandle Row)
						{
								ParentChangedEvent.Broadcast(Row);
						})
					.Compile());
		}
	}

	void FHierarchyViewerData::UnRegisterQueries(ICoreProvider& Storage)
	{
		Storage.UnregisterQuery(ParentAddedQuery);
		Storage.UnregisterQuery(ParentRemovedQuery);
	}

	FHierarchyViewerMultiData::FHierarchyViewerMultiData(ICoreProvider& Storage, TArray<FHierarchyHandle> OrderedHierarchyHandles)
	{
		for (FHierarchyHandle Handle : OrderedHierarchyHandles)
		{  
			TSharedRef<FHierarchyViewerData> Data = MakeShared<FHierarchyViewerData>(Storage, Handle);
			Data->OnHierarchyChangedEvent().AddLambda([this](RowHandle Row)
				{
					OnHierarchyChangedEvent().Broadcast(Row);
				});

			Hierarchies.Add(MoveTemp(Data));
		}
	}

	RowHandle FHierarchyViewerMultiData::GetParent(const ICoreProvider& Storage, RowHandle InRow) const
	{
		for (const TSharedPtr<FHierarchyViewerData>& Data : Hierarchies)
		{
			RowHandle Parent = Data->GetParent(Storage, InRow);

			if (Storage.IsRowAvailable(Parent))
			{
				return Parent;
			}
		}

		return InvalidRowHandle;
	}

	void FHierarchyViewerMultiData::WalkDepthFirst(const ICoreProvider& Storage, RowHandle InRow,
		ICoreProvider::FHierarchyIterationCallback VisitFn, ICoreProvider::ETraversalOrder TraversalOrder) const
	{
		TSet<RowHandle> Visited;
		
		for (const TSharedPtr<FHierarchyViewerData>& Data : Hierarchies)
		{
			Data->WalkDepthFirst(Storage, InRow, [&Visited, VisitFn](const ICoreProvider& Context, RowHandle Owner, RowHandle Target)
			{
				if (!Visited.Contains(Target))
				{
					VisitFn(Context, Owner, Target);
					Visited.Add(Target);
				}
			}, TraversalOrder);
		}
	}

	void FHierarchyViewerMultiData::ForEachHierarchyData(TFunctionRef<bool(const TSharedRef<FHierarchyViewerData>&)> VisitFn) const
	{
		for (const TSharedPtr<FHierarchyViewerData>& Data : Hierarchies)
		{
			if (Data)
			{
				if (!VisitFn(Data.ToSharedRef()))
				{
					return;
				}
			}
		}
	}

	FRelationTypeHierarchyViewerData::FRelationTypeHierarchyViewerData(RelationTypeHandle InRelationType)
		: FRelationTypeHierarchyViewerData(InRelationType, /*bInReverseDirection=*/false)
	{
	}

	FRelationTypeHierarchyViewerData::FRelationTypeHierarchyViewerData(RelationTypeHandle InRelationType, bool bInReverseDirection)
		: RelationType(InRelationType)
		, bReverseDirection(bInReverseDirection)
	{
	}

	RowHandle FRelationTypeHierarchyViewerData::GetParent(const ICoreProvider& Storage, RowHandle InRow) const
	{
		if (bReverseDirection)
		{
			return Storage.GetRelationSubject(RelationType, InRow);
		}
		return Storage.GetRelationObject(RelationType, InRow);
	}

	void FRelationTypeHierarchyViewerData::WalkDepthFirst(const ICoreProvider& Storage, RowHandle InRow,
		ICoreProvider::FHierarchyIterationCallback VisitFn, ICoreProvider::ETraversalOrder TraversalOrder) const
	{
		if (bReverseDirection)
		{
			// Reversed: natural children of a row are its relation Objects (the row is their Subject).
			// TraverseDescendants follows Subject-of-Object - so walk manually via ForEachRelationObject. 
			// Guard against cycles with a Visited set.
			TSet<RowHandle> Visited;
			auto Recurse = [&Storage, &VisitFn, &Visited, TraversalOrder, this](
				auto& RecurseRef, RowHandle Current, RowHandle Parent) -> void
			{
				if (Visited.Contains(Current))
				{
					return;
				}
				Visited.Add(Current);

				const bool bPreOrder = TraversalOrder == ICoreProvider::ETraversalOrder::PreOrder;
				if (bPreOrder)
				{
					VisitFn(Storage, Parent, Current);
				}
				Storage.ForEachRelationObject(RelationType, Current,
					[&RecurseRef, Current](RowHandle Child)
					{
						RecurseRef(RecurseRef, Child, Current);
					});
				if (!bPreOrder)
				{
					VisitFn(Storage, Parent, Current);
				}
			};
			Recurse(Recurse, InRow, InvalidRowHandle);
			return;
		}

		// TraverseDescendants callback: (Current, Parent, Depth)
		// FHierarchyIterationCallback:  (Context, Owner, Target) where Owner=Parent, Target=Current
		Storage.TraverseDescendants(RelationType, InRow,
			[&Storage, &VisitFn](RowHandle Current, RowHandle Parent, int32 /*Depth*/)
			{
				VisitFn(Storage, Parent, Current);
			},
			TraversalOrder);
	}
}
