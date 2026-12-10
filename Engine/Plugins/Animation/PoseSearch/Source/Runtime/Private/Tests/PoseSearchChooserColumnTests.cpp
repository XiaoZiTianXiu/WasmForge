// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Chooser.h"
#include "Editor.h"
#include "Misc/Guid.h"
#include "ObjectChooser_Asset.h"
#include "ObjectTools.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumn.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumnMapping.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#define LOCTEXT_NAMESPACE "PoseSearchChooserColumnTests"

namespace UE::PoseSearch::Private
{
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

	static FPoseSearchColumn* GetPoseSearchColumn(UChooserTable& Chooser)
	{
		for (FInstancedStruct& ColumnData : Chooser.ColumnsStructs)
		{
			if (FPoseSearchColumn* PoseSearchColumn = ColumnData.GetMutablePtr<FPoseSearchColumn>())
			{
				return PoseSearchColumn;
			}
		}
		return nullptr;
	}

	// grows the results and the pose search column together, every new row referencing Database, the way the chooser editor populates a table
	static void AddRows(UChooserTable& Chooser, int32 NumRowsToAdd, UPoseSearchDatabase& Database)
	{
		for (int32 Index = 0; Index < NumRowsToAdd; ++Index)
		{
			Chooser.ResultsStructs.AddDefaulted_GetRef().InitializeAs<FAssetChooser>();
		}

		FPoseSearchColumn* PoseSearchColumn = GetPoseSearchColumn(Chooser);
		check(PoseSearchColumn);

		const int32 NumRows = Chooser.ResultsStructs.Num();
		static_cast<FChooserColumnBase*>(PoseSearchColumn)->SetNumRows(NumRows);
		for (int32 RowIndex = 0; RowIndex < NumRows; ++RowIndex)
		{
			PoseSearchColumn->EditRowValue(RowIndex).Database = &Database;
		}
	}

	static void AddPoseSearchColumn(UChooserTable& Chooser, int32 NumRows, UPoseSearchDatabase& Database)
	{
		FInstancedStruct& ColumnData = Chooser.ColumnsStructs.AddDefaulted_GetRef();
		ColumnData.InitializeAs<FPoseSearchColumn>();
		ColumnData.GetMutable<FChooserColumnBase>().Initialize(&Chooser);

		AddRows(Chooser, NumRows, Database);
	}

	// number of (column, row) cells referencing Database in the mapping held by the pose search column of Chooser
	static int32 GetNumMappedRows(UChooserTable& Chooser, const UPoseSearchDatabase& Database)
	{
		FPoseSearchColumn* PoseSearchColumn = GetPoseSearchColumn(Chooser);
		return PoseSearchColumn ? PoseSearchColumn->GetMapping().GetNumIndexesInDatabase(&Database) : INDEX_NONE;
	}

	static bool IsMappingUpToDate(UChooserTable& Chooser)
	{
		FPoseSearchColumn* PoseSearchColumn = GetPoseSearchColumn(Chooser);
		return PoseSearchColumn && PoseSearchColumn->GetMapping().Equals(FMapping(Chooser.GetRootChooser()));
	}

	static void DisableRow(UChooserTable& Chooser, int32 RowIndex)
	{
		Chooser.DisabledRows.SetNumZeroed(Chooser.ResultsStructs.Num());
		Chooser.DisabledRows[RowIndex] = true;
	}

	// database index of the (column, row) cell of Chooser's pose search column
	static int32 FindIndexInDatabase(UChooserTable& Chooser, int32 RowIndex, const UPoseSearchDatabase& Database)
	{
		FPoseSearchColumn* PoseSearchColumn = GetPoseSearchColumn(Chooser);
		return PoseSearchColumn ? PoseSearchColumn->GetMapping().FindIndexInDatabase(RowIndex, PoseSearchColumn, &Database) : INDEX_NONE;
	}

	// root chooser (transient unless told otherwise) with a nested database and one pose search column of NumRows rows, all referencing the database
	struct FPoseSearchColumnTestChooser
	{
		TStrongObjectPtr<UChooserTable> RootChooser;
		TStrongObjectPtr<UPoseSearchDatabase> Database;

		explicit FPoseSearchColumnTestChooser(int32 NumRows, UObject* RootOuter = GetTransientPackage(), EObjectFlags RootFlags = RF_Transactional)
		{
			RootChooser.Reset(NewObject<UChooserTable>(RootOuter, NAME_None, RootFlags));
			Database.Reset(NewObject<UPoseSearchDatabase>(RootChooser.Get(), NAME_None, RF_Transactional));
			RootChooser->AddNestedObject(Database.Get());

			AddPoseSearchColumn(*RootChooser, NumRows, *Database);
		}

