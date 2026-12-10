// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BoolColumn.h"
#include "Chooser.h"
#include "ChooserTableEditing.h"
#include "ChooserTableEditorLibrary.h"
#include "Editor.h"
#include "IChooserColumn.h"
#include "Misc/AutomationTest.h"
#include "OutputFloatColumn.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditorLibraryTest, "Chooser.Editing.EditorLibrary", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditorLibraryTest::RunTest(const FString& Parameters)
{
	using FLib = UChooserTableEditorLibrary;

	UChooserTable* Chooser = NewObject<UChooserTable>(GetTransientPackage(), NAME_None, RF_Transactional);

	// Type discovery
	TestTrue(TEXT("Column types include BoolColumn"), FLib::GetAvailableColumnTypes().Contains(TEXT("/Script/Chooser.BoolColumn")));
	TestTrue(TEXT("Result types include AssetChooser"), FLib::GetAvailableResultTypes().Contains(TEXT("/Script/Chooser.AssetChooser")));
	TestTrue(TEXT("Parameter types include ContextObjectTypeClass"), FLib::GetAvailableParameterTypes().Contains(TEXT("/Script/Chooser.ContextObjectTypeClass")));

	// Signature
	TestTrue(TEXT("SetResultClass"), FLib::SetResultClass(Chooser, UObject::StaticClass()));
	TestEqual(TEXT("GetResultClass"), FLib::GetResultClass(Chooser), UObject::StaticClass());
	TestEqual(TEXT("GetResultType"), FLib::GetResultType(Chooser), FString(TEXT("ObjectResult")));
	TestEqual(TEXT("AddParameter"), FLib::AddParameter(Chooser, TEXT("ContextObjectTypeClass")), 0);
	TestTrue(TEXT("SetParameterProperty"), FLib::SetParameterProperty(Chooser, 0, TEXT("Class"), TEXT("/Script/Engine.Actor")));
	TestTrue(TEXT("GetParameterProperty"), FLib::GetParameterProperty(Chooser, 0, TEXT("Class")).Contains(TEXT("Actor")));
	TestEqual(TEXT("GetNumParameters"), FLib::GetNumParameters(Chooser), 1);

	// Columns, by path, short name and C++ name.  Filter columns go before output columns.
	TestEqual(TEXT("AddColumn Bool"), FLib::AddColumn(Chooser, TEXT("BoolColumn")), 0);
	TestEqual(TEXT("AddColumn OutputFloat"), FLib::AddColumn(Chooser, TEXT("/Script/Chooser.OutputFloatColumn")), 1);
	TestEqual(TEXT("AddColumn second Bool"), FLib::AddColumn(Chooser, TEXT("FBoolColumn")), 1);
	TestEqual(TEXT("Output column moved after filters"), FLib::GetColumnType(Chooser, 2), FString(TEXT("/Script/Chooser.OutputFloatColumn")));
	TestTrue(TEXT("DeleteColumn"), FLib::DeleteColumn(Chooser, 1));
	TestEqual(TEXT("GetNumColumns"), FLib::GetNumColumns(Chooser), 2);

	AddExpectedMessagePlain(TEXT("Could not find type"), ELogVerbosity::Warning);
	TestEqual(TEXT("AddColumn with invalid type fails"), FLib::AddColumn(Chooser, TEXT("NotARealColumnType")), static_cast<int32>(INDEX_NONE));

	// Rows
	for (int32 Index = 0; Index < 3; Index++)
	{
		TestEqual(TEXT("AddRow"), FLib::AddRow(Chooser, TEXT("AssetChooser")), Index);
	}
	TestEqual(TEXT("GetNumRows"), FLib::GetNumRows(Chooser), 3);
	TestEqual(TEXT("Bool column row count"), Chooser->ColumnsStructs[0].Get<FBoolColumn>().RowValuesWithAny.Num(), 3);
	TestEqual(TEXT("Output column row count"), Chooser->ColumnsStructs[1].Get<FOutputFloatColumn>().RowValues.Num(), 3);
	TestEqual(TEXT("DisabledRows count"), Chooser->DisabledRows.Num(), 3);

	TestTrue(TEXT("SetRowResultProperty"), FLib::SetRowResultProperty(Chooser, 0, TEXT("Asset"), TEXT("/Script/Engine.Actor")));
	TestTrue(TEXT("GetRowResultProperty"), FLib::GetRowResultProperty(Chooser, 0, TEXT("Asset")).Contains(TEXT("Actor")));

	// Cells
	TestTrue(TEXT("SetCellValue bool"), FLib::SetCellValue(Chooser, 0, 1, TEXT("MatchTrue")));
	TestEqual(TEXT("GetCellValue bool"), FLib::GetCellValue(Chooser, 0, 1), FString(TEXT("MatchTrue")));
	TestEqual(TEXT("GetCellValueType bool"), FLib::GetCellValueType(Chooser, 0, 1), FString(TEXT("EBoolColumnCellValue")));
	TestTrue(TEXT("SetCellValue float"), FLib::SetCellValue(Chooser, 1, 2, TEXT("2.5")));
	TestEqual(TEXT("GetCellValue float"), FCString::Atod(*FLib::GetCellValue(Chooser, 1, 2)), 2.5);

	AddExpectedMessagePlain(TEXT("Failed to parse"), ELogVerbosity::Warning);
	AddExpectedMessagePlain(TEXT("invalid value of 'NotAnEnumValue'"), ELogVerbosity::Warning);
	AddExpectedMessagePlain(TEXT("string representation provided was not accepted"), ELogVerbosity::Warning);
	TestFalse(TEXT("SetCellValue with invalid value fails"), FLib::SetCellValue(Chooser, 0, 2, TEXT("NotAnEnumValue")));

	// Fallback
	TestTrue(TEXT("SetFallbackResultType"), FLib::SetFallbackResultType(Chooser, TEXT("AssetChooser")));
	TestTrue(TEXT("HasFallback"), FLib::HasFallback(Chooser));
	TestTrue(TEXT("SetFallbackCellValue"), FLib::SetFallbackCellValue(Chooser, 1, TEXT("7.0")));
	TestEqual(TEXT("GetFallbackCellValue"), FCString::Atod(*FLib::GetFallbackCellValue(Chooser, 1)), 7.0);

	AddExpectedMessagePlain(TEXT("has no fallback value"), ELogVerbosity::Warning);
	TestFalse(TEXT("Filter columns have no fallback cell"), FLib::SetFallbackCellValue(Chooser, 0, TEXT("MatchTrue")));

	// Input binding
	TestTrue(TEXT("SetColumnInputBinding"), FLib::SetColumnInputBinding(Chooser, 0, 0, { FName("bHidden") }));
	int32 BoundParameter = INDEX_NONE;
	TArray<FName> BoundChain;
	TestTrue(TEXT("GetColumnInputBinding"), FLib::GetColumnInputBinding(Chooser, 0, BoundParameter, BoundChain));
	TestEqual(TEXT("Bound parameter"), BoundParameter, 0);
	TestTrue(TEXT("Bound chain"), BoundChain.Num() == 1 && BoundChain[0] == FName("bHidden"));

	// Column properties
	TestTrue(TEXT("SetColumnProperty"), FLib::SetColumnProperty(Chooser, 0, TEXT("DefaultRowValue"), TEXT("MatchFalse")));
	TestEqual(TEXT("GetColumnProperty"), FLib::GetColumnProperty(Chooser, 0, TEXT("DefaultRowValue")), FString(TEXT("MatchFalse")));

	// Move / duplicate / disable / delete rows
	TestTrue(TEXT("MoveRow"), FLib::MoveRow(Chooser, 1, 0));
	TestEqual(TEXT("Moved cell"), FLib::GetCellValue(Chooser, 0, 0), FString(TEXT("MatchTrue")));
	TestEqual(TEXT("DuplicateRows"), FLib::DuplicateRows(Chooser, { 0 }), 1);
	TestEqual(TEXT("Duplicated cell"), FLib::GetCellValue(Chooser, 0, 1), FString(TEXT("MatchTrue")));
	TestEqual(TEXT("Rows after duplicate"), FLib::GetNumRows(Chooser), 4);
	TestTrue(TEXT("SetRowDisabled"), FLib::SetRowDisabled(Chooser, 0, true));
	TestTrue(TEXT("IsRowDisabled"), FLib::IsRowDisabled(Chooser, 0));
	TestTrue(TEXT("DeleteRows"), FLib::DeleteRows(Chooser, { 0, 1 }));
	TestEqual(TEXT("Rows after delete"), FLib::GetNumRows(Chooser), 2);
	TestEqual(TEXT("Bool column row count after delete"), Chooser->ColumnsStructs[0].Get<FBoolColumn>().RowValuesWithAny.Num(), 2);

	TestTrue(TEXT("RemoveFallback"), FLib::RemoveFallback(Chooser));
	TestFalse(TEXT("HasFallback after remove"), FLib::HasFallback(Chooser));

	// Nested choosers
	UChooserTable* Nested = FLib::CreateNestedChooser(Chooser, INDEX_NONE, FName("Nested"));
	TestNotNull(TEXT("CreateNestedChooser"), Nested);
	if (Nested)
	{
		TestEqual(TEXT("Nested root"), FLib::GetRootChooser(Nested), Chooser);
		TestEqual(TEXT("Nested row added"), FLib::GetNumRows(Chooser), 3);
		TestEqual(TEXT("AddRow in nested"), FLib::AddRow(Nested, TEXT("AssetChooser")), 0);
		TestEqual(TEXT("Duplicate nested row"), FLib::DuplicateRows(Chooser, { 2 }), 3);
		TestEqual(TEXT("Nested choosers after duplicate"), FLib::GetNestedChoosers(Chooser).Num(), 2);
		TestTrue(TEXT("DeleteNestedObject"), FLib::DeleteNestedObject(Chooser, Nested));
		TestEqual(TEXT("Nested choosers after delete"), FLib::GetNestedChoosers(Chooser).Num(), 1);
	}

	const int32 RowsBeforeInvalidName = FLib::GetNumRows(Chooser);
	const int32 NestedBeforeInvalidName = FLib::GetNestedChoosers(Chooser).Num();
	AddExpectedMessagePlain(TEXT("is not a valid name"), ELogVerbosity::Warning);
	TestNull(TEXT("CreateNestedChooser with an invalid name fails"), FLib::CreateNestedChooser(Chooser, INDEX_NONE, FName("Bad Name.1")));
	TestEqual(TEXT("No row added for an invalid name"), FLib::GetNumRows(Chooser), RowsBeforeInvalidName);
	TestEqual(TEXT("No nested chooser added for an invalid name"), FLib::GetNestedChoosers(Chooser).Num(), NestedBeforeInvalidName);

	return true;
}

