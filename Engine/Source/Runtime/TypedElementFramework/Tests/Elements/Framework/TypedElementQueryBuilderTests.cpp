// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS
#include "TypedElementTestColumns.h"

#include "Algo/Sort.h"
#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "DataStorage/Features.h"
#include "DataStorage/Queries/Conditions.h"
#include "DataStorage/Queries/Description.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Tests/TestHarnessAdapter.h"
#include "UObject/Class.h"

namespace UE::Editor::DataStorage::Tests
{
	using namespace UE::Editor::DataStorage::Queries;

static void AppendColumnName(FString& Output, TWeakObjectPtr<const UScriptStruct> TypeInfo)
{
#if WITH_EDITORONLY_DATA
	static FName DisplayNameName("DisplayName");
	if (const FString* Name = TypeInfo->FindMetaData(DisplayNameName))
	{
		Output += *Name;
	}
#else
	Output += TEXT("<Unavailable>");
#endif
}

static bool TestMatching(FConditions& TestQuery, TArray<FColumnBase> RequestedColumns, bool Expected, bool Sort = false)
{
	ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);

	TestQuery.Compile(FEditorStorageQueryConditionCompileContext(Storage));
	
	if (Sort)
	{
		Algo::SortBy(RequestedColumns,
			[](const FColumnBase& Column) { return Column.TypeInfo.Get(); });
	}

	TArray<TWeakObjectPtr<const UScriptStruct>> Matches;
	bool Result = TestQuery.Verify(Matches, RequestedColumns);

	FString Description = (Result == Expected) ? TEXT("[Pass] ") : TEXT("[Fail] ");
	TestQuery.AppendToString(Description);

#if WITH_EDITORONLY_DATA
	{
		Description += " -> { ";
		auto It = RequestedColumns.begin();
		AppendColumnName(Description, (*It).TypeInfo);
		++It;
		for (; It != RequestedColumns.end(); ++It)
		{
			Description += ", ";
			AppendColumnName(Description, (*It).TypeInfo);
		}
		Description += " } ";
	}
#endif

	if (Expected)
	{
#if WITH_EDITORONLY_DATA
		if (!Matches.IsEmpty())
		{
			Description += " -> { ";
			auto It = Matches.begin();
			AppendColumnName(Description, *It);
			++It;
			for (; It != Matches.end(); ++It)
			{
				Description += ", ";
				AppendColumnName(Description, *It);
			}
			Description += " } ";
		}
#endif

		for (TWeakObjectPtr<const UScriptStruct> Match : Matches)
		{
			bool Found = false;
			for (const FColumnBase& Requested : RequestedColumns)
			{
				if (Match == Requested.TypeInfo)
				{
					Found = true;
					break;
				}
			}

			if (!Found)
			{
				Result = false;
				Description += " [Match failed]";
				break;
			}
		}
	}

	INFO(MoveTemp(Description));
	return (Result == Expected);
}

TEST_CASE_NAMED(FTypedElementQueryConditions_NoColumn, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions_NoColumn", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example;
	
	CHECK(Example.MinimumColumnMatchRequired() == 0);
	// Since there are no restrictions provided in the query, all input passes.
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>() }, true));
}

TEST_CASE_NAMED(FTypedElementQueryConditions_OneColumn, "Editor::DataStorage::Queries::FTypedElementQueryConditions_OneColumn", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example{ TColumn<FTestColumnA>() };

	CHECK(Example.MinimumColumnMatchRequired() == 1);
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>() }, true));
}