		// for the tests destroying the tree: the strong references would keep it alive and count as referencers of it
		void ReleaseStrongReferences()
		{
			RootChooser.Reset();
			Database.Reset();
		}

		UChooserTable* AddNestedChooser(int32 NumRows) const
		{
			UChooserTable* NestedChooser = NewObject<UChooserTable>(RootChooser.Get(), NAME_None, RF_Transactional);
			NestedChooser->RootChooser = RootChooser.Get();
			RootChooser->AddNestedObject(NestedChooser);
			AddPoseSearchColumn(*NestedChooser, NumRows, *Database);

			// the nested chooser is the result of a new root row; that row is not mapped itself, the nested chooser rows are
			FInstancedStruct& NestedResult = RootChooser->ResultsStructs.AddDefaulted_GetRef();
			NestedResult.InitializeAs<FNestedChooser>();
			NestedResult.GetMutable<FNestedChooser>().Chooser = NestedChooser;
			static_cast<FChooserColumnBase*>(GetPoseSearchColumn(*RootChooser))->SetNumRows(RootChooser->ResultsStructs.Num());

			return NestedChooser;
		}

		int32 GetNumMappedRows() const
		{
			return Private::GetNumMappedRows(*RootChooser, *Database);
		}

		bool IsMappingUpToDate() const
		{
			return Private::IsMappingUpToDate(*RootChooser);
		}
	};

	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
} // namespace UE::PoseSearch::Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchChooserColumnMappingFollowsEditsTest, "Animation.PoseSearch.ChooserColumn.Mapping.FollowsChooserEdits", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchChooserColumnMappingFollowsEditsTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	FPoseSearchColumnTestChooser TestChooser(2);
	TestEqual(TEXT("No mapping before the chooser notifies a change"), TestChooser.GetNumMappedRows(), 0);

	TestChooser.RootChooser->PostEditChange();
	TestEqual(TEXT("Mapping after the first change"), TestChooser.GetNumMappedRows(), 2);
	TestTrue(TEXT("Mapping matches the chooser after the first change"), TestChooser.IsMappingUpToDate());

	AddRows(*TestChooser.RootChooser, 1, *TestChooser.Database);
	TestEqual(TEXT("Mapping is untouched until the chooser notifies the change"), TestChooser.GetNumMappedRows(), 2);
	TestChooser.RootChooser->PostEditChange();
	TestEqual(TEXT("Mapping after adding a row"), TestChooser.GetNumMappedRows(), 3);
	TestTrue(TEXT("Mapping matches the chooser after adding a row"), TestChooser.IsMappingUpToDate());

	// a change notified by a nested chooser must refresh the root column too, since every column of the tree holds the whole tree mapping
	UChooserTable* NestedChooser = TestChooser.AddNestedChooser(2);
	NestedChooser->PostEditChange();
	TestEqual(TEXT("Root mapping after adding a nested chooser"), TestChooser.GetNumMappedRows(), 5);
	TestEqual(TEXT("Nested mapping after adding a nested chooser"), GetNumMappedRows(*NestedChooser, *TestChooser.Database), 5);

	AddRows(*NestedChooser, 1, *TestChooser.Database);
	NestedChooser->PostEditChange();
	TestEqual(TEXT("Root mapping after adding a nested row"), TestChooser.GetNumMappedRows(), 6);
	TestTrue(TEXT("Root mapping matches the chooser after adding a nested row"), TestChooser.IsMappingUpToDate());
	TestTrue(TEXT("Nested mapping matches the chooser after adding a nested row"), IsMappingUpToDate(*NestedChooser));

	return true;
}