// The editor moves rows by drag and drop by deleting them and pasting a clipboard copy, which relies on the paste reusing
// the original nested choosers by name.  The scripting library's copies always deep copy nested choosers.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingPasteTest, "Chooser.Editing.PasteNestedChoosers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingPasteTest::RunTest(const FString& Parameters)
{
	using FLib = UChooserTableEditorLibrary;
	using namespace UE::ChooserEditor;

	UChooserTable* Chooser = NewObject<UChooserTable>(GetTransientPackage(), NAME_None, RF_Transactional);
	FLib::SetResultClass(Chooser, UObject::StaticClass());
	UChooserTable* Inner = FLib::CreateNestedChooser(Chooser, INDEX_NONE, FName("Inner"));
	FLib::AddRow(Chooser, TEXT("AssetChooser"));
	if (!TestNotNull(TEXT("CreateNestedChooser"), Inner))
	{
		return false;
	}

	auto GetNestedChooser = [Chooser](int32 RowIndex) -> UChooserTable*
	{
		const FNestedChooser* NestedChooser = Chooser->ResultsStructs[RowIndex].GetPtr<FNestedChooser>();
		return NestedChooser ? NestedChooser->Chooser.Get() : nullptr;
	};

	// move row 0 to the end, the way the editor does
	UChooserTable* Clipboard = TableEditing::CopyRowsToClipboard(Chooser, { 0 });
	TableEditing::DeleteRows(Chooser, { 0 });
	const TableEditing::FPasteResult MoveResult = TableEditing::Paste(Chooser, Clipboard, Chooser->ResultsStructs.Num(), 0, true);
	TestEqual(TEXT("Moved row"), MoveResult.FirstRow, 1);
	TestEqual(TEXT("Moved row refers to the original nested chooser"), GetNestedChooser(1), Inner);
	TestEqual(TEXT("No nested chooser copies after a move"), FLib::GetNestedChoosers(Chooser).Num(), 1);

	// a library style paste deep copies, keeping the name if it's free
	const TableEditing::FPasteResult CopyResult = TableEditing::Paste(Chooser, Clipboard, 0, 0, false);
	TestEqual(TEXT("Copied row"), CopyResult.FirstRow, 0);
	UChooserTable* Copy = GetNestedChooser(0);
	TestTrue(TEXT("Copied row refers to a new nested chooser"), Copy != nullptr && Copy != Inner);
	TestEqual(TEXT("Nested chooser copied"), FLib::GetNestedChoosers(Chooser).Num(), 2);
	TestTrue(TEXT("Copy is registered with the root"), Copy != nullptr && Copy->GetRootChooser() == Chooser);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsTest, "Chooser.Editing.Groups", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsTest::RunTest(const FString& Parameters)
{
	using FLib = UChooserTableEditorLibrary;

	UChooserTable* Chooser = NewObject<UChooserTable>(GetTransientPackage(), NAME_None, RF_Transactional);
	FLib::SetResultClass(Chooser, UObject::StaticClass());
	for (int32 Index = 0; Index < 6; Index++)
	{
		FLib::AddRow(Chooser, TEXT("AssetChooser"));
	}

	// Groups stay sorted by row index, and a group added at an existing group's row goes after it.
	TestEqual(TEXT("AddGroup B"), FLib::AddGroup(Chooser, 4, TEXT("B")), 0);
	TestEqual(TEXT("AddGroup A before B"), FLib::AddGroup(Chooser, 2, TEXT("A")), 0);
	TestEqual(TEXT("AddGroup at B's row"), FLib::AddGroup(Chooser, 4, TEXT("Empty")), 2);
	TestEqual(TEXT("B is empty, since the new group takes its rows"), FLib::GetGroupRows(Chooser, 1).Num(), 0);
	TestTrue(TEXT("DeleteGroup"), FLib::DeleteGroup(Chooser, 1));
	TestEqual(TEXT("GetNumGroups"), FLib::GetNumGroups(Chooser), 2);
	TestEqual(TEXT("Deleted the right group"), FLib::GetGroupName(Chooser, 1), FString(TEXT("Empty")));
	TestTrue(TEXT("SetGroupName"), FLib::SetGroupName(Chooser, 1, TEXT("B")));
	TestEqual(TEXT("GetGroupName"), FLib::GetGroupName(Chooser, 1), FString(TEXT("B")));

	AddExpectedMessagePlain(TEXT("Row index 7 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("AddGroup with invalid row fails"), FLib::AddGroup(Chooser, 7, TEXT("Invalid")), static_cast<int32>(INDEX_NONE));
	AddExpectedMessagePlain(TEXT("Group index 5 out of range"), ELogVerbosity::Warning);
	TestFalse(TEXT("SetGroupName with invalid group fails"), FLib::SetGroupName(Chooser, 5, TEXT("Invalid")));
	TestEqual(TEXT("Failed calls change nothing"), FLib::GetNumGroups(Chooser), 2);

	TestEqual(TEXT("Group A rows"), FLib::GetGroupRows(Chooser, 0), TArray<int32>({ 2, 3 }));
	TestEqual(TEXT("Group B rows"), FLib::GetGroupRows(Chooser, 1), TArray<int32>({ 4, 5 }));
	TestEqual(TEXT("Row before the first group"), FLib::GetRowGroup(Chooser, 1), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Row in group A"), FLib::GetRowGroup(Chooser, 3), 0);

	// Row edits keep groups attached to their rows.
	FLib::InsertRow(Chooser, 4, TEXT("AssetChooser"));
	TestEqual(TEXT("Row inserted at a group's first row joins that group"), FLib::GetGroupRows(Chooser, 1), TArray<int32>({ 4, 5, 6 }));
	FLib::InsertRow(Chooser, 3, TEXT("AssetChooser"));
	TestEqual(TEXT("Insert in group A, A rows"), FLib::GetGroupRows(Chooser, 0), TArray<int32>({ 2, 3, 4 }));
	TestEqual(TEXT("Insert in group A, B rows"), FLib::GetGroupRows(Chooser, 1), TArray<int32>({ 5, 6, 7 }));
	FLib::DuplicateRows(Chooser, { 4 });
	TestEqual(TEXT("Duplicate of a group's last row stays in the group"), FLib::GetGroupRows(Chooser, 0), TArray<int32>({ 2, 3, 4, 5 }));
	TestEqual(TEXT("Duplicate, B row index"), FLib::GetGroupRowIndex(Chooser, 1), 6);
	FLib::DeleteRows(Chooser, { 1, 2 });
	TestEqual(TEXT("Delete spanning a group start, A row index"), FLib::GetGroupRowIndex(Chooser, 0), 1);
	TestEqual(TEXT("Delete spanning a group start, B row index"), FLib::GetGroupRowIndex(Chooser, 1), 4);
	TestEqual(TEXT("MoveRows"), FLib::MoveRows(Chooser, { 0 }, 5), 4);
	TestEqual(TEXT("Move, A row index"), FLib::GetGroupRowIndex(Chooser, 0), 0);
	TestEqual(TEXT("Move, B row index"), FLib::GetGroupRowIndex(Chooser, 1), 3);
	TestEqual(TEXT("Moved row is in group B"), FLib::GetRowGroup(Chooser, 4), 1);

	TestTrue(TEXT("Groups start expanded"), FLib::IsGroupExpanded(Chooser, 0));
	TestTrue(TEXT("SetGroupExpanded"), FLib::SetGroupExpanded(Chooser, 0, false));
	TestFalse(TEXT("IsGroupExpanded after collapse"), FLib::IsGroupExpanded(Chooser, 0));

	// Moving a group's start keeps groups sorted and keeps its expansion state.
	TestEqual(TEXT("SetGroupRowIndex re-sorts"), FLib::SetGroupRowIndex(Chooser, 0, 5), 1);
	TestEqual(TEXT("First group after re-sort"), FLib::GetGroupName(Chooser, 0), FString(TEXT("B")));
	TestEqual(TEXT("Second group after re-sort"), FLib::GetGroupName(Chooser, 1), FString(TEXT("A")));
	TestFalse(TEXT("Moved group is still collapsed"), FLib::IsGroupExpanded(Chooser, 1));

	FLib::SetRowDisabled(Chooser, 0, true);
	FLib::RemoveDisabledData(Chooser);
	TestEqual(TEXT("RemoveDisabledData, B row index"), FLib::GetGroupRowIndex(Chooser, 0), 2);
	TestEqual(TEXT("RemoveDisabledData, A row index"), FLib::GetGroupRowIndex(Chooser, 1), 4);

	// Add rows to the end of a group, including an empty group that shares its row index with the next group.
	TestEqual(TEXT("AddRowToGroup"), FLib::AddRowToGroup(Chooser, 0, TEXT("AssetChooser")), 4);
	TestEqual(TEXT("AddRowToGroup, B rows"), FLib::GetGroupRows(Chooser, 0), TArray<int32>({ 2, 3, 4 }));
	TestEqual(TEXT("AddRowToGroup, A row index"), FLib::GetGroupRowIndex(Chooser, 1), 5);
	TestEqual(TEXT("AddGroup C at A's row, leaving A empty"), FLib::AddGroup(Chooser, 5, TEXT("C")), 2);
	TestEqual(TEXT("AddRowToGroup on an empty group"), FLib::AddRowToGroup(Chooser, 1, TEXT("AssetChooser")), 5);
	TestEqual(TEXT("Next group moved past the new row"), FLib::GetGroupRowIndex(Chooser, 2), 6);
	TestEqual(TEXT("AddRowToGroup appends after the group's rows"), FLib::AddRowToGroup(Chooser, 1, TEXT("AssetChooser")), 6);
	TestEqual(TEXT("AddRowToGroup, A rows"), FLib::GetGroupRows(Chooser, 1), TArray<int32>({ 5, 6 }));

	// Paste (and so drag and drop) onto an empty group that shares its row index with the next group.
	TestEqual(TEXT("AddGroup D at C's row, leaving C empty"), FLib::AddGroup(Chooser, 7, TEXT("D")), 3);
	UChooserTable* Clipboard = UE::ChooserEditor::TableEditing::CopyRowsToClipboard(Chooser, { 0 });
	UE::ChooserEditor::TableEditing::Paste(Chooser, Clipboard, 7, 0, false, false, 2);
	TestEqual(TEXT("Rows pasted into an empty group join it"), FLib::GetGroupRows(Chooser, 2), TArray<int32>({ 7 }));
	TestEqual(TEXT("Next group moved past the pasted rows"), FLib::GetGroupRowIndex(Chooser, 3), 8);

	return true;
}

namespace UE::ChooserEditor::GroupTests
{
	using FLib = UChooserTableEditorLibrary;

	// Makes a chooser with NumRows rows, and an output column whose cell in each row holds that row's original index.
	// The output column moves with its rows, so GetRowOrder can show where each row went.
	UChooserTable* MakeChooser(int32 NumRows)
	{
		UChooserTable* Chooser = NewObject<UChooserTable>(GetTransientPackage(), NAME_None, RF_Transactional);
		FLib::SetResultClass(Chooser, UObject::StaticClass());
		FLib::AddColumn(Chooser, TEXT("OutputFloatColumn"));
		for (int32 RowIndex = 0; RowIndex < NumRows; RowIndex++)
		{
			FLib::AddRow(Chooser, TEXT("AssetChooser"));
			FLib::SetCellValue(Chooser, 0, RowIndex, FString::FromInt(RowIndex));
		}
		return Chooser;
	}

	// Add groups starting at each row in GroupStarts, named G0, G1 and so on.
	void AddGroups(UChooserTable* Chooser, TConstArrayView<int32> GroupStarts)
	{
		for (int32 GroupIndex = 0; GroupIndex < GroupStarts.Num(); GroupIndex++)
		{
			FLib::AddGroup(Chooser, GroupStarts[GroupIndex], FString::Printf(TEXT("G%d"), GroupIndex));
		}
	}

	// Returns the original index of the row now at each position.
	TArray<int32> GetRowOrder(UChooserTable* Chooser)
	{
		TArray<int32> Order;
		for (int32 RowIndex = 0; RowIndex < FLib::GetNumRows(Chooser); RowIndex++)
		{
			Order.Add(FMath::RoundToInt32(FCString::Atod(*FLib::GetCellValue(Chooser, 0, RowIndex))));
		}
		return Order;
	}

	// Returns the first row of each group.
	TArray<int32> GetGroupStarts(UChooserTable* Chooser)
	{
		TArray<int32> Starts;
		for (int32 GroupIndex = 0; GroupIndex < FLib::GetNumGroups(Chooser); GroupIndex++)
		{
			Starts.Add(FLib::GetGroupRowIndex(Chooser, GroupIndex));
		}
		return Starts;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsMoveUpDownTest, "Chooser.Editing.GroupsMoveUpDown", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsMoveUpDownTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor;
	using namespace UE::ChooserEditor::GroupTests;

	{
		// Rows 2 and 4 cross G1's header and G2's header, and both leave for G0.
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 0, 2, 3 });
		TestEqual(TEXT("Up across two headers, first moved row"), TableEditing::MoveRowsUp(Chooser, { 2, 4 }), 2);
		TestEqual(TEXT("Up across two headers, row order"), GetRowOrder(Chooser), TArray<int32>({ 0, 1, 2, 4, 3, 5 }));
		TestEqual(TEXT("Up across two headers, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 0, 4, 4 }));
	}
	{
		// The mirror case: rows 1 and 4 cross G1's header and G2's header, and both join G2.
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 0, 4, 5 });
		TestEqual(TEXT("Down across two headers, first moved row"), TableEditing::MoveRowsDown(Chooser, { 1, 4 }), 3);
		TestEqual(TEXT("Down across two headers, row order"), GetRowOrder(Chooser), TArray<int32>({ 0, 2, 3, 1, 4, 5 }));
		TestEqual(TEXT("Down across two headers, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 0, 3, 3 }));
	}
	{
		// A contiguous selection that spans the next header moves all of its rows out of their groups.
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 2, 3 });
		TestEqual(TEXT("Up spanning a header, first moved row"), TableEditing::MoveRowsUp(Chooser, { 2, 3 }), 2);
		TestEqual(TEXT("Up spanning a header, row order"), GetRowOrder(Chooser), TArray<int32>({ 0, 1, 2, 3, 4, 5 }));
		TestEqual(TEXT("Up spanning a header, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 4, 4 }));
	}
	{
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 2, 3, 5 });
		TestEqual(TEXT("Down spanning two headers, first moved row"), TableEditing::MoveRowsDown(Chooser, { 1, 2, 3, 4 }), 1);
		TestEqual(TEXT("Down spanning two headers, row order"), GetRowOrder(Chooser), TArray<int32>({ 0, 1, 2, 3, 4, 5 }));
		TestEqual(TEXT("Down spanning two headers, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 1, 1, 1 }));
	}
	{
		UChooserTable* Chooser = MakeChooser(5);
		AddGroups(Chooser, { 2 });
		TestEqual(TEXT("Up out of a group, first moved row"), TableEditing::MoveRowsUp(Chooser, { 2 }), 2);
		TestEqual(TEXT("Up out of a group, the header moves instead of the row"), GetGroupStarts(Chooser), TArray<int32>({ 3 }));
		TestEqual(TEXT("Up inside a group, first moved row"), TableEditing::MoveRowsUp(Chooser, { 4 }), 3);
		TestEqual(TEXT("Up inside a group, row order"), GetRowOrder(Chooser), TArray<int32>({ 0, 1, 2, 4, 3 }));
		TestEqual(TEXT("Up inside a group, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 3 }));
	}
	{
		// With an empty group G0 sharing row 2 with G1, moving row 2 up leaves G1 for G0.
		UChooserTable* Chooser = MakeChooser(5);
		AddGroups(Chooser, { 2, 2 });
		TableEditing::MoveRowsUp(Chooser, { 2 });
		TestEqual(TEXT("Up past one of two headers at a row"), GetGroupStarts(Chooser), TArray<int32>({ 2, 3 }));
	}
	{
		UChooserTable* Chooser = MakeChooser(4);
		AddGroups(Chooser, { 4 });
		TestEqual(TEXT("Down into an empty group at the end, first moved row"), TableEditing::MoveRowsDown(Chooser, { 3 }), 3);
		TestEqual(TEXT("Down into an empty group at the end, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 3 }));
	}
	{
		// Moving the row before a group's row 2 down keeps it out of the group.
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 3 });
		TestEqual(TEXT("Down with no header below, first moved row"), TableEditing::MoveRowsDown(Chooser, { 1 }), 2);
		TestEqual(TEXT("Down with no header below, row order"), GetRowOrder(Chooser), TArray<int32>({ 0, 2, 1, 3, 4, 5 }));
		TestEqual(TEXT("Down with no header below, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 3 }));
	}
	{
		UChooserTable* Chooser = MakeChooser(3);
		TestFalse(TEXT("CanMoveRowsUp on row 0 with no groups"), TableEditing::CanMoveRowsUp(Chooser, { 0 }));
		TestFalse(TEXT("CanMoveRowsDown on the last row with no groups"), TableEditing::CanMoveRowsDown(Chooser, { 2 }));
		TestFalse(TEXT("CanMoveRowsUp with no rows"), TableEditing::CanMoveRowsUp(Chooser, {}));
		TestFalse(TEXT("CanMoveRowsDown with no rows"), TableEditing::CanMoveRowsDown(Chooser, {}));
		TestFalse(TEXT("CanMoveRowsUp ignores the fallback row"), TableEditing::CanMoveRowsUp(Chooser, { ChooserColumn_SpecialIndex_Fallback }));
		TestEqual(TEXT("MoveRowsUp does nothing when it can't move"), TableEditing::MoveRowsUp(Chooser, { 0 }), static_cast<int32>(INDEX_NONE));
		AddGroups(Chooser, { 0, 3 });
		TestTrue(TEXT("CanMoveRowsUp on row 0 when a group starts at row 0"), TableEditing::CanMoveRowsUp(Chooser, { 0 }));
		TestTrue(TEXT("CanMoveRowsDown on the last row with an empty group at the end"), TableEditing::CanMoveRowsDown(Chooser, { 2 }));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsPasteTest, "Chooser.Editing.GroupsPaste", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsPasteTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor;
	using namespace UE::ChooserEditor::GroupTests;

	UChooserTable* Chooser = MakeChooser(6);
	AddGroups(Chooser, { 2, 4 });
	UChooserTable* Clipboard = TableEditing::CopyRowsToClipboard(Chooser, { 0 });

	// Rows pasted at a group's first row join the previous group with bJoinPreviousGroup, as the editor's Duplicate and drop-below do.
	TableEditing::Paste(Chooser, Clipboard, 4, 0, false, true);
	TestEqual(TEXT("bJoinPreviousGroup, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 2, 5 }));
	TestEqual(TEXT("bJoinPreviousGroup, pasted row's group"), FLib::GetRowGroup(Chooser, 4), 0);

	TableEditing::Paste(Chooser, Clipboard, 5, 0, false, false);
	TestEqual(TEXT("No bJoinPreviousGroup, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 2, 5 }));
	TestEqual(TEXT("No bJoinPreviousGroup, pasted row's group"), FLib::GetRowGroup(Chooser, 5), 1);

	// A TargetGroupIndex inside a non-empty group inserts where given, and later groups shift.
	TableEditing::Paste(Chooser, Clipboard, 3, 0, false, false, 0);
	TestEqual(TEXT("TargetGroupIndex, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 2, 6 }));
	TestEqual(TEXT("TargetGroupIndex, pasted row's group"), FLib::GetRowGroup(Chooser, 3), 0);

	// Pasting with a group selected inserts at the end of that group, which is also the next group's first row.
	TableEditing::Paste(Chooser, Clipboard, 6, 0, false, false, 0);
	TestEqual(TEXT("Paste at the end of a group, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 2, 7 }));
	TestEqual(TEXT("Paste at the end of a group, pasted row's group"), FLib::GetRowGroup(Chooser, 6), 0);

	// The library's CopyRows pastes with the defaults, so a row copied to a group's first row joins that group.
	UChooserTable* Target = MakeChooser(4);
	AddGroups(Target, { 2 });
	TestEqual(TEXT("CopyRows into a grouped chooser"), FLib::CopyRows(Chooser, { 0 }, Target, 2), 2);
	TestEqual(TEXT("CopyRows, group starts"), GetGroupStarts(Target), TArray<int32>({ 2 }));
	TestEqual(TEXT("CopyRows, copied row's group"), FLib::GetRowGroup(Target, 2), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsCopyPasteTest, "Chooser.Editing.GroupsCopyPaste", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsCopyPasteTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor;
	using namespace UE::ChooserEditor::GroupTests;

	UChooserTable* Source = MakeChooser(6);
	AddGroups(Source, { 2, 4 });

	// Copied groups start at the first copied row at or after their first row.
	UChooserTable* RowsAndGroup = TableEditing::CopyRowsToClipboard(Source, { 2, 3, 4 }, { 1 });
	TestEqual(TEXT("Copied group count"), RowsAndGroup->Groups.Num(), 1);
	TestEqual(TEXT("Copied group name"), RowsAndGroup->Groups[0].GroupName, FString(TEXT("G1")));
	TestEqual(TEXT("Copied group start is remapped"), RowsAndGroup->Groups[0].RowIndex, 2);

	UChooserTable* SparseRows = TableEditing::CopyRowsToClipboard(Source, { 3, 5 }, { 0, 1 });
	TestEqual(TEXT("First copied group starts at the first copied row"), SparseRows->Groups[0].RowIndex, 0);
	TestEqual(TEXT("Second copied group starts at the first copied row in it"), SparseRows->Groups[1].RowIndex, 1);

	// Copying only groups copies their names, not their rows or the columns.
	UChooserTable* GroupsOnly = TableEditing::CopyRowsToClipboard(Source, {}, { 0 });
	TestEqual(TEXT("Groups only copy has no rows"), GroupsOnly->ResultsStructs.Num(), 0);
	TestEqual(TEXT("Groups only copy has no columns"), GroupsOnly->ColumnsStructs.Num(), 0);
	TestEqual(TEXT("Groups only copy has the group"), GroupsOnly->Groups.Num(), 1);

	{
		// Rows with groups paste exactly at the insert point, and the pasted group takes the rest of G0's rows.
		UChooserTable* Target = MakeChooser(4);
		AddGroups(Target, { 1 });
		const TableEditing::FPasteResult Result = TableEditing::Paste(Target, RowsAndGroup, 2, 0, false);
		TestEqual(TEXT("Rows with groups paste at the insert point"), Result.FirstRow, 2);
		TestEqual(TEXT("Pasted group index"), Result.FirstGroup, 1);
		TestEqual(TEXT("Rows and group paste, row order"), GetRowOrder(Target), TArray<int32>({ 0, 1, 2, 3, 4, 2, 3 }));
		TestEqual(TEXT("Rows and group paste, group starts"), GetGroupStarts(Target), TArray<int32>({ 1, 4 }));
		TestEqual(TEXT("Pasted group name"), FLib::GetGroupName(Target, 1), FString(TEXT("G1")));
	}
	{
		// A group pasted with a group selected goes after that group, as an empty group before the next one.
		UChooserTable* Target = MakeChooser(4);
		AddGroups(Target, { 1, 3 });
		TableEditing::Paste(Target, GroupsOnly, 3, 0, false, false, 0);
		TestEqual(TEXT("Groups only paste, group starts"), GetGroupStarts(Target), TArray<int32>({ 1, 3, 3 }));
		TestEqual(TEXT("Pasted group is empty"), FLib::GetGroupRows(Target, 1).Num(), 0);
		TestEqual(TEXT("The next group keeps its rows"), FLib::GetGroupRows(Target, 2), TArray<int32>({ 3 }));
		TestEqual(TEXT("Groups only paste adds no rows"), FLib::GetNumRows(Target), 4);
		TestEqual(TEXT("Groups only paste adds no columns"), FLib::GetNumColumns(Target), 1);
	}
	{
		// A group pasted among the rows before the first group starts at the insert point, and takes the rows up to the first group.
		UChooserTable* Target = MakeChooser(4);
		AddGroups(Target, { 2 });
		TableEditing::Paste(Target, GroupsOnly, 0, 0, false);
		TestEqual(TEXT("Groups only paste before the first group, group starts"), GetGroupStarts(Target), TArray<int32>({ 0, 2 }));
		TestEqual(TEXT("Pasted group takes the rows up to the next header"), FLib::GetGroupRows(Target, 0), TArray<int32>({ 0, 1 }));
		TestEqual(TEXT("The existing group keeps its rows"), FLib::GetGroupRows(Target, 1), TArray<int32>({ 2, 3 }));
	}
	{
		// Dragging only a header moves the header: the drag copies and deletes the group, and the drop pastes it above row 2.
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 0, 4 });
		UChooserTable* HeaderOnly = TableEditing::CopyRowsToClipboard(Chooser, {}, { 1 });
		TableEditing::DeleteGroup(Chooser, 1);
		TableEditing::Paste(Chooser, HeaderOnly, 2, 0, true);
		TestEqual(TEXT("Moved header, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 0, 2 }));
		TestEqual(TEXT("Moved header keeps its name"), FLib::GetGroupName(Chooser, 1), FString(TEXT("G1")));
		TestEqual(TEXT("Moving a header moves no rows"), GetRowOrder(Chooser), TArray<int32>({ 0, 1, 2, 3, 4, 5 }));
	}
	{
		// Dropping above the first header (no previous group, bJoinPreviousGroup) puts the rows before it, in no group.
		UChooserTable* Target = MakeChooser(4);
		AddGroups(Target, { 0 });
		UChooserTable* RowOnly = TableEditing::CopyRowsToClipboard(Source, { 5 });
		TableEditing::Paste(Target, RowOnly, 0, 0, false, true, INDEX_NONE);
		TestEqual(TEXT("Drop above the first header, group starts"), GetGroupStarts(Target), TArray<int32>({ 1 }));
		TestEqual(TEXT("Drop above the first header, the row is in no group"), FLib::GetRowGroup(Target, 0), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("Drop above the first header, row order"), GetRowOrder(Target), TArray<int32>({ 5, 0, 1, 2, 3 }));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsFallbackTest, "Chooser.Editing.GroupsFallback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsFallbackTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor;
	using namespace UE::ChooserEditor::GroupTests;

	UChooserTable* Chooser = MakeChooser(4);
	AddGroups(Chooser, { 1, 3 });

	FLib::SetFallbackResultType(Chooser, TEXT("AssetChooser"));
	TestTrue(TEXT("RemoveFallback"), FLib::RemoveFallback(Chooser));
	TestEqual(TEXT("Removing the fallback leaves groups alone"), GetGroupStarts(Chooser), TArray<int32>({ 1, 3 }));

	FLib::SetFallbackResultType(Chooser, TEXT("AssetChooser"));
	TableEditing::DeleteRows(Chooser, { ChooserColumn_SpecialIndex_Fallback, 2 });
	TestEqual(TEXT("Deleting the fallback and a row only shifts for the row"), GetGroupStarts(Chooser), TArray<int32>({ 1, 2 }));

	Chooser->ShiftGroupsForDeletedRows({ 0, 0 });
	TestEqual(TEXT("A row listed twice shifts groups once"), GetGroupStarts(Chooser), TArray<int32>({ 0, 1 }));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsBoundariesTest, "Chooser.Editing.GroupsBoundaries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsBoundariesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor::GroupTests;

	{
		// GetNumRows is a valid row index for a group, which makes an empty group at the end.
		UChooserTable* Chooser = MakeChooser(4);
		TestEqual(TEXT("AddGroup at GetNumRows"), FLib::AddGroup(Chooser, 4, TEXT("End")), 0);
		TestEqual(TEXT("Group at the end is empty"), FLib::GetGroupRows(Chooser, 0).Num(), 0);
		TestEqual(TEXT("AddRowToGroup on the end group"), FLib::AddRowToGroup(Chooser, 0, TEXT("AssetChooser")), 4);
		TestEqual(TEXT("End group rows"), FLib::GetGroupRows(Chooser, 0), TArray<int32>({ 4 }));
		TestEqual(TEXT("SetGroupRowIndex to GetNumRows"), FLib::SetGroupRowIndex(Chooser, 0, 5), 0);
		TestEqual(TEXT("Group row index at GetNumRows"), FLib::GetGroupRowIndex(Chooser, 0), 5);

		AddExpectedMessagePlain(TEXT("Row index -1 out of range"), ELogVerbosity::Warning);
		TestEqual(TEXT("AddGroup at -1 fails"), FLib::AddGroup(Chooser, -1, TEXT("Invalid")), static_cast<int32>(INDEX_NONE));
	}
	{
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 2, 4 });
		TestTrue(TEXT("DeleteGroup on a non-empty group"), FLib::DeleteGroup(Chooser, 1));
		TestEqual(TEXT("Its rows join the previous group"), FLib::GetGroupRows(Chooser, 0), TArray<int32>({ 2, 3, 4, 5 }));
		TestEqual(TEXT("DeleteGroup keeps the rows"), FLib::GetNumRows(Chooser), 6);
		TestTrue(TEXT("DeleteGroup on the first group"), FLib::DeleteGroup(Chooser, 0));
		TestEqual(TEXT("The first group's rows join no group"), FLib::GetRowGroup(Chooser, 2), static_cast<int32>(INDEX_NONE));
	}
	{
		UChooserTable* Chooser = MakeChooser(6);
		AddGroups(Chooser, { 2, 4 });
		TestEqual(TEXT("MoveRows backwards to a group's first row"), FLib::MoveRows(Chooser, { 5 }, 2), 2);
		TestEqual(TEXT("Moved row joins the group it lands at"), FLib::GetRowGroup(Chooser, 2), 0);
		TestEqual(TEXT("MoveRows backwards, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 2, 5 }));
		TestEqual(TEXT("MoveRows onto a group's first row"), FLib::MoveRows(Chooser, { 0 }, 5), 4);
		TestEqual(TEXT("MoveRows onto a group's first row, group starts"), GetGroupStarts(Chooser), TArray<int32>({ 1, 4 }));
		TestEqual(TEXT("Moved row joins the group whose first row it was inserted before"), FLib::GetRowGroup(Chooser, 4), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsInvalidArgumentsTest, "Chooser.Editing.GroupsInvalidArguments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsInvalidArgumentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor::GroupTests;

	UChooserTable* Chooser = MakeChooser(3);
	AddGroups(Chooser, { 1 });

	// Each call uses its own invalid index, so each expected warning matches exactly one call.
	AddExpectedMessagePlain(TEXT("Group index 11 out of range"), ELogVerbosity::Warning);
	TestFalse(TEXT("DeleteGroup with an invalid group"), FLib::DeleteGroup(Chooser, 11));
	AddExpectedMessagePlain(TEXT("Group index 12 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("GetGroupName with an invalid group"), FLib::GetGroupName(Chooser, 12), FString());
	AddExpectedMessagePlain(TEXT("Group index 13 out of range"), ELogVerbosity::Warning);
	TestFalse(TEXT("SetGroupName with an invalid group"), FLib::SetGroupName(Chooser, 13, TEXT("Invalid")));
	AddExpectedMessagePlain(TEXT("Group index 14 out of range"), ELogVerbosity::Warning);
	TestFalse(TEXT("IsGroupExpanded with an invalid group"), FLib::IsGroupExpanded(Chooser, 14));
	AddExpectedMessagePlain(TEXT("Group index 15 out of range"), ELogVerbosity::Warning);
	TestFalse(TEXT("SetGroupExpanded with an invalid group"), FLib::SetGroupExpanded(Chooser, 15, false));
	AddExpectedMessagePlain(TEXT("Group index 16 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("GetGroupRowIndex with an invalid group"), FLib::GetGroupRowIndex(Chooser, 16), static_cast<int32>(INDEX_NONE));
	AddExpectedMessagePlain(TEXT("Group index 17 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("SetGroupRowIndex with an invalid group"), FLib::SetGroupRowIndex(Chooser, 17, 0), static_cast<int32>(INDEX_NONE));
	AddExpectedMessagePlain(TEXT("Group index 18 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("AddRowToGroup with an invalid group"), FLib::AddRowToGroup(Chooser, 18, TEXT("AssetChooser")), static_cast<int32>(INDEX_NONE));
	AddExpectedMessagePlain(TEXT("Group index 19 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("GetGroupRows with an invalid group"), FLib::GetGroupRows(Chooser, 19).Num(), 0);

	AddExpectedMessagePlain(TEXT("Row index 97 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("SetGroupRowIndex with an invalid row"), FLib::SetGroupRowIndex(Chooser, 0, 97), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("SetGroupRowIndex with an invalid row doesn't move the group"), FLib::GetGroupRowIndex(Chooser, 0), 1);

	AddExpectedMessagePlain(TEXT("Could not find type 'NotAResultType'"), ELogVerbosity::Warning);
	TestEqual(TEXT("AddRowToGroup with an invalid type"), FLib::AddRowToGroup(Chooser, 0, TEXT("NotAResultType")), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("AddRowToGroup with an invalid type adds no row"), FLib::GetNumRows(Chooser), 3);

	AddExpectedMessagePlain(TEXT("Row index 98 out of range"), ELogVerbosity::Warning);
	TestEqual(TEXT("GetRowGroup with an invalid row"), FLib::GetRowGroup(Chooser, 98), static_cast<int32>(INDEX_NONE));

	AddExpectedMessagePlain(TEXT("Chooser is null"), ELogVerbosity::Warning);
	TestEqual(TEXT("GetNumGroups with no chooser"), FLib::GetNumGroups(nullptr), 0);

	TestEqual(TEXT("Failed calls change no groups"), GetGroupStarts(Chooser), TArray<int32>({ 1 }));
	TestEqual(TEXT("Failed calls change no group names"), FLib::GetGroupName(Chooser, 0), FString(TEXT("G0")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserTableEditingGroupsUndoTest, "Chooser.Editing.GroupsUndo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserTableEditingGroupsUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::ChooserEditor::GroupTests;

	if (!TestNotNull(TEXT("GEditor"), GEditor))
	{
		return false;
	}

	UChooserTable* Chooser = MakeChooser(4);

	FLib::AddGroup(Chooser, 1, TEXT("A"));
	TestTrue(TEXT("Undo AddGroup"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo AddGroup removes the group"), FLib::GetNumGroups(Chooser), 0);
	TestTrue(TEXT("Redo AddGroup"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo AddGroup restores the group"), GetGroupStarts(Chooser), TArray<int32>({ 1 }));

	// Undo restores the rows and the group shift together.
	FLib::InsertRow(Chooser, 0, TEXT("AssetChooser"));
	TestEqual(TEXT("InsertRow before a group shifts it"), GetGroupStarts(Chooser), TArray<int32>({ 2 }));
	TestTrue(TEXT("Undo InsertRow"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo InsertRow restores the rows"), FLib::GetNumRows(Chooser), 4);
	TestEqual(TEXT("Undo InsertRow restores the group"), GetGroupStarts(Chooser), TArray<int32>({ 1 }));

	FLib::AddGroup(Chooser, 3, TEXT("B"));
	TestEqual(TEXT("SetGroupRowIndex re-sorts"), FLib::SetGroupRowIndex(Chooser, 0, 4), 1);
	TestTrue(TEXT("Undo SetGroupRowIndex"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo SetGroupRowIndex restores the order"), FLib::GetGroupName(Chooser, 0), FString(TEXT("A")));
	TestEqual(TEXT("Undo SetGroupRowIndex restores the row index"), GetGroupStarts(Chooser), TArray<int32>({ 1, 3 }));

	return true;
}

#endif