TEST_CASE_NAMED(FTypedElementQueryConditions1, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions A && B && C", "[ApplicationContextMask][EngineFilter]")
{
	TColumn<FTestColumnA> TestA;
	
	FConditions Example = TColumn<FTestColumnA>() && TColumn<FTestColumnB>() && TColumn<FTestColumnC>();
	
	CHECK(Example.MinimumColumnMatchRequired() == 3);
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>(), TColumn<FTestColumnC>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>(), TColumn<FTestColumnD>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions2, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions A || B || C", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example = TColumn<FTestColumnA>() || TColumn<FTestColumnB>() || TColumn<FTestColumnC>();
	
	CHECK(Example.MinimumColumnMatchRequired() == 1);
	CHECK(TestMatching(Example, { TColumn<FTestColumnB>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnB>(), TColumn<FTestColumnC>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnD>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions3, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions A && (B || C)", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example = TColumn<FTestColumnA>() && (TColumn<FTestColumnB>() || TColumn<FTestColumnC>());
	
	CHECK(Example.MinimumColumnMatchRequired() == 2);
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnD>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnD>(), TColumn<FTestColumnB>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions4, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions A && (B || C) && (D || E)", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example = 
		TColumn<FTestColumnA>() && 
		(TColumn<FTestColumnB>() || TColumn<FTestColumnC>()) &&
		(TColumn<FTestColumnD>() || TColumn<FTestColumnE>());
	
	CHECK(Example.MinimumColumnMatchRequired() == 3);
	
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>() }, false));

	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>(), TColumn<FTestColumnD>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>(), TColumn<FTestColumnE>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>(), TColumn<FTestColumnD>() }, true));

	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>(), TColumn<FTestColumnF>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnF>(), TColumn<FTestColumnD>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnB>(), TColumn<FTestColumnC>(), TColumn<FTestColumnD>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions5, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions (A || B) && (C || D) && (E || F)", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example =
		(TColumn<FTestColumnA>() || TColumn<FTestColumnB>()) &&
		(TColumn<FTestColumnC>() || TColumn<FTestColumnD>()) &&
		(TColumn<FTestColumnE>() || TColumn<FTestColumnF>());
	
	CHECK(Example.MinimumColumnMatchRequired() == 3); 
	
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>() }, false));
	
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>(), TColumn<FTestColumnE>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnB>(), TColumn<FTestColumnC>(), TColumn<FTestColumnE>() }, true));
	
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>(), TColumn<FTestColumnG>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnG>(), TColumn<FTestColumnD>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnG>(), TColumn<FTestColumnC>(), TColumn<FTestColumnD>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions6, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions ((A || B) && (C || D)) || (E && F)", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example =
		(
			(TColumn<FTestColumnA>() || TColumn<FTestColumnB>()) &&
			(TColumn<FTestColumnC>() || TColumn<FTestColumnD>())
		) ||
		(TColumn<FTestColumnE>() && TColumn<FTestColumnF>());
	
	CHECK(Example.MinimumColumnMatchRequired() == 2);

	CHECK(TestMatching(Example, { TColumn<FTestColumnA>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnC>() }, true));

	CHECK(TestMatching(Example, { TColumn<FTestColumnE>(), TColumn<FTestColumnF>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnG>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions7, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions (A && B) || (C && D) || (E && F)", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example =
		(TColumn<FTestColumnA>() && TColumn<FTestColumnB>()) ||
		(TColumn<FTestColumnC>() && TColumn<FTestColumnD>()) ||
		(TColumn<FTestColumnE>() && TColumn<FTestColumnF>());

	CHECK(Example.MinimumColumnMatchRequired() == 2);

	CHECK(TestMatching(Example, { TColumn<FTestColumnA>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnC>(), TColumn<FTestColumnD>() }, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnE>(), TColumn<FTestColumnF>() }, true));

	CHECK(TestMatching(Example, { TColumn<FTestColumnC>(), TColumn<FTestColumnD>(), TColumn<FTestColumnE>(), TColumn<FTestColumnF>() }, true));


	CHECK(TestMatching(Example, { TColumn<FTestColumnE>() }, false));
	CHECK(TestMatching(Example, { TColumn<FTestColumnG>() }, false));
}

TEST_CASE_NAMED(FTypedElementQueryConditions_MultiMatch, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions_MultiMatch", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example =
		(TColumn<FTestColumnA>() || TColumn<FTestColumnB>()) &&
		(TColumn<FTestColumnC>() || TColumn<FTestColumnD>()) &&
		(TColumn<FTestColumnE>() || TColumn<FTestColumnF>());

	CHECK(TestMatching(Example, 
		{ 
			TColumn<FTestColumnA>(), 
			TColumn<FTestColumnB>(), 
			TColumn<FTestColumnC>(), 
			TColumn<FTestColumnD>(),
			TColumn<FTestColumnE>(),
			TColumn<FTestColumnF>()
		}, true));

	CHECK(TestMatching(Example,
		{
			TColumn<FTestColumnA>(),
			TColumn<FTestColumnC>(),
			TColumn<FTestColumnE>(),
			TColumn<FTestColumnG>()
		}, true));
}

TEST_CASE_NAMED(FTypedElementQueryConditions_Sorted, "Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions_Sorted", "[ApplicationContextMask][EngineFilter]")
{
	FConditions Example =
		(TColumn<FTestColumnA>() && TColumn<FTestColumnB>()) ||
		(TColumn<FTestColumnC>() && TColumn<FTestColumnD>()) ||
		(TColumn<FTestColumnE>() && TColumn<FTestColumnF>());

	CHECK(Example.MinimumColumnMatchRequired() == 2);

	CHECK(TestMatching(Example, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>() }, true, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnC>(), TColumn<FTestColumnD>() }, true, true));
	CHECK(TestMatching(Example, { TColumn<FTestColumnE>(), TColumn<FTestColumnF>() }, true, true));

	CHECK(TestMatching(Example, { TColumn<FTestColumnC>(), TColumn<FTestColumnD>(), TColumn<FTestColumnE>(), TColumn<FTestColumnF>() }, true, true));
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_SingleFromClause, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_SingleFromClause", "[ApplicationContextMask][EngineFilter]")
{
	// Test: Select().From(TEXT("SomeTable")) compiles without error; FromTables has exactly one entry.
	FQueryDescription Query = Select().From(TEXT("TestTable")).Compile();

	CHECK(Query.FromTables.Num() == 1);
	CHECK(Query.FromTables[0].Name == FName(TEXT("TestTable")));
	CHECK(Query.FromTables[0].Scope == FQueryDescription::ETableScope::SelfOnly);
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_CountWithFrom, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_CountWithFrom", "[ApplicationContextMask][EngineFilter]")
{
	// Test: Count().From(TEXT("SomeTable")) also compiles.
	FQueryDescription Query = Count().From(TEXT("TestTable")).Compile();

	CHECK(Query.FromTables.Num() == 1);
	CHECK(Query.FromTables[0].Name == FName(TEXT("TestTable")));
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_ChainingMultipleClauses, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_ChainingMultipleClauses", "[ApplicationContextMask][EngineFilter]")
{
	// Test: Chaining .From().From() accumulates two entries in FromTables in insertion order.
	FQueryDescription Query = Select()
		.From(TEXT("TableA"))
		.From(TEXT("TableB"))
		.Compile();

	CHECK(Query.FromTables.Num() == 2);
	CHECK(Query.FromTables[0].Name == FName(TEXT("TableA")));
	CHECK(Query.FromTables[1].Name == FName(TEXT("TableB")));
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_DefaultScope, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_DefaultScope", "[ApplicationContextMask][EngineFilter]")
{
	// Test: Default scope on a single-arg .From(Name) is ETableScope::SelfOnly.
	FQueryDescription Query = Select().From(TEXT("TestTable")).Compile();

	CHECK(Query.FromTables[0].Scope == FQueryDescription::ETableScope::SelfOnly);
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_ExplicitScope, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_ExplicitScope", "[ApplicationContextMask][EngineFilter]")
{
	// Test: Explicit ETableScope::IncludeParents is stored correctly.
	FQueryDescription Query = Select()
		.From(TEXT("TestTable"), FQueryDescription::ETableScope::IncludeParents)
		.Compile();

	CHECK(Query.FromTables[0].Scope == FQueryDescription::ETableScope::IncludeParents);
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_WithWhere, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_WithWhere", "[ApplicationContextMask][EngineFilter]")
{
	// Test: .From().Where() does not crash and returns its respective builder type.
	FQueryDescription Query = Select()
		.From(TEXT("TestTable"))
		.Where()
		.All<FTestColumnA>()
		.Compile();

	CHECK(Query.FromTables.Num() == 1);
	CHECK(Query.FromTables[0].Name == FName(TEXT("TestTable")));
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_WithDependsOn, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_WithDependsOn", "[ApplicationContextMask][EngineFilter]")
{
	// Test: .From().DependsOn() does not crash and returns its respective builder type.
	FQueryDescription Query = Select()
		.From(TEXT("TestTable"))
		.DependsOn()
		.Compile();

	CHECK(Query.FromTables.Num() == 1);
	CHECK(Query.FromTables[0].Name == FName(TEXT("TestTable")));
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_CompileReturnsDescription, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_CompileReturnsDescription", "[ApplicationContextMask][EngineFilter]")
{
	// Test: .From().Compile() returns an FQueryDescription&& with FromTables containing the expected entries.
	FQueryDescription Query = Select()
		.From(TEXT("TableA"))
		.From(TEXT("TableB"))
		.From(TEXT("TableC"), FQueryDescription::ETableScope::IncludeParents)
		.Compile();

	CHECK(Query.FromTables.Num() == 3);
	CHECK(Query.FromTables[0].Name == FName(TEXT("TableA")));
	CHECK(Query.FromTables[0].Scope == FQueryDescription::ETableScope::SelfOnly);
	CHECK(Query.FromTables[1].Name == FName(TEXT("TableB")));
	CHECK(Query.FromTables[1].Scope == FQueryDescription::ETableScope::SelfOnly);
	CHECK(Query.FromTables[2].Name == FName(TEXT("TableC")));
	CHECK(Query.FromTables[2].Scope == FQueryDescription::ETableScope::IncludeParents);
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_NoFromClauses, "Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_NoFromClauses", "[ApplicationContextMask][EngineFilter]")
{
	// Test: Backward compatibility - queries without .From() still work.
	FQueryDescription Query = Select()
		.Where()
		.All<FTestColumnA>()
		.Compile();

	CHECK(Query.FromTables.Num() == 0);
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_WithReadOnlySelection,
	"Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_WithReadOnlySelection",
	"[ApplicationContextMask][EngineFilter]")
{
	// Select().ReadOnly<T>() populates SelectionTypes; .From() populates FromTables.
	// Both must survive in the compiled description without clobbering each other.
	FQueryDescription Query = Select()
		.ReadOnly<FTestColumnA>()
		.From("TestTable")
		.Compile();

	CHECK(Query.SelectionTypes.Num() == 1);
	CHECK(Query.FromTables.Num() == 1);
	CHECK(Query.FromTables[0].Name == FName("TestTable"));
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_From_WithFConditionsWhere,
	"Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_From_WithFConditionsWhere",
	"[ApplicationContextMask][EngineFilter]")
{
	// FFromCondition exposes two Where() overloads: simple (returns FSimpleQuery) and
	// FConditions (returns FQueryConditionQuery). This exercises the FConditions path.
	FQueryDescription Query = Select()
		.From("TestTable")
		.Where(TColumn<FTestColumnA>())
		.Compile();

	CHECK(Query.FromTables.Num() == 1);
	CHECK(Query.FromTables[0].Name == FName("TestTable"));
	CHECK(Query.Conditions.IsSet());
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_Count_Compile,
	"Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_Count_Compile",
	"[ApplicationContextMask][EngineFilter]")
{
	// Count and Select have separate Compile() implementations. Verify Count sets
	// Action correctly and leaves FromTables empty when no From() is chained.
	FQueryDescription Query = Count().Compile();

	CHECK(Query.Action == FQueryDescription::EActionType::Count);
	CHECK(Query.FromTables.Num() == 0);
}

TEST_CASE_NAMED(FTypedElementQueryBuilder_Count_WhereWithFConditions,
	"Editor::DataStorage::QueryBuilder::FTypedElementQueryBuilder_Count_WhereWithFConditions",
	"[ApplicationContextMask][EngineFilter]")
{
	// Count() supports both Where() overloads just as Select() does. Verify that the
	// FConditions overload sets Conditions and leaves Action as Count.
	FQueryDescription Query = Count()
		.Where(TColumn<FTestColumnA>())
		.Compile();

	CHECK(Query.Action == FQueryDescription::EActionType::Count);
	CHECK(Query.Conditions.IsSet());
}

TEST_CASE_NAMED(FTypedElementQueryConditions_TColumnFromRawPointer,
	"Editor::DataStorage::QueryBuilder::FTypedElementQueryConditions_TColumnFromRawPointer",
	"[ApplicationContextMask][EngineFilter]")
{
	// TColumn can be constructed from a raw UScriptStruct pointer as an alternative to
	// the type parameter form. Both must produce equivalent conditions and match results.
	FConditions FromTemplate = TColumn<FTestColumnA>() && TColumn<FTestColumnB>();
	FConditions FromRawPointer = TColumn(FTestColumnA::StaticStruct()) && TColumn(FTestColumnB::StaticStruct());

	CHECK(FromTemplate.MinimumColumnMatchRequired() == FromRawPointer.MinimumColumnMatchRequired());
	CHECK(TestMatching(FromRawPointer, { TColumn<FTestColumnA>(), TColumn<FTestColumnB>() }, true));
	CHECK(TestMatching(FromRawPointer, { TColumn<FTestColumnA>() }, false));
	CHECK(TestMatching(FromRawPointer, { TColumn<FTestColumnC>() }, false));
}

} // namespace UE::Editor::DataStorage::Tests

#endif // WITH_TESTS