// undo reloads ColumnsStructs from the transaction buffer, destroying and reconstructing every column: the mapping has to be regenerated
// from the PostEditChange that PostEditUndo broadcasts, since no column constructor is involved in the subscription anymore
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchChooserColumnMappingSurvivesUndoRedoTest, "Animation.PoseSearch.ChooserColumn.Mapping.SurvivesUndoRedo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchChooserColumnMappingSurvivesUndoRedoTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	FPoseSearchColumnTestChooser TestChooser(2);
	TestChooser.RootChooser->PostEditChange();
	TestEqual(TEXT("Mapping before the transaction"), TestChooser.GetNumMappedRows(), 2);

	auto AddRowInTransaction = [&TestChooser]()
	{
		const FScopedTransaction Transaction(LOCTEXT("AddRow", "Add Row"));
		TestChooser.RootChooser->Modify();
		AddRows(*TestChooser.RootChooser, 1, *TestChooser.Database);
		TestChooser.RootChooser->PostEditChange();
	};

	AddRowInTransaction();
	TestEqual(TEXT("Mapping after the transaction"), TestChooser.GetNumMappedRows(), 3);

	TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
	TestEqual(TEXT("Rows after undo"), GetPoseSearchColumn(*TestChooser.RootChooser)->GetNumRows(), 2);
	TestEqual(TEXT("Mapping after undo"), TestChooser.GetNumMappedRows(), 2);
	TestTrue(TEXT("Mapping matches the chooser after undo"), TestChooser.IsMappingUpToDate());
	TestTrue(TEXT("Chooser is consistent after undo"), CheckConsistency(TestChooser.RootChooser.Get()));

	TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
	TestEqual(TEXT("Rows after redo"), GetPoseSearchColumn(*TestChooser.RootChooser)->GetNumRows(), 3);
	TestEqual(TEXT("Mapping after redo"), TestChooser.GetNumMappedRows(), 3);
	TestTrue(TEXT("Mapping matches the chooser after redo"), TestChooser.IsMappingUpToDate());

	// the columns rebuilt by undo / redo must keep following further edits
	AddRowInTransaction();
	TestEqual(TEXT("Mapping after editing again"), TestChooser.GetNumMappedRows(), 4);
	TestTrue(TEXT("Mapping matches the chooser after editing again"), TestChooser.IsMappingUpToDate());

	TestTrue(TEXT("Undo the second edit"), GEditor->UndoTransaction());
	TestEqual(TEXT("Mapping after undoing the second edit"), TestChooser.GetNumMappedRows(), 3);
	TestTrue(TEXT("Undo the first edit"), GEditor->UndoTransaction());
	TestEqual(TEXT("Mapping after undoing the first edit"), TestChooser.GetNumMappedRows(), 2);
	TestTrue(TEXT("Mapping matches the chooser after undoing everything"), TestChooser.IsMappingUpToDate());

	return true;
}

// a cook save strips the disabled rows out of the live table in place, shifting the indices of the rows after them, with no PostEditChange:
// a mapping still keyed on the old indices resolves the wrong database entries (and fails Validate) when the cook evaluates the chooser
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchChooserColumnMappingSurvivesCookStripTest, "Animation.PoseSearch.ChooserColumn.Mapping.SurvivesCookStrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchChooserColumnMappingSurvivesCookStripTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	FPoseSearchColumnTestChooser TestChooser(3);
	UChooserTable* NestedChooser = TestChooser.AddNestedChooser(2);
	DisableRow(*TestChooser.RootChooser, 1);
	DisableRow(*NestedChooser, 0);
	TestChooser.RootChooser->PostEditChange();
	// root rows 0 and 2, nested row 1
	TestEqual(TEXT("Mapping before the cook strip"), TestChooser.GetNumMappedRows(), 3);
	TestTrue(TEXT("Mapping matches the chooser before the cook strip"), TestChooser.IsMappingUpToDate());
	TestEqual(TEXT("Database index of root row 2 before the cook strip"), FindIndexInDatabase(*TestChooser.RootChooser, 2, *TestChooser.Database), 1);

	// what UChooserTable::PreSave runs for the cook save of the root, then of every nested table of the package
	TestChooser.RootChooser->PopulateCookedData(true);
	TestEqual(TEXT("Root rows after the root strip"), GetPoseSearchColumn(*TestChooser.RootChooser)->GetNumRows(), 3);
	TestTrue(TEXT("Root mapping matches the chooser after the root strip"), TestChooser.IsMappingUpToDate());
	TestTrue(TEXT("Nested mapping matches the chooser after the root strip"), IsMappingUpToDate(*NestedChooser));
	TestEqual(TEXT("Mapping after the root strip"), TestChooser.GetNumMappedRows(), 3);
	TestEqual(TEXT("Database index of the shifted root row after the root strip"), FindIndexInDatabase(*TestChooser.RootChooser, 1, *TestChooser.Database), 1);

	NestedChooser->PopulateCookedData(true);
	TestEqual(TEXT("Nested rows after the nested strip"), GetPoseSearchColumn(*NestedChooser)->GetNumRows(), 1);
	TestTrue(TEXT("Root mapping matches the chooser after the nested strip"), TestChooser.IsMappingUpToDate());
	TestTrue(TEXT("Nested mapping matches the chooser after the nested strip"), IsMappingUpToDate(*NestedChooser));
	TestEqual(TEXT("Mapping after the nested strip"), TestChooser.GetNumMappedRows(), 3);
	TestEqual(TEXT("Database index of the shifted nested row after the nested strip"), FindIndexInDatabase(*NestedChooser, 0, *TestChooser.Database), 2);

	return true;
}

