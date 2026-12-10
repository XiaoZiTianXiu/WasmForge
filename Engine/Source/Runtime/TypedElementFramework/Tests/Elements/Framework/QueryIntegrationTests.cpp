// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS
#include "DataStorage/CommonTypes.h"
#include "DataStorage/Features.h"
#include "DataStorage/Queries/Conditions.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Framework/TypedElementQueryCapabilities.h"
#include "Elements/Framework/TypedElementQueryContext.h"
#include "Elements/Framework/TypedElementTestColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Misc/AutomationTest.h"

namespace UE::Editor::DataStorage::Queries::Tests
{
	BEGIN_DEFINE_SPEC(QueryIntegrationTestFixture, "Editor.DataStorage.QueryIntegration",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

		ICoreProvider* TedsInterface = nullptr;

		// Unique names prevent collisions with other test fixtures in the same session.
		const FName TableAName = "TestTable_QueryIntegration_A";
		const FName TableBName = "TestTable_QueryIntegration_B";
		const FName ParentTableName = "TestTable_QueryIntegration_Parent";
		const FName ChildTableName = "TestTable_QueryIntegration_Child";

		TableHandle TableA = InvalidTableHandle;
		TableHandle TableB = InvalidTableHandle;
		TableHandle ParentTable = InvalidTableHandle;
		TableHandle ChildTable = InvalidTableHandle;

		TArray<RowHandle> Rows;
		TArray<QueryHandle> RegisteredQueries;

		// RegisterTable is not idempotent; FindTable first to avoid re-registering.
		template<TColumnType... ColumnTypes>
		TableHandle FindOrRegisterTable(const FName& Name)
		{
			TableHandle Handle = TedsInterface->FindTable(Name);
			if (Handle == InvalidTableHandle)
			{
				Handle = TedsInterface->RegisterTable<ColumnTypes...>(Name);
			}
			return Handle;
		}

		// Registers a child table whose Parent is set to SourceTable in the table manager.
		template<TColumnType... ColumnTypes>
		TableHandle FindOrRegisterChildTable(const FName& Name, TableHandle SourceTable)
		{
			TableHandle Handle = TedsInterface->FindTable(Name);
			if (Handle == InvalidTableHandle)
			{
				Handle = TedsInterface->RegisterTable<ColumnTypes...>(
					Name, FTableRegistrationOptions{ .SourceTable = SourceTable });
			}
			return Handle;
		}

		RowHandle AddTrackedRow(TableHandle Table)
		{
			RowHandle Row = TedsInterface->AddRow(Table);
			Rows.Add(Row);
			return Row;
		}

		QueryHandle RegisterTrackedQuery(FQueryDescription&& Query)
		{
			QueryHandle Handle = TedsInterface->RegisterQuery(MoveTemp(Query));
			if (Handle != InvalidQueryHandle)
			{
				RegisteredQueries.Add(Handle);
			}
			return Handle;
		}

		TSet<RowHandle> RunAndCollect(QueryHandle Handle)
		{
			TSet<RowHandle> Result;
			TedsInterface->RunQuery(Handle, ERunQueryFlags::Default,
				[&Result](TQueryContext<CurrentBatchInfo> Context)
				{
					Context.ForEachRow([&Result](RowHandle Row)
					{
						Result.Add(Row);
					});
				});
			return Result;
		}

	END_DEFINE_SPEC(QueryIntegrationTestFixture)

	void QueryIntegrationTestFixture::Define()
	{
		BeforeEach([this]()
		{
			TedsInterface = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
			TestTrue("TEDS interface must be available", TedsInterface != nullptr);

			// TableA has columns A and B; TableB has columns A and C. Both share A so
			// tests can verify From() selects by table, not merely by column presence.
			TableA = FindOrRegisterTable<FTestColumnA, FTestColumnB>(TableAName);
			TableB = FindOrRegisterTable<FTestColumnA, FTestColumnC>(TableBName);

			// ParentTable has column A. ChildTable derives from it and adds B, giving
			// the two a parent-child relationship for IncludeParents tests.
			ParentTable = FindOrRegisterTable<FTestColumnA>(ParentTableName);
			ChildTable = FindOrRegisterChildTable<FTestColumnA, FTestColumnB>(
				ChildTableName, ParentTable);
		});

		AfterEach([this]()
		{
			for (RowHandle Row : Rows)
			{
				TedsInterface->RemoveRow(Row);
			}
			Rows.Empty();

			for (QueryHandle Handle : RegisteredQueries)
			{
				TedsInterface->UnregisterQuery(Handle);
			}
			RegisteredQueries.Empty();

			TedsInterface = nullptr;
		});

		Describe("From", [this]
		{
			It("SingleFrom_FiltersToNamedTable",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// A single From() clause must restrict results to rows in that table only.
				RowHandle RowA = AddTrackedRow(TableA);
				RowHandle RowB = AddTrackedRow(TableB);

				FQueryDescription Query = Select().From(TableAName).Compile();
				QueryHandle Handle = RegisterTrackedQuery(MoveTemp(Query));

				TSet<RowHandle> Result = RunAndCollect(Handle);
				TestTrue("Row in the named table is returned", Result.Contains(RowA));
				TestFalse("Row in a different table is excluded", Result.Contains(RowB));
			});

			It("MultipleFrom_ORSemantics",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// Multiple From() clauses are OR'd: rows from any named table match.
				RowHandle RowA = AddTrackedRow(TableA);
				RowHandle RowB = AddTrackedRow(TableB);

				FQueryDescription Query = Select()
					.From(TableAName)
					.From(TableBName)
					.Compile();
				QueryHandle Handle = RegisterTrackedQuery(MoveTemp(Query));

				TSet<RowHandle> Result = RunAndCollect(Handle);
				TestTrue("Row from first named table is returned", Result.Contains(RowA));
				TestTrue("Row from second named table is returned", Result.Contains(RowB));
			});

			It("IncludeParents_WalksHierarchy",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// IncludeParents walks the table's ancestor chain and ORs each parent's
				// tag into the condition, so rows in ancestor tables are also returned.
				RowHandle ParentRow = AddTrackedRow(ParentTable);
				RowHandle ChildRow = AddTrackedRow(ChildTable);

				FQueryDescription Query = Select()
					.From(ChildTableName, FQueryDescription::ETableScope::IncludeParents)
					.Compile();
				QueryHandle Handle = RegisterTrackedQuery(MoveTemp(Query));

				TSet<RowHandle> Result = RunAndCollect(Handle);
				TestTrue("Row in the child table is returned", Result.Contains(ChildRow));
				TestTrue("Row in the parent table is returned via IncludeParents",
					Result.Contains(ParentRow));
			});

			It("FromPlusLegacyWhere_BothApply",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// From() and Where().All<>() are AND'd at registration time via
				// SetupFromTables injecting SimpleAny conditions alongside existing ones.
				RowHandle RowA = AddTrackedRow(TableA); // TableA has FTestColumnB
				RowHandle RowB = AddTrackedRow(TableB); // TableB does not have FTestColumnB

				FQueryDescription Query = Select()
					.From(TableAName)
					.Where()
						.All<FTestColumnB>()
					.Compile();
				QueryHandle Handle = RegisterTrackedQuery(MoveTemp(Query));

				TSet<RowHandle> Result = RunAndCollect(Handle);
				TestTrue("Row satisfying both From and Where is returned", Result.Contains(RowA));
				TestFalse("Row excluded by From is not returned", Result.Contains(RowB));
			});

