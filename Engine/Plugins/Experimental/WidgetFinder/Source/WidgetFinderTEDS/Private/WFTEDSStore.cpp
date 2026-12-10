// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFTEDSStore.h"
#include "Algo/Sort.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/StringView.h"
#include "DataStorage/Features.h"
#include "DataStorage/MapKey.h"
#include "DataStorage/Queries/Conditions.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Features/IModularFeatures.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "WFTEDSColumns.h"
#include "WFTEDSFactory.h"
#include "WFTEDSLog.h"

namespace UE::WidgetFinderTEDS::Private
{
	namespace TEDSStore
	{
		/**
		 * The hierarchy is written for TEDS' own tooling: the query engine builds its graph from each record's
		 * ParentId, which is what both backends share, and never reads it.
		 *
		 * Edges are written as widgets are upserted, so turning this back on only picks up widgets that move
		 * afterwards. Refresh the panel to rebuild it whole.
		 */
		static bool bMaintainParentLinks = true;
		static FAutoConsoleVariableRef CVarMaintainParentLinks(
			TEXT("WidgetFinder.TEDS.MaintainParentLinks"),
			bMaintainParentLinks,
			TEXT("Mirror the widget hierarchy as a TEDS parent/child hierarchy, so it is browsable in the TEDS Debugger. Queries do not read it."));
	}

	FTEDSStore::~FTEDSStore()
	{
		Close();
	}

	bool FTEDSStore::Open()
	{
		using namespace UE::Editor::DataStorage;
		using namespace UE::Editor::DataStorage::Queries;

		// Reopening must not stack a second delegate binding or query on top of the first.
		Close();

		DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
		if (DataStorage == nullptr)
		{
			UE_LOGF(LogWidgetFinderTEDS, Warning, "Editor Data Storage (TEDS) is not available; cannot open the TEDS backend.");
			return false;
		}

		// UWidgetFinderTEDSFactory registered both once, at startup.
		WidgetTable = DataStorage->FindTable(WidgetTableName);
		ParentChildHierarchy = DataStorage->FindHierarchyByName(ParentChildHierarchyName);
		if (!DataStorage->IsTableValid(WidgetTable))
		{
			UE_LOGF(LogWidgetFinderTEDS, Error, "Widget Finder TEDS table '%ls' is not registered.",
				*WidgetTableName.ToString());
			DataStorage = nullptr;
			return false;
		}
		if (!DataStorage->IsValidHierarchyHandle(ParentChildHierarchy))
		{
			// Fatal rather than tolerated: every upsert would otherwise pass an invalid handle.
			UE_LOGF(LogWidgetFinderTEDS, Error, "Widget Finder TEDS hierarchy '%ls' is not registered.",
				*ParentChildHierarchyName.ToString());
			DataStorage = nullptr;
			return false;
		}

		// One data-only query over every store row, the callback is bound per RunQuery call.
		ReadQuery = DataStorage->RegisterQuery(
			Select()
				.ReadOnly<FWidgetFinderIdentityColumn, FWidgetFinderPositionColumn, FWidgetFinderStateColumn,
					FWidgetFinderCapabilityColumn, FWidgetFinderGeometryColumn>()
			.Where(TColumn<FWidgetFinderTag>())
			.Compile());

		ProviderUnregisteredHandle = IModularFeatures::Get().OnModularFeatureUnregistered().AddRaw(
			this, &FTEDSStore::OnDataStorageFeatureUnregistered);

		return ReadQuery != InvalidQueryHandle;
	}

	void FTEDSStore::OnDataStorageFeatureUnregistered(const FName& Type, IModularFeature* Feature)
	{
		using namespace UE::Editor::DataStorage;

		if (Type != StorageFeatureName || Feature != static_cast<IModularFeature*>(DataStorage))
		{
			return;
		}

		// The rows live in the store that is going away, so only stop pointing at it. Close() runs later and
		// must find the backend already shut.
		DataStorage = nullptr;
		ReadQuery = InvalidQueryHandle;
		MetaKeysById.Empty();
		MetaColumnTypes.Empty();
		PendingRemovals.Reset();
	}