// the cook strip also destroys disabled columns: a disabled column is not evaluated, so its rows are not database entries before the strip either,
// and the mapping copies held by the other columns of the tree must not keep pointing at the destroyed column
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchChooserColumnMappingSurvivesCookStripOfDisabledColumnTest, "Animation.PoseSearch.ChooserColumn.Mapping.SurvivesCookStripOfDisabledColumn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchChooserColumnMappingSurvivesCookStripOfDisabledColumnTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	FPoseSearchColumnTestChooser TestChooser(2);
	UChooserTable* NestedChooser = TestChooser.AddNestedChooser(2);
	GetPoseSearchColumn(*TestChooser.RootChooser)->bDisabled = true;
	TestChooser.RootChooser->PostEditChange();
	TestEqual(TEXT("Nested mapping before the cook strip"), GetNumMappedRows(*NestedChooser, *TestChooser.Database), 2);
	TestTrue(TEXT("Nested mapping matches the chooser before the cook strip"), IsMappingUpToDate(*NestedChooser));

	TestChooser.RootChooser->PopulateCookedData(true);
	TestNull(TEXT("Root column after the cook strip"), GetPoseSearchColumn(*TestChooser.RootChooser));
	TestTrue(TEXT("Nested mapping matches the chooser after the cook strip"), IsMappingUpToDate(*NestedChooser));
	TestEqual(TEXT("Nested mapping after the cook strip"), GetNumMappedRows(*NestedChooser, *TestChooser.Database), 2);

	return true;
}

// a force delete of the root asset nulls every reference to it before destroying it, the RootChooser of its nested tables included, and notifies
// each nested table of the redirect with a PostEditChangeProperty: the databases are still outered to the old root, and a nested table that
// now believes it is a root must not regenerate the mapping from what is left of the tree
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchChooserColumnMappingIgnoresRootReferenceRemovalTest, "Animation.PoseSearch.ChooserColumn.Mapping.IgnoresRootReferenceRemoval", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchChooserColumnMappingIgnoresRootReferenceRemovalTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	FPoseSearchColumnTestChooser TestChooser(2);
	UChooserTable* NestedChooser = TestChooser.AddNestedChooser(2);
	TestChooser.RootChooser->PostEditChange();
	TestEqual(TEXT("Nested mapping before the root references are removed"), GetNumMappedRows(*NestedChooser, *TestChooser.Database), 4);

	// what ObjectTools::ForceDeleteObjects runs on the root before destroying it
	TArray<UObject*> ObjectsToReplace = { TestChooser.RootChooser.Get() };
	ObjectTools::ForceReplaceReferences(nullptr, ObjectsToReplace);

	TestNull(TEXT("Nested table root after the root references are removed"), NestedChooser->RootChooser.Get());
	TestEqual(TEXT("Nested mapping after the root references are removed"), GetNumMappedRows(*NestedChooser, *TestChooser.Database), 4);

	return true;
}

// the whole editor delete of the root asset, which must also actually destroy the tree
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchChooserColumnSurvivesRootForceDeleteTest, "Animation.PoseSearch.ChooserColumn.Mapping.SurvivesRootForceDelete", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchChooserColumnSurvivesRootForceDeleteTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	// an asset in a package of its own, which the delete can unload
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/PoseSearchChooserColumnForceDelete_%s"), *FGuid::NewGuid().ToString()));
	FPoseSearchColumnTestChooser TestChooser(2, Package, RF_Public | RF_Standalone | RF_Transactional);
	const TWeakObjectPtr<UChooserTable> WeakRootChooser = TestChooser.RootChooser.Get();
	const TWeakObjectPtr<UChooserTable> WeakNestedChooser = TestChooser.AddNestedChooser(2);
	const TWeakObjectPtr<UPoseSearchDatabase> WeakDatabase = TestChooser.Database.Get();
	TestChooser.RootChooser->PostEditChange();
	TestEqual(TEXT("Nested mapping before the delete"), GetNumMappedRows(*WeakNestedChooser.Get(), *WeakDatabase.Get()), 4);
	TestChooser.ReleaseStrongReferences();

	TArray<UObject*> ObjectsToDelete = { WeakRootChooser.Get() };
	TestEqual(TEXT("Deleted assets"), ObjectTools::ForceDeleteObjects(ObjectsToDelete, false), 1);
	TestFalse(TEXT("Root chooser after the delete"), WeakRootChooser.IsValid());
	TestFalse(TEXT("Nested chooser after the delete"), WeakNestedChooser.IsValid());
	TestFalse(TEXT("Database after the delete"), WeakDatabase.IsValid());

	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