			It("FromPlusFConditionsWhere_BothApply",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// From() and Where(FConditions) are AND'd via the FConditions merge path
				// in SetupFromTables, distinct from the SimpleAny injection used for
				// legacy Where().
				RowHandle RowA = AddTrackedRow(TableA); // TableA has FTestColumnB
				RowHandle RowB = AddTrackedRow(TableB); // TableB does not have FTestColumnB

				FQueryDescription Query = Select()
					.From(TableAName)
					.Where(TColumn<FTestColumnB>())
					.Compile();
				QueryHandle Handle = RegisterTrackedQuery(MoveTemp(Query));

				TSet<RowHandle> Result = RunAndCollect(Handle);
				TestTrue("Row satisfying both From and FConditions is returned",
					Result.Contains(RowA));
				TestFalse("Row excluded by From is not returned", Result.Contains(RowB));
			});

			It("NoFrom_BackwardCompat",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// Omitting From() must not change existing query behavior: all rows
				// matching the column condition across any table are returned.
				RowHandle RowA = AddTrackedRow(TableA);
				RowHandle RowB = AddTrackedRow(TableB);

				// Both TableA and TableB contain FTestColumnA.
				FQueryDescription Query = Select()
					.Where()
						.All<FTestColumnA>()
					.Compile();
				QueryHandle Handle = RegisterTrackedQuery(MoveTemp(Query));

				TSet<RowHandle> Result = RunAndCollect(Handle);
				TestTrue("TableA row is returned without a From filter", Result.Contains(RowA));
				TestTrue("TableB row is returned without a From filter", Result.Contains(RowB));
			});
		});

		Describe("TableInfo", [this]
		{
			It("GetTagForTable_ByName_MatchesGetTagForTable_ByHandle",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// GetTagForTable(FName) must return the same tag as GetTagForTable(FindTable(Name)).
				const UScriptStruct* TagByHandle = TedsInterface->GetTagForTable(TableA);
				const UScriptStruct* TagByName = TedsInterface->GetTagForTable(TableAName);
				TestNotNull("Tag retrieved by handle must be valid", TagByHandle);
				TestEqual("Tag retrieved by name must match tag retrieved by handle", TagByName, TagByHandle);
			});

			It("GetTagForTable_ByName_UnknownTable_ReturnsNull",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// An unknown table name must produce a nullptr, not a crash.
				const UScriptStruct* Tag = TedsInterface->GetTagForTable(FName("NonExistentTable_QueryIntegration"));
				TestNull("Unknown table name must return nullptr", Tag);
			});

			It("IsInTable_ByHandle_RowInTable_ReturnsTrue",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// A row added to TableA must report true for IsInTable with TableA's handle.
				RowHandle Row = AddTrackedRow(TableA);
				TestTrue("Row in table must return true", TedsInterface->IsInTable(Row, TableA));
			});

			It("IsInTable_ByHandle_RowInDifferentTable_ReturnsFalse",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// A row from TableB must not match TableA's handle.
				RowHandle Row = AddTrackedRow(TableB);
				TestFalse("Row in a different table must return false", TedsInterface->IsInTable(Row, TableA));
			});

			It("IsInTable_ByHandle_InvalidHandle_ReturnsFalse",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// An invalid table handle must not crash and must return false.
				RowHandle Row = AddTrackedRow(TableA);
				TestFalse("Invalid table handle must return false", TedsInterface->IsInTable(Row, InvalidTableHandle));
			});

			It("IsInTable_ByHandle_InvalidRowHandle_ReturnsFalse",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// An invalid row handle must not crash and must return false.
				TestFalse("Invalid row handle must return false", TedsInterface->IsInTable(InvalidRowHandle, TableA));
			});

			It("IsInTable_RowInNamedTable_ReturnsTrue",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// A row added to TableA must report true for IsInTable with TableA's name.
				RowHandle Row = AddTrackedRow(TableA);
				TestTrue("Row in named table must return true", TedsInterface->IsInTable(Row, TableAName));
			});

			It("IsInTable_RowInDifferentTable_ReturnsFalse",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// A row from TableB must not match TableA's name.
				RowHandle Row = AddTrackedRow(TableB);
				TestFalse("Row in a different table must return false", TedsInterface->IsInTable(Row, TableAName));
			});

			It("IsInTable_UnknownTableName_ReturnsFalse",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// An unknown table name must not crash and must return false.
				RowHandle Row = AddTrackedRow(TableA);
				TestFalse("Unknown table name must return false", TedsInterface->IsInTable(Row, FName("NonExistentTable_QueryIntegration")));
			});

			It("IsInTable_InvalidRowHandle_ReturnsFalse",
				EAsyncExecution::TaskGraphMainTick, [this]()
			{
				// An invalid row handle must not crash and must return false.
				TestFalse("Invalid row handle must return false", TedsInterface->IsInTable(InvalidRowHandle, TableAName));
			});
		});
	}
} // namespace UE::Editor::DataStorage::Queries::Tests

#endif // WITH_TESTS