	void FTEDSStore::Close()
	{
		using namespace UE::Editor::DataStorage;

		// Unconditional: OnDataStorageFeatureUnregistered may already have dropped the provider, and leaving
		// this bound would let the delegate fire into a destroyed backend.
		if (ProviderUnregisteredHandle.IsValid())
		{
			IModularFeatures::Get().OnModularFeatureUnregistered().Remove(ProviderUnregisteredHandle);
			ProviderUnregisteredHandle.Reset();
		}

		if (DataStorage == nullptr)
		{
			return;
		}

		// So the shared store, and the TEDS Debugger, don't retain stale widgets.
		ClearAll();

		if (ReadQuery != InvalidQueryHandle)
		{
			DataStorage->UnregisterQuery(ReadQuery);
			ReadQuery = InvalidQueryHandle;
		}
		DataStorage = nullptr;
	}

	bool FTEDSStore::IsOpen() const
	{
		using namespace UE::Editor::DataStorage;

		return DataStorage != nullptr && ReadQuery != InvalidQueryHandle;
	}

	void FTEDSStore::BeginTransaction()
	{
		bInTransaction = true;
	}

	void FTEDSStore::CommitTransaction()
	{
		using namespace UE::Editor::DataStorage;

		bInTransaction = false;

		// One batched removal grouped by archetype, where each single RemoveRow flushed the command buffer.
		if (!PendingRemovals.IsEmpty())
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::CommitRemovals);
			if (IsOpen())
			{
				DataStorage->BatchRemoveRows(PendingRemovals);
			}
			PendingRemovals.Reset();
		}
	}

	const UScriptStruct* FTEDSStore::GetMetaColumnType(FName Key) const
	{
		if (const UScriptStruct* const* Cached = MetaColumnTypes.Find(Key))
		{
			return *Cached;
		}
		const UScriptStruct* Type = DataStorage->GenerateDynamicColumnType(*FWidgetFinderMetaValueColumn::StaticStruct(), Key);
		MetaColumnTypes.Add(Key, Type);
		return Type;
	}

	Editor::DataStorage::RowHandle FTEDSStore::FindRow(WidgetFinder::FWidgetId StableId) const
	{
		using namespace UE::Editor::DataStorage;

		if (DataStorage == nullptr)
		{
			return InvalidRowHandle;
		}
		return DataStorage->LookupMappedRow(MappingDomain, FMapKeyView(StableId.Value));
	}

	void FTEDSStore::UpsertWidget(const WidgetFinder::FRecord& Record)
	{
		using namespace UE::Editor::DataStorage;

		if (!IsOpen())
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::UpsertWidget);

		RowHandle Row = FindRow(Record.StableId);
		bool bParentChanged = !DataStorage->IsRowAssigned(Row);
		if (bParentChanged)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::AddRow);
			Row = DataStorage->AddRow(WidgetTable);
			DataStorage->MapRow(MappingDomain, FMapKey(Record.StableId.Value), Row);
		}

		if (FWidgetFinderIdentityColumn* Identity = DataStorage->GetColumn<FWidgetFinderIdentityColumn>(Row))
		{
			// Still the previous parent at this point. A reparent re-identifies the widget, so today this can
			// only differ on a new row, but comparing keeps the edge right if identity ever stops encoding it.
			bParentChanged |= Identity->ParentId != Record.ParentId.Value;

			Identity->StableId = Record.StableId.Value;
			Identity->ParentId = Record.ParentId.Value;
			Identity->WindowTitle = Record.WindowTitle;
			Identity->Type = Record.Type;
			Identity->Name = Record.Name;
			Identity->Path = Record.Path;
			Identity->SourceLocation = Record.SourceLocation;
		}

		if (FWidgetFinderPositionColumn* Position = DataStorage->GetColumn<FWidgetFinderPositionColumn>(Row))
		{
			Position->Depth = Record.Depth;
			Position->SiblingIndex = Record.SiblingIndex;
			Position->TypeIndex = Record.TypeIndex;
		}

		if (FWidgetFinderStateColumn* State = DataStorage->GetColumn<FWidgetFinderStateColumn>(Row))
		{
			State->bVisible = Record.bVisible;
			State->bEnabled = Record.bEnabled;
			State->bHovered = Record.bHovered;
			State->bFocused = Record.bFocused;
			State->bDetached = Record.bDetached;
		}

		if (FWidgetFinderCapabilityColumn* Capability = DataStorage->GetColumn<FWidgetFinderCapabilityColumn>(Row))
		{
			Capability->bFocusable = Record.bFocusable;
			Capability->bHoverable = Record.bHoverable;
			Capability->bHasCustomNav = Record.bHasCustomNav;
		}

		if (FWidgetFinderGeometryColumn* Geometry = DataStorage->GetColumn<FWidgetFinderGeometryColumn>(Row))
		{
			Geometry->PosX = Record.PosX;
			Geometry->PosY = Record.PosY;
			Geometry->SizeX = Record.SizeX;
			Geometry->SizeY = Record.SizeY;
			Geometry->AbsSizeX = Record.AbsSizeX;
			Geometry->AbsSizeY = Record.AbsSizeY;
			Geometry->LastSeenFrame = Record.LastSeenFrame;
		}

		if (bParentChanged && TEDSStore::bMaintainParentLinks)
		{
			WriteParentLink(Row, Record.ParentId);
		}

		// The entry doubles as the row count, so it exists for a keyless widget too.
		// Nothing to diff or write when neither side has keys, which is most rows.
		TSet<FName>& TrackedKeys = MetaKeysById.FindOrAdd(Record.StableId);
		if (Record.Meta.IsEmpty() && TrackedKeys.IsEmpty())
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::WriteMeta);

		// Meta as dynamic columns, diffed against the row's tracked keys so an unchanged key is only
		// value-updated and never moves the row's archetype. TEDS keeps every archetype it sees as a table
		// variant for the session, so adding keys one at a time would leave a variant per prefix combination.
		TSet<FName> NewKeys;
		NewKeys.Reserve(Record.Meta.Num());

		TArray<const UScriptStruct*, TInlineAllocator<8>> ColumnsToAdd;
		for (const TPair<FName, FString>& Pair : Record.Meta)
		{
			NewKeys.Add(Pair.Key);
			if (!TrackedKeys.Contains(Pair.Key))
			{
				ColumnsToAdd.Add(GetMetaColumnType(Pair.Key));
			}
		}

		TArray<const UScriptStruct*, TInlineAllocator<8>> ColumnsToRemove;
		for (const FName& OldKey : TrackedKeys)
		{
			if (!NewKeys.Contains(OldKey))
			{
				ColumnsToRemove.Add(GetMetaColumnType(OldKey));
			}
		}

		// Guarded: an empty add and remove still fetches the archetype and flushes TEDS command buffer.
		if (!ColumnsToAdd.IsEmpty() || !ColumnsToRemove.IsEmpty())
		{
			DataStorage->AddRemoveColumns(Row, ColumnsToAdd, ColumnsToRemove);
		}

		// Once the columns exist, covering both freshly-added and already-present keys.
		for (const TPair<FName, FString>& Pair : Record.Meta)
		{
			if (void* Column = DataStorage->GetColumnData(Row, GetMetaColumnType(Pair.Key)))
			{
				static_cast<FWidgetFinderMetaValueColumn*>(Column)->Value = Pair.Value;
			}
		}

		TrackedKeys = MoveTemp(NewKeys);
	}

	void FTEDSStore::DeleteWidget(WidgetFinder::FWidgetId StableId)
	{
		using namespace UE::Editor::DataStorage;

		if (!IsOpen())
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::DeleteWidget);

		// Unmapped now, so a same-id upsert in this transaction gets a fresh row, removed at commit.
		// The hierarchy's CleanUp policy drops the row's edges, and a pending unresolved parent is a column on the row, so it goes too.
		const RowHandle Row = FindRow(StableId);
		if (DataStorage->IsRowAvailable(Row))
		{
			if (bInTransaction)
			{
				PendingRemovals.Add(Row);
			}
			else
			{
				DataStorage->RemoveRow(Row);
			}
		}
		DataStorage->RemoveRowMapping(MappingDomain, FMapKeyView(StableId.Value));
		MetaKeysById.Remove(StableId);
	}

	void FTEDSStore::ClearAll()
	{
		using namespace UE::Editor::DataStorage;
		using namespace UE::Editor::DataStorage::Queries;
		using namespace UE::WidgetFinder;

		if (DataStorage == nullptr || ReadQuery == InvalidQueryHandle)
		{
			return;
		}

		TArray<RowHandle> Rows;
		TArray<FWidgetId> Ids;
		Rows.Reserve(MetaKeysById.Num());
		Ids.Reserve(MetaKeysById.Num());
		DataStorage->RunQuery(ReadQuery, CreateDirectQueryCallbackBinding(
			[&Rows, &Ids](RowHandle Row, const FWidgetFinderIdentityColumn& Identity,
				const FWidgetFinderPositionColumn&, const FWidgetFinderStateColumn&,
				const FWidgetFinderCapabilityColumn&, const FWidgetFinderGeometryColumn&)
			{
				Rows.Add(Row);
				Ids.Add(FWidgetId(Identity.StableId));
			}));

		for (const FWidgetId Id : Ids)
		{
			DataStorage->RemoveRowMapping(MappingDomain, FMapKeyView(Id.Value));
		}
		if (!Rows.IsEmpty())
		{
			DataStorage->BatchRemoveRows(Rows);
		}
		// The read above collected any queued row too, so the batch just removed them.
		PendingRemovals.Reset();
		MetaKeysById.Empty();
	}

	void FTEDSStore::WriteParentLink(Editor::DataStorage::RowHandle Row, WidgetFinder::FWidgetId ParentId)
	{
		using namespace UE::Editor::DataStorage;

		if (ParentId.IsValid())
		{
			// By stable id rather than by row, so a child upserted before its parent still parents correctly:
			// TEDS resolves inline when the parent row exists, and its per-hierarchy processor later when not.
			DataStorage->SetUnresolvedParent(ParentChildHierarchy, Row, FMapKey(ParentId.Value), MappingDomain);
		}
		else
		{
			// A window root has no parent, and an invalid row orphans rather than leaving the old edge behind.
			DataStorage->SetParentRow(ParentChildHierarchy, Row, InvalidRowHandle);
		}
	}

	void FTEDSStore::FillRecord(const FWidgetFinderIdentityColumn& Identity, const FWidgetFinderPositionColumn& Position,
		const FWidgetFinderStateColumn& State, const FWidgetFinderCapabilityColumn& Capability,
		const FWidgetFinderGeometryColumn& Geometry, WidgetFinder::FRecord& OutRecord)
	{
		using namespace UE::WidgetFinder;

		OutRecord.StableId = FWidgetId(Identity.StableId);
		OutRecord.ParentId = FWidgetId(Identity.ParentId);
		OutRecord.WindowTitle = Identity.WindowTitle;
		OutRecord.Type = Identity.Type;
		OutRecord.Name = Identity.Name;
		OutRecord.Path = Identity.Path;
		OutRecord.SourceLocation = Identity.SourceLocation;

		OutRecord.Depth = Position.Depth;
		OutRecord.SiblingIndex = Position.SiblingIndex;
		OutRecord.TypeIndex = Position.TypeIndex;

		OutRecord.bVisible = State.bVisible;
		OutRecord.bEnabled = State.bEnabled;
		OutRecord.bHovered = State.bHovered;
		OutRecord.bFocused = State.bFocused;
		OutRecord.bDetached = State.bDetached;

		OutRecord.bFocusable = Capability.bFocusable;
		OutRecord.bHoverable = Capability.bHoverable;
		OutRecord.bHasCustomNav = Capability.bHasCustomNav;

		OutRecord.PosX = Geometry.PosX;
		OutRecord.PosY = Geometry.PosY;
		OutRecord.SizeX = Geometry.SizeX;
		OutRecord.SizeY = Geometry.SizeY;
		OutRecord.AbsSizeX = Geometry.AbsSizeX;
		OutRecord.AbsSizeY = Geometry.AbsSizeY;
		OutRecord.LastSeenFrame = Geometry.LastSeenFrame;
	}

	void FTEDSStore::LoadMetaFor(Editor::DataStorage::RowHandle Row, WidgetFinder::FWidgetId StableId,
		WidgetFinder::FRecord& OutRecord) const
	{
		using namespace UE::Editor::DataStorage;

		// Replaced, not appended to: this loads *all* of a row's meta, so a second call on the same record
		// would otherwise duplicate every pair.
		OutRecord.Meta.Reset();

		const TSet<FName>* Keys = MetaKeysById.Find(StableId);
		if (Keys == nullptr)
		{
			return;
		}
		for (const FName& Key : *Keys)
		{
			if (const void* Column = DataStorage->GetColumnData(Row, GetMetaColumnType(Key)))
			{
				OutRecord.Meta.Emplace(Key, static_cast<const FWidgetFinderMetaValueColumn*>(Column)->Value);
			}
		}
	}

	void FTEDSStore::CollectAll(bool bLoadMeta, TArray<WidgetFinder::FRecordPtr>& OutRows) const
	{
		using namespace UE::Editor::DataStorage;
		using namespace UE::Editor::DataStorage::Queries;
		using namespace UE::WidgetFinder;

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::CollectAll);

		OutRows.Reset();

		// One entry per stored row, so this is the exact count, not an estimate.
		OutRows.Reserve(MetaKeysById.Num());

		DataStorage->RunQuery(ReadQuery, CreateDirectQueryCallbackBinding(
			[this, bLoadMeta, &OutRows](RowHandle Row, const FWidgetFinderIdentityColumn& Identity,
				const FWidgetFinderPositionColumn& Position, const FWidgetFinderStateColumn& State,
				const FWidgetFinderCapabilityColumn& Capability, const FWidgetFinderGeometryColumn& Geometry)
			{
				FRecordPtr Record = MakeShared<FRecord>();
				FillRecord(Identity, Position, State, Capability, Geometry, *Record);
				if (bLoadMeta)
				{
					LoadMetaFor(Row, Record->StableId, *Record);
				}
				OutRows.Add(MoveTemp(Record));
			}));

		// Direct queries return rows unordered, so match the SQLite display order here. Case-sensitively, as
		// SQLite's ORDER BY does under its binary collation, where operator< is case-INSENSITIVE: two paths
		// differing only in case would compare equal, and an unstable sort could then permute them. Selectors
		// being unique, comparing every character makes this a total order.
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTEDSStore::SortRows);
		Algo::Sort(OutRows, [](const FRecordPtr& A, const FRecordPtr& B)
		{
			return A->Path.Compare(B->Path, ESearchCase::CaseSensitive) < 0;
		});
	}

	void FTEDSStore::QueryRows(TArray<WidgetFinder::FRecordPtr>& OutRows, bool bLoadMeta) const
	{
		OutRows.Reset();
		if (!IsOpen())
		{
			return;
		}
		CollectAll(bLoadMeta, OutRows);
	}

	bool FTEDSStore::QueryRow(WidgetFinder::FWidgetId StableId, WidgetFinder::FRecord& OutRecord, bool bLoadMeta) const
	{
		using namespace UE::Editor::DataStorage;

		if (!IsOpen())
		{
			return false;
		}

		// Straight column reads off the mapped row, so no query at all.
		const RowHandle Row = FindRow(StableId);
		if (!DataStorage->IsRowAssigned(Row))
		{
			return false;
		}

		const FWidgetFinderIdentityColumn* Identity = DataStorage->GetColumn<FWidgetFinderIdentityColumn>(Row);
		const FWidgetFinderPositionColumn* Position = DataStorage->GetColumn<FWidgetFinderPositionColumn>(Row);
		const FWidgetFinderStateColumn* State = DataStorage->GetColumn<FWidgetFinderStateColumn>(Row);
		const FWidgetFinderCapabilityColumn* Capability = DataStorage->GetColumn<FWidgetFinderCapabilityColumn>(Row);
		const FWidgetFinderGeometryColumn* Geometry = DataStorage->GetColumn<FWidgetFinderGeometryColumn>(Row);
		if (Identity == nullptr || Position == nullptr || State == nullptr || Capability == nullptr || Geometry == nullptr)
		{
			return false;
		}

		FillRecord(*Identity, *Position, *State, *Capability, *Geometry, OutRecord);
		if (bLoadMeta)
		{
			LoadMetaFor(Row, StableId, OutRecord);
		}
		return true;
	}

	void FTEDSStore::LoadMetaInto(WidgetFinder::FRecord& Record) const
	{
		using namespace UE::Editor::DataStorage;

		if (!IsOpen())
		{
			return;
		}
		const RowHandle Row = FindRow(Record.StableId);
		if (DataStorage->IsRowAssigned(Row))
		{
			LoadMetaFor(Row, Record.StableId, Record);
		}
	}

	void FTEDSStore::QueryAllIds(TArray<WidgetFinder::FWidgetId>& OutIds) const
	{
		using namespace UE::Editor::DataStorage;
		using namespace UE::Editor::DataStorage::Queries;
		using namespace UE::WidgetFinder;

		OutIds.Reset();
		if (!IsOpen())
		{
			return;
		}

		OutIds.Reserve(MetaKeysById.Num());
		DataStorage->RunQuery(ReadQuery, CreateDirectQueryCallbackBinding(
			[&OutIds](RowHandle, const FWidgetFinderIdentityColumn& Identity,
				const FWidgetFinderPositionColumn&, const FWidgetFinderStateColumn&,
				const FWidgetFinderCapabilityColumn&, const FWidgetFinderGeometryColumn&)
			{
				OutIds.Add(FWidgetId(Identity.StableId));
			}));
	}

	int32 FTEDSStore::GetWidgetCount() const
	{
		using namespace UE::Editor::DataStorage;

		if (!IsOpen())
		{
			return 0;
		}
		return static_cast<int32>(DataStorage->RunQuery(ReadQuery).Count);
	}
}
