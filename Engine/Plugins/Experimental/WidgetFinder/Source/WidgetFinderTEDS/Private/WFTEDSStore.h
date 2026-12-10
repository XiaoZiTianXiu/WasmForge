// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "DataStorage/Handles.h"
#include "Delegates/IDelegateInstance.h"
#include "IWFCoreStore.h"
#include "UObject/NameTypes.h"
#include "WFCoreRecord.h"
#include "WFCoreTypes.h"

class IModularFeature;
class UScriptStruct;

namespace UE::Editor::DataStorage { class ICoreProvider; }
struct FWidgetFinderCapabilityColumn;
struct FWidgetFinderGeometryColumn;
struct FWidgetFinderPositionColumn;
struct FWidgetFinderIdentityColumn;
struct FWidgetFinderStateColumn;

namespace UE::WidgetFinderTEDS::Private
{
	/**
	 * TEDS (Editor Data Storage) backend. Game thread only.
	 *
	 * Mirrors each live widget into a row: a marker tag, the identity/hierarchy/state/capability/geometry columns, per-trait meta as dynamic columns,
	 * and the widget tree as a TEDS parent/child hierarchy. Rows are inspectable in Tools > TEDS Debugger while it is open.
	 *
	 * Upserts apply immediately, deletes queue for one batched removal at CommitTransaction so nothing may read the store inside a transaction.
	 * A parent whose row has not arrived yet is named rather than resolved, which makes upsert order irrelevant.
	 */
	class FTEDSStore final : public WidgetFinder::IStore
	{
	public:
		FTEDSStore() = default;
		virtual ~FTEDSStore() override;

		FTEDSStore(const FTEDSStore&) = delete;
		FTEDSStore& operator=(const FTEDSStore&) = delete;

		//~ Begin IStore
		virtual bool Open() override;
		virtual void Close() override;
		virtual bool IsOpen() const override;

		virtual void BeginTransaction() override;
		virtual void CommitTransaction() override;

		virtual void UpsertWidget(const WidgetFinder::FRecord& Record) override;
		virtual void DeleteWidget(WidgetFinder::FWidgetId StableId) override;
		virtual void ClearAll() override;

		virtual void QueryRows(TArray<WidgetFinder::FRecordPtr>& OutRows, bool bLoadMeta = true) const override;
		virtual bool QueryRow(WidgetFinder::FWidgetId StableId, WidgetFinder::FRecord& OutRecord, bool bLoadMeta = true) const override;
		virtual void LoadMetaInto(WidgetFinder::FRecord& Record) const override;
		virtual void QueryAllIds(TArray<WidgetFinder::FWidgetId>& OutIds) const override;
		virtual int32 GetWidgetCount() const override;
		//~ End IStore

	private:
		/** Resolve a widget row from its stable id, or InvalidRowHandle when absent. */
		Editor::DataStorage::RowHandle FindRow(WidgetFinder::FWidgetId StableId) const;

		/** Read every row into records, in display order, optionally loading meta. */
		void CollectAll(bool bLoadMeta, TArray<WidgetFinder::FRecordPtr>& OutRows) const;

		/** Fill a record from the row's read columns. */
		static void FillRecord(const FWidgetFinderIdentityColumn& Identity, const FWidgetFinderPositionColumn& Position,
			const FWidgetFinderStateColumn& State, const FWidgetFinderCapabilityColumn& Capability,
			const FWidgetFinderGeometryColumn& Geometry, WidgetFinder::FRecord& OutRecord);

		/** Copy a row's dynamic meta columns into the record, the keys coming from MetaKeysById. */
		void LoadMetaFor(Editor::DataStorage::RowHandle Row, WidgetFinder::FWidgetId StableId, WidgetFinder::FRecord& OutRecord) const;

		/** The dynamic column type for a meta key, cached: TEDS resolves it behind a lock on every call. */
		const UScriptStruct* GetMetaColumnType(FName Key) const;

		/** Point a row's parent edge at ParentId, naming a parent whose row has not arrived yet. */
		void WriteParentLink(Editor::DataStorage::RowHandle Row, WidgetFinder::FWidgetId ParentId);

		/** Drop the cached provider when TEDS gives it up. See ProviderUnregisteredHandle. */
		void OnDataStorageFeatureUnregistered(const FName& Type, IModularFeature* Feature);

		Editor::DataStorage::ICoreProvider* DataStorage = nullptr;
		Editor::DataStorage::TableHandle WidgetTable = Editor::DataStorage::InvalidTableHandle;
		Editor::DataStorage::FHierarchyHandle ParentChildHierarchy;
		Editor::DataStorage::QueryHandle ReadQuery = Editor::DataStorage::InvalidQueryHandle;

		/**
		 * Each row's current dynamic meta keys, driving diff-based meta updates and reads. One entry per stored
		 * row, keyless widgets included, which is also what the reads size their arrays from.
		 */
		TMap<WidgetFinder::FWidgetId, TSet<FName>> MetaKeysById;

		/** Meta key to its dynamic column type. Types live rooted for the session, so the pointers stay valid. */
		mutable TMap<FName, const UScriptStruct*> MetaColumnTypes;

		/** Rows unmapped by DeleteWidget this transaction, removed together at commit. */
		TArray<Editor::DataStorage::RowHandle> PendingRemovals;
		bool bInTransaction = false;

		/**
		 * TEDS tears itself down on FCoreDelegates::OnExit, before modules unload, so the provider can die
		 * while this backend still holds it. Watching for its unregistration keeps the pointer honest without
		 * re-probing the modular feature on every call.
		 */
		FDelegateHandle ProviderUnregisteredHandle;
	};
}
