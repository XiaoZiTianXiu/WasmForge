// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserTableEditing.h"
#include "Algo/BinarySearch.h"
#include "BlueprintActionDatabase.h"
#include "Chooser.h"
#include "EdGraphSchema_K2.h"
#include "IPropertyAccessEditor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringOutputDevice.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Greater.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

namespace UE::ChooserEditor::TableEditing
{
	namespace Private
	{
		bool IsRandomizeColumn(const FInstancedStruct& ColumnData)
		{
			const FChooserColumnBase* Column = ColumnData.GetPtr<FChooserColumnBase>();
			return Column && Column->IsRandomizeColumn();
		}

		bool HasOutputs(const FInstancedStruct& ColumnData)
		{
			const FChooserColumnBase* Column = ColumnData.GetPtr<FChooserColumnBase>();
			return Column && Column->HasOutputs();
		}

		struct FPathSegment
		{
			FString Name;
			FString Index;
			bool bHasIndex = false;
		};

		bool ParsePath(const FString& Path, TArray<FPathSegment>& OutSegments, FString& OutError)
		{
			OutSegments.Reset();
			FPathSegment Current;
			bool bInBrackets = false;

			auto FinishSegment = [&OutSegments, &Current, &OutError, &Path]()
			{
				Current.Name.TrimStartAndEndInline();
				if (Current.Name.IsEmpty())
				{
					OutError = FString::Printf(TEXT("Invalid property path '%s': empty property name"), *Path);
					return false;
				}
				OutSegments.Add(MoveTemp(Current));
				Current = FPathSegment();
				return true;
			};

			for (int32 CharIndex = 0; CharIndex < Path.Len(); CharIndex++)
			{
				const TCHAR Char = Path[CharIndex];
				if (bInBrackets)
				{
					if (Char == TEXT(']'))
					{
						bInBrackets = false;
					}
					else
					{
						Current.Index.AppendChar(Char);
					}
				}
				else if (Char == TEXT('['))
				{
					if (Current.bHasIndex)
					{
						OutError = FString::Printf(TEXT("Invalid property path '%s': only one [Index] is supported per property"), *Path);
						return false;
					}
					Current.bHasIndex = true;
					bInBrackets = true;
				}
				else if (Char == TEXT('.'))
				{
					if (!FinishSegment())
					{
						return false;
					}
				}
				else if (Current.bHasIndex)
				{
					OutError = FString::Printf(TEXT("Invalid property path '%s': unexpected characters after ']'"), *Path);
					return false;
				}
				else
				{
					Current.Name.AppendChar(Char);
				}
			}

			if (bInBrackets)
			{
				OutError = FString::Printf(TEXT("Invalid property path '%s': missing ']'"), *Path);
				return false;
			}

			return FinishSegment();
		}

		FProperty* FindPropertyByPathName(const UStruct* Struct, const FString& Name)
		{
			const FName FoundName(*Name, FNAME_Find);
			if (FoundName != NAME_None)
			{
				if (FProperty* Property = Struct->FindPropertyByName(FoundName))
				{
					return Property;
				}
			}

			// user defined structs have mangled property names, so also check authored names
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				if (It->GetAuthoredName().Equals(Name, ESearchCase::IgnoreCase))
				{
					return *It;
				}
			}
			return nullptr;
		}

		FString GetPropertyNames(const UStruct* Struct)
		{
			TArray<FString> Names;
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				Names.Add(It->GetAuthoredName());
			}
			return FString::Join(Names, TEXT(", "));
		}

		// Resolves Path to a property, and a pointer to a single value of that property
		bool ResolvePath(const UStruct* Struct, void* Memory, const FString& Path, UObject* Owner, const FProperty*& OutProperty, void*& OutValue, FString& OutError)
		{
			TArray<FPathSegment> Segments;
			if (!ParsePath(Path, Segments, OutError))
			{
				return false;
			}

			const UStruct* CurrentStruct = Struct;
			void* CurrentMemory = Memory;
			OutProperty = nullptr;
			OutValue = nullptr;

			for (const FPathSegment& Segment : Segments)
			{
				if (OutProperty)
				{
					// step into the value resolved by the previous segment
					const FStructProperty* StructProperty = CastField<FStructProperty>(OutProperty);
					if (!StructProperty)
					{
						OutError = FString::Printf(TEXT("Invalid property path '%s': '%s' is not a struct"), *Path, *OutProperty->GetAuthoredName());
						return false;
					}

					if (StructProperty->Struct == FInstancedStruct::StaticStruct())
					{
						FInstancedStruct* InstancedStruct = static_cast<FInstancedStruct*>(OutValue);
						if (!InstancedStruct->IsValid())
						{
							OutError = FString::Printf(TEXT("Invalid property path '%s': instanced struct '%s' is empty"), *Path, *OutProperty->GetAuthoredName());
							return false;
						}
						CurrentStruct = InstancedStruct->GetScriptStruct();
						CurrentMemory = InstancedStruct->GetMutableMemory();
					}
					else
					{
						CurrentStruct = StructProperty->Struct;
						CurrentMemory = OutValue;
					}
				}

				const FProperty* Property = FindPropertyByPathName(CurrentStruct, Segment.Name);
				if (!Property)
				{
					OutError = FString::Printf(TEXT("Invalid property path '%s': %s has no property '%s'.  Available properties: %s"),
						*Path, *CurrentStruct->GetName(), *Segment.Name, *GetPropertyNames(CurrentStruct));
					return false;
				}

				void* Value = Property->ContainerPtrToValuePtr<void>(CurrentMemory);

				if (Segment.bHasIndex)
				{
					if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
					{
						FScriptArrayHelper Helper(ArrayProperty, Value);
						const int32 Index = Segment.Index.IsNumeric() ? FCString::Atoi(*Segment.Index) : INDEX_NONE;
						if (!Helper.IsValidIndex(Index))
						{
							OutError = FString::Printf(TEXT("Invalid property path '%s': index [%s] out of range for '%s' (Num=%d)"), *Path, *Segment.Index, *Segment.Name, Helper.Num());
							return false;
						}
						Value = Helper.GetRawPtr(Index);
						Property = ArrayProperty->Inner;
					}
					else if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
					{
						const FProperty* KeyProperty = MapProperty->KeyProp;
						void* Key = FMemory::Malloc(KeyProperty->GetSize(), KeyProperty->GetMinAlignment());
						ON_SCOPE_EXIT
						{
							KeyProperty->DestroyValue(Key);
							FMemory::Free(Key);
						};
						KeyProperty->InitializeValue(Key);
						FStringOutputDevice ImportErrors;
						const bool bKeyImported = KeyProperty->ImportText_Direct(*Segment.Index, Key, Owner, PPF_None, &ImportErrors) != nullptr;

						uint8* FoundValue = nullptr;
						if (bKeyImported)
						{
							FScriptMapHelper Helper(MapProperty, Value);
							FoundValue = Helper.FindValueFromHash(Key);
						}

						if (!FoundValue)
						{
							OutError = FString::Printf(TEXT("Invalid property path '%s': key [%s] not found in '%s'"), *Path, *Segment.Index, *Segment.Name);
							return false;
						}
						Value = FoundValue;
						Property = MapProperty->ValueProp;
					}
					else if (Property->ArrayDim > 1)
					{
						const int32 Index = Segment.Index.IsNumeric() ? FCString::Atoi(*Segment.Index) : INDEX_NONE;
						if (Index < 0 || Index >= Property->ArrayDim)
						{
							OutError = FString::Printf(TEXT("Invalid property path '%s': index [%s] out of range for '%s' (Num=%d)"), *Path, *Segment.Index, *Segment.Name, Property->ArrayDim);
							return false;
						}
						Value = Property->ContainerPtrToValuePtr<void>(CurrentMemory, Index);
					}
					else
					{
						OutError = FString::Printf(TEXT("Invalid property path '%s': '%s' is not an array or map"), *Path, *Segment.Name);
						return false;
					}
				}

				OutProperty = Property;
				OutValue = Value;
			}

			return true;
		}

		// Replace any nested choosers referenced by Results with copies in NewOuter
		void DuplicateNestedResults(TArrayView<FInstancedStruct> Results, UChooserTable* NewOuter, FDuplicatedChoosers& DuplicatedChoosers, bool bReuseExistingByName)
		{
			for (FInstancedStruct& Result : Results)
			{
				if (FNestedChooser* NestedChooser = Result.GetMutablePtr<FNestedChooser>())
				{
					if (NestedChooser->Chooser)
					{
						NestedChooser->Chooser = DuplicateNestedChooser(NestedChooser->Chooser, NewOuter, DuplicatedChoosers, bReuseExistingByName);
					}
				}
			}
		}

		// Snapshot the *resolved* signature from the root table onto the clipboard object, so that the
		// copied columns' ContextIndex values are interpreted exactly as they were at copy time - even if
		// the source table's Signature asset is later edited, or isn't available where this gets pasted.
		// Deliberately not copying the Signature reference itself: the clipboard must be self-contained.
		UChooserTable* MakeClipboard(const UChooserTable* Chooser)
		{
			UChooserTable* CopyData = NewObject<UChooserTable>(GetTransientPackage());
			const UChooserTable* RootChooser = Chooser->GetRootChooser();
			CopyData->OutputObjectType = RootChooser->GetOutputObjectType();
			CopyData->ResultType = RootChooser->GetResultType();
			CopyData->ContextData.Reset();
			CopyData->ContextData.Append(RootChooser->GetContextData());
			return CopyData;
		}

		// Returns the group that rows inserted at InsertIndex join, as ShiftGroupsForInsertedRows places them, or INDEX_NONE for no group.
		int32 FindGroupJoinedByInsert(const UChooserTable* Chooser, int32 InsertIndex, bool bJoinPreviousGroup, int32 TargetGroupIndex)
		{
			const TArray<FChooserRowGroup>& Groups = Chooser->Groups;
			if (Groups.IsValidIndex(TargetGroupIndex))
			{
				return TargetGroupIndex;
			}

			// Groups starting at InsertIndex stay put (and so take the rows) unless bJoinPreviousGroup pushes them past the rows.
			for (int32 GroupIndex = Groups.Num() - 1; GroupIndex >= 0; GroupIndex--)
			{
				const int32 GroupRowIndex = Groups[GroupIndex].RowIndex;
				if (GroupRowIndex < InsertIndex || (GroupRowIndex == InsertIndex && !bJoinPreviousGroup))
				{
					return GroupIndex;
				}
			}
			return INDEX_NONE;
		}

		// Columns are matched by type and input name when pasting
		FString GetColumnName(FChooserColumnBase& Column)
		{
			if (FChooserParameterBase* InputValue = Column.GetInputValue())
			{
				return InputValue->GetDebugName();
			}
			return FString();
		}

		int32 FindRandomizeColumn(const UChooserTable* Chooser)
		{
			// randomize columns are always last
			return !Chooser->ColumnsStructs.IsEmpty() && IsRandomizeColumn(Chooser->ColumnsStructs.Last()) ? Chooser->ColumnsStructs.Num() - 1 : INDEX_NONE;
		}

		template <typename T>
		void MoveArrayElement(TArray<T>& Array, int32 FromIndex, int32 ToIndex)
		{
			T Element = MoveTemp(Array[FromIndex]);
			Array.RemoveAt(FromIndex);
			Array.Insert(MoveTemp(Element), ToIndex);
		}
	}

	int32 AddColumn(UChooserTable* Chooser, const UScriptStruct* ColumnType)
	{
		if (!Chooser || !ColumnType || !ColumnType->IsChildOf(FChooserColumnBase::StaticStruct()))
		{
			return INDEX_NONE;
		}

		FInstancedStruct NewColumn;
		NewColumn.InitializeAs(ColumnType);
		FChooserColumnBase& NewColumnRef = NewColumn.GetMutable<FChooserColumnBase>();
		NewColumnRef.Initialize(Chooser);

		int32 InsertIndex = 0;
		if (NewColumnRef.IsRandomizeColumn())
		{
			// add randomization column at the end (do nothing if there already is one)
			InsertIndex = Chooser->ColumnsStructs.Num();
			if (InsertIndex > 0 && Private::IsRandomizeColumn(Chooser->ColumnsStructs[InsertIndex - 1]))
			{
				return INDEX_NONE;
			}
			Chooser->ColumnsStructs.Add(MoveTemp(NewColumn));
		}
		else if (NewColumnRef.HasOutputs())
		{
			// add output columns at the end (but before any randomization column)
			InsertIndex = Chooser->ColumnsStructs.Num();
			if (InsertIndex > 0 && Private::IsRandomizeColumn(Chooser->ColumnsStructs[InsertIndex - 1]))
			{
				InsertIndex--;
			}
			Chooser->ColumnsStructs.Insert(MoveTemp(NewColumn), InsertIndex);
		}
		else
		{
			// add other columns after the last non-output, non-randomization column
			while (InsertIndex < Chooser->ColumnsStructs.Num())
			{
				const FInstancedStruct& Column = Chooser->ColumnsStructs[InsertIndex];
				if (Private::HasOutputs(Column) || Private::IsRandomizeColumn(Column))
				{
					break;
				}
				InsertIndex++;
			}
			Chooser->ColumnsStructs.Insert(MoveTemp(NewColumn), InsertIndex);
		}

		return InsertIndex;
	}

	int32 MoveColumn(UChooserTable* Chooser, int32 SourceIndex, int32 TargetIndex)
	{
		TargetIndex = FMath::Clamp(TargetIndex, 0, Chooser->ColumnsStructs.Num());

		if (!Chooser->ColumnsStructs.IsValidIndex(SourceIndex) || SourceIndex == TargetIndex)
		{
			return TargetIndex;
		}

		FInstancedStruct ColumnData = MoveTemp(Chooser->ColumnsStructs[SourceIndex]);
		Chooser->ColumnsStructs.RemoveAt(SourceIndex);

		if (SourceIndex < TargetIndex)
		{
			TargetIndex--;
		}

		if (TargetIndex == Chooser->ColumnsStructs.Num() && !Chooser->ColumnsStructs.IsEmpty())
		{
			if (Private::IsRandomizeColumn(Chooser->ColumnsStructs.Last()))
			{
				// never drop after a Randomize Column;
				TargetIndex--;
			}
		}

		Chooser->ColumnsStructs.Insert(MoveTemp(ColumnData), TargetIndex);
		return TargetIndex;
	}

	int32 DeleteRows(UChooserTable* Chooser, TConstArrayView<int32> InRowsToDelete, int32 RowIndexToRemember)
	{
		// sort indices in reverse
		TArray<int32> RowsToDelete;
		RowsToDelete = InRowsToDelete;
		RowsToDelete.Sort(TGreater<>());

		// calling DeleteRows on columns before removing them from FallbackResult / DisabledRows / ResultsStructs,
		// so they are aware of what's gonna be deleted, and access those properties to remove references, etc.
		for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
		{
			if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
			{
				Column->DeleteRows(RowsToDelete);
			}
		}

		// removing RowsToDelete from FallbackResult / DisabledRows / ResultsStructs
		for (int32 RowIndex : RowsToDelete)
		{
			if (RowIndex == ChooserColumn_SpecialIndex_Fallback)
			{
				Chooser->FallbackResult.Reset();
			}
			else if (Chooser->ResultsStructs.IsValidIndex(RowIndex))
			{
				if (RowIndex <= RowIndexToRemember)
				{
					RowIndexToRemember--;
				}
				Chooser->ResultsStructs.RemoveAt(RowIndex);
				if (Chooser->DisabledRows.IsValidIndex(RowIndex))
				{
					Chooser->DisabledRows.RemoveAt(RowIndex);
				}
			}
		}

		Chooser->ShiftGroupsForDeletedRows(RowsToDelete);

		return RowIndexToRemember;
	}

	void InsertRow(UChooserTable* Chooser, int32 InsertIndex, FInstancedStruct&& Result)
	{
		SyncRowCounts(Chooser);

		Chooser->ResultsStructs.Insert(MoveTemp(Result), InsertIndex);
		Chooser->DisabledRows.Insert(false, InsertIndex);
		for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
		{
			if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
			{
				Column->InsertRows(InsertIndex, 1);
			}
		}
	}

	void ShiftGroupsForInsertedRows(UChooserTable* Chooser, int32 InsertIndex, int32 NumRows, bool bJoinPreviousGroup, int32 TargetGroupIndex)
	{
		if (NumRows <= 0 || InsertIndex < 0)
		{
			return;
		}

		TArray<FChooserRowGroup>& Groups = Chooser->Groups;
		int32 FirstShiftedGroupAtInsertIndex = bJoinPreviousGroup ? 0 : Groups.Num();
		if (Groups.IsValidIndex(TargetGroupIndex))
		{
			FirstShiftedGroupAtInsertIndex = TargetGroupIndex + 1;
		}

		for (int32 GroupIndex = 0; GroupIndex < Groups.Num(); GroupIndex++)
		{
			const int32 GroupRowIndex = Groups[GroupIndex].RowIndex;
			if (GroupRowIndex > InsertIndex || (GroupIndex >= FirstShiftedGroupAtInsertIndex && GroupRowIndex == InsertIndex))
			{
				Groups[GroupIndex].RowIndex += NumRows;
			}
		}
	}

	int32 AddGroup(UChooserTable* Chooser, int32 RowIndex, const FString& GroupName)
	{
		const int32 ClampedRowIndex = FMath::Clamp(RowIndex, 0, Chooser->ResultsStructs.Num());

		int32 GroupIndex = 0;
		while (GroupIndex < Chooser->Groups.Num() && Chooser->Groups[GroupIndex].RowIndex <= ClampedRowIndex)
		{
			GroupIndex++;
		}

		FChooserRowGroup NewGroup;
		NewGroup.GroupName = GroupName;
		NewGroup.RowIndex = ClampedRowIndex;
		Chooser->Groups.Insert(MoveTemp(NewGroup), GroupIndex);
		return GroupIndex;
	}

	bool DeleteGroup(UChooserTable* Chooser, int32 GroupIndex)
	{
		if (!Chooser->Groups.IsValidIndex(GroupIndex))
		{
			return false;
		}
		Chooser->Groups.RemoveAt(GroupIndex);
		return true;
	}

	int32 SetGroupRowIndex(UChooserTable* Chooser, int32 GroupIndex, int32 RowIndex)
	{
		if (!Chooser->Groups.IsValidIndex(GroupIndex))
		{
			return INDEX_NONE;
		}
		FChooserRowGroup Group = MoveTemp(Chooser->Groups[GroupIndex]);
		Chooser->Groups.RemoveAt(GroupIndex);
		const int32 NewGroupIndex = AddGroup(Chooser, RowIndex, Group.GroupName);
		Chooser->Groups[NewGroupIndex].bExpanded = Group.bExpanded;
		return NewGroupIndex;
	}

	int32 FindGroupForRow(const UChooserTable* Chooser, int32 RowIndex)
	{
		if (!Chooser->ResultsStructs.IsValidIndex(RowIndex))
		{
			return INDEX_NONE;
		}

		// Groups are sorted, so the last group starting at or before RowIndex contains it.
		for (int32 GroupIndex = Chooser->Groups.Num() - 1; GroupIndex >= 0; GroupIndex--)
		{
			if (Chooser->Groups[GroupIndex].RowIndex <= RowIndex)
			{
				return GroupIndex;
			}
		}
		return INDEX_NONE;
	}

	void GetGroupRowRange(const UChooserTable* Chooser, int32 GroupIndex, int32& OutFirstRow, int32& OutEndRow)
	{
		const int32 NumRows = Chooser->ResultsStructs.Num();
		if (!Chooser->Groups.IsValidIndex(GroupIndex))
		{
			OutFirstRow = OutEndRow = 0;
			return;
		}

		OutFirstRow = FMath::Clamp(Chooser->Groups[GroupIndex].RowIndex, 0, NumRows);
		OutEndRow = Chooser->Groups.IsValidIndex(GroupIndex + 1) ? Chooser->Groups[GroupIndex + 1].RowIndex : NumRows;
		OutEndRow = FMath::Clamp(OutEndRow, OutFirstRow, NumRows);
	}

	int32 AddRowToGroup(UChooserTable* Chooser, int32 GroupIndex, FInstancedStruct&& Result)
	{
		if (!Chooser->Groups.IsValidIndex(GroupIndex))
		{
			return INDEX_NONE;
		}

		int32 FirstRow, InsertIndex;
		GetGroupRowRange(Chooser, GroupIndex, FirstRow, InsertIndex);

		InsertRow(Chooser, InsertIndex, MoveTemp(Result));
		ShiftGroupsForInsertedRows(Chooser, InsertIndex, 1, false, GroupIndex);

		return InsertIndex;
	}

	void SyncRowCounts(UChooserTable* Chooser)
	{
		const int32 NumRows = Chooser->ResultsStructs.Num();
		Chooser->DisabledRows.SetNum(NumRows);

		for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
		{
			if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
			{
				Column->SetNumRows(NumRows);
			}
		}
	}

	bool HasRowData(FInstancedStruct& ColumnData, int32 RowIndex)
	{
		FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>();
		if (!Column)
		{
			return false;
		}
		if (RowIndex == ChooserColumn_SpecialIndex_Fallback)
		{
			return true;
		}

		if (const FArrayProperty* RowValuesProperty = FindFProperty<FArrayProperty>(ColumnData.GetScriptStruct(), Column->RowValuesPropertyName()))
		{
			FScriptArrayHelper RowValues(RowValuesProperty, RowValuesProperty->ContainerPtrToValuePtr<void>(ColumnData.GetMutableMemory()));
			return RowValues.IsValidIndex(RowIndex);
		}
		return true;
	}

	void CopyColumnData(FChooserColumnBase& Target, FChooserColumnBase& Source, int32 NumRows)
	{
		Target.SetNumRows(0);
		Target.SetNumRows(NumRows);
		for (int32 RowIndex = 0; RowIndex < NumRows; RowIndex++)
		{
			Target.CopyRow(Source, RowIndex, RowIndex);
		}
		Target.CopyFallback(Source);
	}

	int32 DuplicateColumn(UChooserTable* Chooser, int32 ColumnIndex)
	{
		if (!Chooser->ColumnsStructs.IsValidIndex(ColumnIndex) || !Chooser->ColumnsStructs[ColumnIndex].IsValid())
		{
			return INDEX_NONE;
		}

		const int32 NewIndex = ColumnIndex + 1;
		FInstancedStruct ColumnCopy = Chooser->ColumnsStructs[ColumnIndex];
		Chooser->ColumnsStructs.Insert(MoveTemp(ColumnCopy), NewIndex);

		FChooserColumnBase& SourceColumn = Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();
		FChooserColumnBase& NewColumn = Chooser->ColumnsStructs[NewIndex].GetMutable<FChooserColumnBase>();
		NewColumn.Initialize(Chooser);
		CopyColumnData(NewColumn, SourceColumn, Chooser->ResultsStructs.Num());
		return NewIndex;
	}

	int32 MoveRows(UChooserTable* Chooser, TConstArrayView<int32> InRowIndices, int32 TargetIndex, bool bJoinPreviousGroup, int32 TargetGroupIndex)
	{
		SyncRowCounts(Chooser);

		const int32 NumRows = Chooser->ResultsStructs.Num();
		TArray<int32> Rows;
		for (int32 RowIndex : InRowIndices)
		{
			if (Chooser->ResultsStructs.IsValidIndex(RowIndex))
			{
				Rows.AddUnique(RowIndex);
			}
		}
		if (Rows.IsEmpty())
		{
			return INDEX_NONE;
		}
		Rows.Sort();
		TargetIndex = FMath::Clamp(TargetIndex, 0, NumRows);

		// the original row indices, in their order after the move
		TArray<int32> NewOrder;
		NewOrder.Reserve(NumRows);
		for (int32 RowIndex = 0; RowIndex < TargetIndex; RowIndex++)
		{
			if (!Rows.Contains(RowIndex))
			{
				NewOrder.Add(RowIndex);
			}
		}
		const int32 FirstMovedRow = NewOrder.Num();
		NewOrder.Append(Rows);
		for (int32 RowIndex = TargetIndex; RowIndex < NumRows; RowIndex++)
		{
			if (!Rows.Contains(RowIndex))
			{
				NewOrder.Add(RowIndex);
			}
		}

		// apply the new order as a sequence of single row moves, tracking where each original row currently is
		TArray<int32> CurrentOrder;
		CurrentOrder.Reserve(NumRows);
		for (int32 RowIndex = 0; RowIndex < NumRows; RowIndex++)
		{
			CurrentOrder.Add(RowIndex);
		}

		for (int32 Position = 0; Position < NumRows; Position++)
		{
			// rows before Position are already in their final place, so CurrentIndex >= Position
			const int32 CurrentIndex = CurrentOrder.Find(NewOrder[Position]);
			if (CurrentIndex != Position)
			{
				for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
				{
					if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
					{
						Column->MoveRow(CurrentIndex, Position);
					}
				}
				Private::MoveArrayElement(Chooser->ResultsStructs, CurrentIndex, Position);
				Private::MoveArrayElement(Chooser->DisabledRows, CurrentIndex, Position);
				Private::MoveArrayElement(CurrentOrder, CurrentIndex, Position);
			}
		}

		Chooser->ShiftGroupsForDeletedRows(Rows);
		ShiftGroupsForInsertedRows(Chooser, FirstMovedRow, Rows.Num(), bJoinPreviousGroup, TargetGroupIndex);

		return FirstMovedRow;
	}

	namespace Private
	{
		TArray<int32> GetSortedValidRows(const UChooserTable* Chooser, TConstArrayView<int32> RowIndices)
		{
			TArray<int32> Rows;
			for (int32 RowIndex : RowIndices)
			{
				if (Chooser->ResultsStructs.IsValidIndex(RowIndex))
				{
					Rows.AddUnique(RowIndex);
				}
			}
			Rows.Sort();
			return Rows;
		}
	}

	bool CanMoveRowsUp(const UChooserTable* Chooser, TConstArrayView<int32> RowIndices)
	{
		const TArray<int32> Rows = Private::GetSortedValidRows(Chooser, RowIndices);
		if (Rows.IsEmpty())
		{
			return false;
		}
		return Rows[0] > 0 || FindGroupForRow(Chooser, 0) != INDEX_NONE;
	}

	bool CanMoveRowsDown(const UChooserTable* Chooser, TConstArrayView<int32> RowIndices)
	{
		const TArray<int32> Rows = Private::GetSortedValidRows(Chooser, RowIndices);
		if (Rows.IsEmpty())
		{
			return false;
		}

		const int32 NumRows = Chooser->ResultsStructs.Num();
		return Rows.Last() < NumRows - 1 || Chooser->Groups.ContainsByPredicate([NumRows](const FChooserRowGroup& Group)
		{
			return Group.RowIndex == NumRows;
		});
	}

	int32 MoveRowsUp(UChooserTable* Chooser, TConstArrayView<int32> RowIndices)
	{
		if (!CanMoveRowsUp(Chooser, RowIndices))
		{
			return INDEX_NONE;
		}

		const TArray<int32> Rows = Private::GetSortedValidRows(Chooser, RowIndices);
		TArray<FChooserRowGroup>& Groups = Chooser->Groups;
		const int32 MinRow = Rows[0];

		// Take the last group starting at MinRow, so the rows move past one header even when empty groups also start there.
		const int32 GroupAbove = Groups.FindLastByPredicate([MinRow](const FChooserRowGroup& Group)
		{
			return Group.RowIndex == MinRow;
		});

		if (GroupAbove == INDEX_NONE)
		{
			return MoveRows(Chooser, Rows, MinRow - 1);
		}

		// Moving rows up past a group header moves the header below the rows instead.
		const int32 EndRow = MinRow + Rows.Num();
		const bool bContiguous = Rows.Last() == EndRow - 1;
		const bool bSpansNextHeader = Groups.IsValidIndex(GroupAbove + 1) && Groups[GroupAbove + 1].RowIndex < EndRow;
		if (!bContiguous || bSpansNextHeader)
		{
			// Gather the rows at the top of GroupAbove, which pushes any later headers they span below them.
			MoveRows(Chooser, Rows, MinRow, false, GroupAbove);
		}

		int32 NewGroupRowIndex = EndRow;
		if (Groups.IsValidIndex(GroupAbove + 1))
		{
			NewGroupRowIndex = FMath::Min(NewGroupRowIndex, Groups[GroupAbove + 1].RowIndex);
		}
		Groups[GroupAbove].RowIndex = NewGroupRowIndex;
		return MinRow;
	}

	int32 MoveRowsDown(UChooserTable* Chooser, TConstArrayView<int32> RowIndices)
	{
		if (!CanMoveRowsDown(Chooser, RowIndices))
		{
			return INDEX_NONE;
		}

		const TArray<int32> Rows = Private::GetSortedValidRows(Chooser, RowIndices);
		TArray<FChooserRowGroup>& Groups = Chooser->Groups;
		const int32 MaxRow = Rows.Last();

		// Take the first group starting right after MaxRow, so the rows move past one header even when empty groups also start there.
		const int32 GroupBelow = Groups.IndexOfByPredicate([MaxRow](const FChooserRowGroup& Group)
		{
			return Group.RowIndex == MaxRow + 1;
		});

		if (GroupBelow == INDEX_NONE)
		{
			// Insert the rows after the row below them, so they stay in that row's group.
			return MoveRows(Chooser, Rows, MaxRow + 2, true);
		}

		// Moving rows down past a group header moves the header above the rows instead.
		const int32 FirstRow = MaxRow + 1 - Rows.Num();
		const bool bContiguous = Rows[0] == FirstRow;
		const bool bSpansPreviousHeader = Groups.IsValidIndex(GroupBelow - 1) && Groups[GroupBelow - 1].RowIndex > FirstRow;
		if (!bContiguous || bSpansPreviousHeader)
		{
			// Gather the rows at the bottom of the group before GroupBelow, which pulls any earlier headers they span above them.
			// GroupBelow - 1 is INDEX_NONE when no group comes before GroupBelow, and then bJoinPreviousGroup leaves the rows ungrouped.
			MoveRows(Chooser, Rows, MaxRow + 1, true, GroupBelow - 1);
		}

		int32 NewGroupRowIndex = FirstRow;
		if (Groups.IsValidIndex(GroupBelow - 1))
		{
			NewGroupRowIndex = FMath::Max(NewGroupRowIndex, Groups[GroupBelow - 1].RowIndex);
		}
		Groups[GroupBelow].RowIndex = NewGroupRowIndex;
		return FirstRow;
	}

	UChooserTable* DuplicateNestedChooser(UChooserTable* Chooser, UChooserTable* NewOuter, FDuplicatedChoosers& DuplicatedChoosers, bool bReuseExistingByName)
	{
		if (UChooserTable** AlreadyDuplicated = DuplicatedChoosers.Find(Chooser))
		{
			return *AlreadyDuplicated;
		}

		UChooserTable* RootTable = NewOuter->GetRootChooser();

		if (bReuseExistingByName)
		{
			for (UObject* NestedObject : RootTable->NestedObjects)
			{
				UChooserTable* ExistingChooser = Cast<UChooserTable>(NestedObject);
				if (ExistingChooser && ExistingChooser->GetFName() == Chooser->GetFName())
				{
					DuplicatedChoosers.Add(Chooser, ExistingChooser);
					return ExistingChooser;
				}
			}
		}

		// keep the name if possible (the editor's paste matches nested choosers by name)
		const FName NewName = StaticFindObjectFast(nullptr, NewOuter, Chooser->GetFName())
			? MakeUniqueObjectName(NewOuter, UChooserTable::StaticClass(), Chooser->GetFName())
			: Chooser->GetFName();
		UChooserTable* NewTable = NewObject<UChooserTable>(NewOuter, NewName, RF_Transactional);
		DuplicatedChoosers.Add(Chooser, NewTable);
		NewTable->RootChooser = RootTable;
		RootTable->AddNestedObject(NewTable);

		NewTable->ResultsStructs = Chooser->ResultsStructs;
		NewTable->DisabledRows = Chooser->DisabledRows;
		NewTable->Groups = Chooser->Groups;
		NewTable->FallbackResult = Chooser->FallbackResult;

		// deep copy any choosers nested inside this one
		Private::DuplicateNestedResults(NewTable->ResultsStructs, NewTable, DuplicatedChoosers, bReuseExistingByName);
		Private::DuplicateNestedResults(MakeArrayView(&NewTable->FallbackResult, 1), NewTable, DuplicatedChoosers, bReuseExistingByName);

		// copy columns, then their cell data (after the results, since some columns read the results while copying cells)
		NewTable->ColumnsStructs = Chooser->ColumnsStructs;
		for (int32 ColumnIndex = 0; ColumnIndex < NewTable->ColumnsStructs.Num(); ColumnIndex++)
		{
			FChooserColumnBase* NewColumn = NewTable->ColumnsStructs[ColumnIndex].GetMutablePtr<FChooserColumnBase>();
			FChooserColumnBase* SourceColumn = Chooser->ColumnsStructs[ColumnIndex].GetMutablePtr<FChooserColumnBase>();
			if (NewColumn && SourceColumn)
			{
				NewColumn->Initialize(NewTable);
				CopyColumnData(*NewColumn, *SourceColumn, Chooser->ResultsStructs.Num());
			}
		}

		return NewTable;
	}

	UChooserTable* CopyRowsToClipboard(UChooserTable* Chooser, TConstArrayView<int32> RowIndices, TConstArrayView<int32> GroupIndices)
	{
		UChooserTable* CopyData = Private::MakeClipboard(Chooser);
		FDuplicatedChoosers DuplicatedChoosers;

		TArray<int32> Rows;
		bool bCopyFallback = false;
		for (int32 RowIndex : RowIndices)
		{
			if (RowIndex == ChooserColumn_SpecialIndex_Fallback)
			{
				bCopyFallback = Chooser->FallbackResult.IsValid();
			}
			else if (Chooser->ResultsStructs.IsValidIndex(RowIndex))
			{
				Rows.AddUnique(RowIndex);
			}
		}
		Rows.Sort();

		if (bCopyFallback)
		{
			CopyData->FallbackResult = Chooser->FallbackResult;
			Private::DuplicateNestedResults(MakeArrayView(&CopyData->FallbackResult, 1), CopyData, DuplicatedChoosers, false);
		}

		CopyData->ResultsStructs.SetNum(Rows.Num());
		CopyData->DisabledRows.SetNum(Rows.Num());
		for (int32 Index = 0; Index < Rows.Num(); Index++)
		{
			CopyData->ResultsStructs[Index] = Chooser->ResultsStructs[Rows[Index]];
			CopyData->DisabledRows[Index] = Chooser->IsRowDisabled(Rows[Index]);
		}
		Private::DuplicateNestedResults(CopyData->ResultsStructs, CopyData, DuplicatedChoosers, false);

		TArray<int32> Groups;
		for (int32 GroupIndex : GroupIndices)
		{
			if (Chooser->Groups.IsValidIndex(GroupIndex))
			{
				Groups.AddUnique(GroupIndex);
			}
		}
		Groups.Sort();

		// Each copied group starts at the first copied row at or after its first row, so it keeps the copied rows it held.
		for (int32 GroupIndex : Groups)
		{
			FChooserRowGroup& CopiedGroup = CopyData->Groups.Add_GetRef(Chooser->Groups[GroupIndex]);
			CopiedGroup.RowIndex = Algo::LowerBound(Rows, Chooser->Groups[GroupIndex].RowIndex);
		}

		if (Rows.IsEmpty() && !bCopyFallback && !CopyData->Groups.IsEmpty())
		{
			// Without rows or a fallback there's no cell data to copy, and Paste would add any columns as new columns.
			return CopyData;
		}

		// copy all columns, with the cell data for the copied rows
		CopyData->ColumnsStructs = Chooser->ColumnsStructs;
		for (int32 ColumnIndex = 0; ColumnIndex < CopyData->ColumnsStructs.Num(); ColumnIndex++)
		{
			FChooserColumnBase* CopiedColumn = CopyData->ColumnsStructs[ColumnIndex].GetMutablePtr<FChooserColumnBase>();
			FChooserColumnBase* SourceColumn = Chooser->ColumnsStructs[ColumnIndex].GetMutablePtr<FChooserColumnBase>();
			if (CopiedColumn && SourceColumn)
			{
				CopiedColumn->Initialize(CopyData);
				CopiedColumn->SetNumRows(0);
				CopiedColumn->SetNumRows(Rows.Num());
				for (int32 Index = 0; Index < Rows.Num(); Index++)
				{
					CopiedColumn->CopyRow(*SourceColumn, Rows[Index], Index);
				}
				if (bCopyFallback)
				{
					CopiedColumn->CopyFallback(*SourceColumn);
				}
			}
		}

		return CopyData;
	}

	UChooserTable* CopyColumnToClipboard(UChooserTable* Chooser, int32 ColumnIndex)
	{
		UChooserTable* CopyData = Private::MakeClipboard(Chooser);

		if (Chooser->ColumnsStructs.IsValidIndex(ColumnIndex) && Chooser->ColumnsStructs[ColumnIndex].IsValid())
		{
			// add the column including all the cell data, using CopyRow to properly transfer
			// per-row references (e.g. database pointers) into CopyData's NestedObjects so they
			// survive text serialization to the clipboard.
			CopyData->ColumnsStructs.Add(Chooser->ColumnsStructs[ColumnIndex]);
			FChooserColumnBase& SourceColumn = Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();
			FChooserColumnBase& CopiedColumn = CopyData->ColumnsStructs.Last().GetMutable<FChooserColumnBase>();
			CopiedColumn.Initialize(CopyData);
			CopyColumnData(CopiedColumn, SourceColumn, Chooser->ResultsStructs.Num());
		}

		return CopyData;
	}

	FPasteResult Paste(UChooserTable* Chooser, UChooserTable* PastedContent, int32 RowInsertIndex, int32 ColumnInsertIndex, bool bReuseNestedChoosersByName,
		bool bJoinPreviousGroup, int32 TargetGroupIndex)
	{
		FPasteResult Result;
		SyncRowCounts(Chooser);
		const int32 RandomizeColumnIndex = Private::FindRandomizeColumn(Chooser);

		if (PastedContent->ResultsStructs.IsEmpty() && !PastedContent->FallbackResult.IsValid() && PastedContent->Groups.IsEmpty())
		{
			// pasting columns, never after a randomize column
			int32 InsertColumnIndex = FMath::Clamp(ColumnInsertIndex, 0, Chooser->ColumnsStructs.Num());
			if (RandomizeColumnIndex != INDEX_NONE)
			{
				InsertColumnIndex = FMath::Min(InsertColumnIndex, RandomizeColumnIndex);
			}

			for (FInstancedStruct& PastedColumnData : PastedContent->ColumnsStructs)
			{
				FChooserColumnBase* PastedColumn = PastedColumnData.GetMutablePtr<FChooserColumnBase>();
				if (!PastedColumn)
				{
					continue;
				}

				int32 ColumnIndex = InsertColumnIndex;
				if (PastedColumn->IsRandomizeColumn())
				{
					// only one randomize column is allowed, and it must be last
					if (Private::FindRandomizeColumn(Chooser) != INDEX_NONE)
					{
						continue;
					}
					ColumnIndex = Chooser->ColumnsStructs.Num();
				}
				else
				{
					InsertColumnIndex++;
				}

				Chooser->ColumnsStructs.Insert(PastedColumnData, ColumnIndex);
				FChooserColumnBase& Column = Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();
				Column.Initialize(Chooser);
				CopyColumnData(Column, *PastedColumn, Chooser->ResultsStructs.Num());

				if (Result.NumColumns == 0)
				{
					Result.FirstColumn = ColumnIndex;
				}
				Result.NumColumns++;
			}
			return Result;
		}

		// pasting rows
		FDuplicatedChoosers DuplicatedChoosers;
		const int32 RowsToPaste = PastedContent->ResultsStructs.Num();
		const int32 InsertIndex = FMath::Clamp(RowInsertIndex, 0, Chooser->ResultsStructs.Num());

		// Pasted groups go right after the group the pasted rows join, so they start among the pasted rows.
		// A pasted group then holds every row after its first row up to the next header, including rows already there.
		const int32 PastedGroupsIndex = PastedContent->Groups.IsEmpty()
			? INDEX_NONE
			: Private::FindGroupJoinedByInsert(Chooser, InsertIndex, bJoinPreviousGroup, TargetGroupIndex) + 1;

		if (RowsToPaste > 0)
		{
			TArray<bool> PastedDisabledRows = PastedContent->DisabledRows;
			PastedDisabledRows.SetNum(RowsToPaste);

			Chooser->ResultsStructs.Insert(PastedContent->ResultsStructs, InsertIndex);
			Chooser->DisabledRows.Insert(PastedDisabledRows, InsertIndex);
			Private::DuplicateNestedResults(MakeArrayView(Chooser->ResultsStructs).Slice(InsertIndex, RowsToPaste), Chooser, DuplicatedChoosers, bReuseNestedChoosersByName);

			// Make sure each column has the same number of row datas as there are results
			for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
			{
				if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
				{
					Column->InsertRows(InsertIndex, RowsToPaste);
				}
			}

			ShiftGroupsForInsertedRows(Chooser, InsertIndex, RowsToPaste, bJoinPreviousGroup, TargetGroupIndex);

			Result.FirstRow = InsertIndex;
			Result.NumRows = RowsToPaste;
		}

		if (PastedGroupsIndex != INDEX_NONE)
		{
			// Clipboard group starts index the pasted rows, so offset them by InsertIndex.
			TArray<FChooserRowGroup> PastedGroups = PastedContent->Groups;
			PastedGroups.StableSort([](const FChooserRowGroup& A, const FChooserRowGroup& B)
			{
				return A.RowIndex < B.RowIndex;
			});
			for (int32 Index = 0; Index < PastedGroups.Num(); Index++)
			{
				FChooserRowGroup& PastedGroup = PastedGroups[Index];
				PastedGroup.RowIndex = InsertIndex + FMath::Clamp(PastedGroup.RowIndex, 0, RowsToPaste);
				Chooser->Groups.Insert(MoveTemp(PastedGroup), PastedGroupsIndex + Index);
			}
			Result.FirstGroup = PastedGroupsIndex;
			Result.NumGroups = PastedGroups.Num();
		}

		if (PastedContent->FallbackResult.IsValid())
		{
			Chooser->FallbackResult = PastedContent->FallbackResult;
			Private::DuplicateNestedResults(MakeArrayView(&Chooser->FallbackResult, 1), Chooser, DuplicatedChoosers, bReuseNestedChoosersByName);
			Result.bPastedFallback = true;
		}

		// paste cell data in to columns in the current chooser which match columns in the paste buffer
		// -- matching by column type and input value name (or any randomize column, since there can only be one)

		// keep track of target columns that have already been matched, to avoid matching multiple source columns with the same target column
		TArray<bool> MatchedTargetColumns;
		MatchedTargetColumns.SetNum(Chooser->ColumnsStructs.Num());

		// keep track of which source columns were matched, so we can add new columns for the unmatched ones after
		TArray<bool> MatchedSourceColumns;
		MatchedSourceColumns.SetNum(PastedContent->ColumnsStructs.Num());

		for (int32 SourceColumnIndex = 0; SourceColumnIndex < PastedContent->ColumnsStructs.Num(); SourceColumnIndex++)
		{
			FInstancedStruct& PastedColumnData = PastedContent->ColumnsStructs[SourceColumnIndex];
			FChooserColumnBase* PastedColumn = PastedColumnData.GetMutablePtr<FChooserColumnBase>();
			if (!PastedColumn)
			{
				// column type not loaded, nothing we can paste
				MatchedSourceColumns[SourceColumnIndex] = true;
				continue;
			}

			const FString PastedColumnName = Private::GetColumnName(*PastedColumn);
			for (int32 TargetColumnIndex = 0; TargetColumnIndex < Chooser->ColumnsStructs.Num(); TargetColumnIndex++)
			{
				FInstancedStruct& ColumnData = Chooser->ColumnsStructs[TargetColumnIndex];
				if (!MatchedTargetColumns[TargetColumnIndex] && ColumnData.GetScriptStruct() == PastedColumnData.GetScriptStruct())
				{
					FChooserColumnBase& Column = ColumnData.GetMutable<FChooserColumnBase>();
					if (PastedColumn->IsRandomizeColumn() || Private::GetColumnName(Column) == PastedColumnName)
					{
						MatchedTargetColumns[TargetColumnIndex] = true;
						MatchedSourceColumns[SourceColumnIndex] = true;

						// found a match, copy the data over
						for (int32 Index = 0; Index < RowsToPaste; Index++)
						{
							Column.CopyRow(*PastedColumn, Index, InsertIndex + Index);
						}
						if (Result.bPastedFallback)
						{
							Column.CopyFallback(*PastedColumn);
						}
						break;
					}
				}
			}
		}

		// add new columns for any source columns that were unmatched, before any randomize column
		int32 InsertColumnIndex = RandomizeColumnIndex != INDEX_NONE ? RandomizeColumnIndex : Chooser->ColumnsStructs.Num();
		for (int32 SourceColumnIndex = 0; SourceColumnIndex < PastedContent->ColumnsStructs.Num(); SourceColumnIndex++)
		{
			if (MatchedSourceColumns[SourceColumnIndex])
			{
				continue;
			}

			FInstancedStruct& PastedColumnData = PastedContent->ColumnsStructs[SourceColumnIndex];
			FChooserColumnBase& PastedColumn = PastedColumnData.GetMutable<FChooserColumnBase>();

			int32 ColumnIndex = InsertColumnIndex;
			if (PastedColumn.IsRandomizeColumn())
			{
				if (Private::FindRandomizeColumn(Chooser) != INDEX_NONE)
				{
					continue;
				}
				ColumnIndex = Chooser->ColumnsStructs.Num();
			}
			else
			{
				InsertColumnIndex++;
			}

			Chooser->ColumnsStructs.Insert(PastedColumnData, ColumnIndex);
			FChooserColumnBase& Column = Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();
			Column.Initialize(Chooser);
			Column.SetNumRows(0);
			Column.SetNumRows(Chooser->ResultsStructs.Num());
			for (int32 Index = 0; Index < RowsToPaste; Index++)
			{
				Column.CopyRow(PastedColumn, Index, InsertIndex + Index);
			}
			if (Result.bPastedFallback)
			{
				Column.CopyFallback(PastedColumn);
			}
		}

		return Result;
	}

	const UScriptStruct* FindStructType(const FString& InTypeName, const UScriptStruct* RequiredBase, FString& OutError)
	{
		const FString TypeName = InTypeName.TrimStartAndEnd();
		if (TypeName.IsEmpty())
		{
			OutError = TEXT("Empty type name");
			return nullptr;
		}

		const UScriptStruct* Found = nullptr;
		if (TypeName.StartsWith(TEXT("/")))
		{
			Found = FindObject<UScriptStruct>(nullptr, *TypeName);
			if (!Found && !TypeName.StartsWith(TEXT("/Script/")))
			{
				// asset based struct types (eg User Defined Structs) may need loading
				Found = LoadObject<UScriptStruct>(nullptr, *TypeName, nullptr, LOAD_NoWarn | LOAD_Quiet);
			}
		}
		else
		{
			// match short names among types which derive from RequiredBase: first by name (allowing the C++ F prefix), then by display name
			const FString NameWithoutPrefix = TypeName.Len() > 1 && TypeName[0] == TEXT('F') ? TypeName.RightChop(1) : TypeName;
			auto FindMatches = [RequiredBase](TFunctionRef<bool(const UScriptStruct*)> Predicate)
			{
				TArray<const UScriptStruct*> Matches;
				for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
				{
					if (*StructIt != RequiredBase && StructIt->IsChildOf(RequiredBase) && Predicate(*StructIt))
					{
						Matches.Add(*StructIt);
					}
				}
				return Matches;
			};

			TArray<const UScriptStruct*> Matches = FindMatches([&TypeName, &NameWithoutPrefix](const UScriptStruct* Struct)
			{
				return Struct->GetName().Equals(TypeName, ESearchCase::IgnoreCase) || Struct->GetName().Equals(NameWithoutPrefix, ESearchCase::IgnoreCase);
			});
			if (Matches.IsEmpty())
			{
				Matches = FindMatches([&TypeName](const UScriptStruct* Struct)
				{
					return Struct->GetDisplayNameText().ToString().Equals(TypeName, ESearchCase::IgnoreCase);
				});
			}

			if (Matches.Num() == 1)
			{
				Found = Matches[0];
			}
			else if (Matches.Num() > 1)
			{
				TArray<FString> MatchNames;
				for (const UScriptStruct* Match : Matches)
				{
					MatchNames.Add(Match->GetPathName());
				}
				OutError = FString::Printf(TEXT("Type name '%s' is ambiguous, use one of: %s"), *TypeName, *FString::Join(MatchNames, TEXT(", ")));
				return nullptr;
			}
			else
			{
				// not a valid type for RequiredBase, but check if it exists at all, for a better error message
				for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
				{
					if (StructIt->GetName().Equals(TypeName, ESearchCase::IgnoreCase) || StructIt->GetName().Equals(NameWithoutPrefix, ESearchCase::IgnoreCase))
					{
						Found = *StructIt;
						break;
					}
				}
			}
		}

		if (!Found)
		{
			OutError = FString::Printf(TEXT("Could not find type '%s' (it may be defined in a plugin which is not loaded)"), *TypeName);
			return nullptr;
		}

		if (Found == RequiredBase || !Found->IsChildOf(RequiredBase))
		{
			OutError = FString::Printf(TEXT("Type '%s' is not a valid %s type"), *Found->GetPathName(), *RequiredBase->GetName());
			return nullptr;
		}

		return Found;
	}

	TArray<FString> GetAvailableTypes(const UScriptStruct* Base)
	{
		TArray<FString> Result;
		if (Base)
		{
			for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
			{
				if (*StructIt != Base && StructIt->IsChildOf(Base) && !StructIt->HasMetaData("Hidden"))
				{
					Result.Add(StructIt->GetPathName());
				}
			}
			Result.Sort();
		}
		return Result;
	}

	bool ExportPropertyPath(const UStruct* Struct, const void* Memory, const FString& Path, UObject* Owner, FString& OutValue, FString& OutError)
	{
		OutValue.Reset();

		if (!Struct || !Memory)
		{
			OutError = TEXT("Invalid struct");
			return false;
		}

		if (Path.TrimStartAndEnd().IsEmpty())
		{
			const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Struct);
			if (!ScriptStruct)
			{
				OutError = TEXT("Empty property path");
				return false;
			}
			ScriptStruct->ExportText(OutValue, Memory, Memory, Owner, PPF_None, nullptr);
			return true;
		}

		const FProperty* Property = nullptr;
		void* Value = nullptr;
		if (!Private::ResolvePath(Struct, const_cast<void*>(Memory), Path, Owner, Property, Value, OutError))
		{
			return false;
		}

		// pass the value as its own delta: with a null delta, values equal to the property's zero value are not exported
		Property->ExportText_Direct(OutValue, Value, Value, Owner, PPF_None);
		return true;
	}

	bool ImportPropertyPath(const UStruct* Struct, void* Memory, const FString& Path, UObject* Owner, const FString& Value, FString& OutError, TFunctionRef<void()> BeforeWrite)
	{
		if (!Struct || !Memory)
		{
			OutError = TEXT("Invalid struct");
			return false;
		}

		// Validate by importing in to a default initialized temporary value (never a copy of the existing value, since some types don't copy
		// all their data), then import in place.  Import only fails on badly formed text, so the in place import succeeds if the validation did.
		FStringOutputDevice ImportErrors;
		ImportErrors.SetAutoEmitLineTerminator(true);

		if (Path.TrimStartAndEnd().IsEmpty())
		{
			const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Struct);
			if (!ScriptStruct)
			{
				OutError = TEXT("Empty property path");
				return false;
			}

			void* Temp = FMemory::Malloc(FMath::Max(1, ScriptStruct->GetStructureSize()), ScriptStruct->GetMinAlignment());
			ScriptStruct->InitializeStruct(Temp);
			const bool bValid = ScriptStruct->ImportText(*Value, Temp, Owner, PPF_None, &ImportErrors, ScriptStruct->GetName()) != nullptr && ImportErrors.IsEmpty();
			ScriptStruct->DestroyStruct(Temp);
			FMemory::Free(Temp);

			if (!bValid)
			{
				OutError = FString::Printf(TEXT("Failed to import '%s' as %s: %s"), *Value, *ScriptStruct->GetName(), *ImportErrors);
				return false;
			}

			BeforeWrite();
			ScriptStruct->ImportText(*Value, Memory, Owner, PPF_None, &ImportErrors, ScriptStruct->GetName());
			return true;
		}

		const FProperty* Property = nullptr;
		void* ValuePtr = nullptr;
		if (!Private::ResolvePath(Struct, Memory, Path, Owner, Property, ValuePtr, OutError))
		{
			return false;
		}

		// InitializeValue/DestroyValue operate on all ArrayDim elements, so allocate the full size even though only one element is used
		void* Temp = FMemory::Malloc(Property->GetSize(), Property->GetMinAlignment());
		Property->InitializeValue(Temp);
		const bool bValid = Property->ImportText_Direct(*Value, Temp, Owner, PPF_None, &ImportErrors) != nullptr && ImportErrors.IsEmpty();
		Property->DestroyValue(Temp);
		FMemory::Free(Temp);

		if (!bValid)
		{
			OutError = FString::Printf(TEXT("Failed to import '%s' in to '%s' (%s): %s"), *Value, *Path, *Property->GetCPPType(), *ImportErrors);
			return false;
		}

		BeforeWrite();
		Property->ImportText_Direct(*Value, ValuePtr, Owner, PPF_None, &ImportErrors);
		return true;
	}

	FBindingFilter::FBindingFilter(const FString& InTypeFilter, bool bInAllowFunctions)
		: TypeFilter(InTypeFilter)
		, bAllowFunctions(bInAllowFunctions)
	{
		// object type filters ("UClass*") also need to match TObjectPtr properties
		if (TypeFilter.Len() > 0 && TypeFilter[TypeFilter.Len() - 1] == '*')
		{
			AlternateTypeFilter = "TObjectPtr<" + TypeFilter.TrimChar('*') + ">";
		}
	}

	bool FBindingFilter::CanBindProperty(const FProperty* Property) const
	{
		if (TypeFilter == "" || Property == nullptr)
		{
			return true;
		}
		if (TypeFilter == "struct")
		{
			// special case for struct of any type
			return CastField<FStructProperty>(Property) != nullptr;
		}
		if (TypeFilter == "object")
		{
			// special case for objects references of any type
			return CastField<FObjectPropertyBase>(Property) != nullptr;
		}
		if (TypeFilter == "double")
		{
			// special case for doubles to bind to either floats or doubles
			const FString CPPType = Property->GetCPPType();
			return CPPType == "float" || CPPType == "double" || CPPType == "int32";
		}
		if (TypeFilter == "enum")
		{
			// special case for enums, to find properties of type EnumProperty or ByteProperty which have an Enum
			if (CastField<const FEnumProperty>(Property))
			{
				return true;
			}
			if (const FByteProperty* ByteProperty = CastField<const FByteProperty>(Property))
			{
				return ByteProperty->Enum != nullptr;
			}
			return false;
		}
		if (TypeFilter == "bool")
		{
			// special case for bools, because CPPType == "bool" doesn't catch: uint8 bBool : 1
			return CastField<const FBoolProperty>(Property) != nullptr;
		}

		const FString CPPType = Property->GetCPPType();
		return CPPType == TypeFilter || CPPType == AlternateTypeFilter;
	}

	bool FBindingFilter::CanBindFunction(const UFunction* Function) const
	{
		if (Function->NumParms != 1)
		{
			// only allow binding object member functions which have no parameters
			return false;
		}

		if (const FProperty* ReturnProperty = Function->GetReturnProperty())
		{
			return CanBindProperty(ReturnProperty);
		}
		return false;
	}

	bool FBindingFilter::CanBindToContextStruct(const UStruct* StructType) const
	{
		if (StructType)
		{
			if (TypeFilter == "struct" && !StructType->IsChildOf(UObject::StaticClass()))
			{
				// struct bindings can bind any type of struct
				return true;
			}
			return StructType->GetPrefixCPP() + StructType->GetName() == TypeFilter;
		}
		return false;
	}

	bool FBindingFilter::CanAccessProperty(const FProperty* Property)
	{
		return Property->HasAnyPropertyFlags(CPF_BlueprintVisible) && !Property->HasAnyPropertyFlags(CPF_EditorOnly);
	}

	bool FBindingFilter::CanCallFunction(const UFunction* Function)
	{
		return Function->NumParms == 1
			&& Function->GetReturnProperty() != nullptr
			&& UEdGraphSchema_K2::CanUserKismetCallFunction(Function)
			&& FBlueprintActionDatabase::IsFunctionAllowed(Function, FBlueprintActionDatabase::EPermissionsContext::Property)
			&& FBlueprintEditorUtils::HasFunctionBlueprintThreadSafeMetaData(Function);
	}

	bool ResolveBindingChain(const FBindingFilter& Filter, const UStruct* ContextType, bool bContextIsStruct, int32 ContextMenuIndex,
		TConstArrayView<FName> PropertyChain, TArray<FBindingChainElement>& OutBindingChain, FString& OutError)
	{
		OutBindingChain.Reset();
		// the first chain element is the parameter's index, as listed in the binding menu
		OutBindingChain.Emplace(nullptr, ContextMenuIndex);

		if (PropertyChain.IsEmpty())
		{
			if (!bContextIsStruct || !Filter.CanBindToContextStruct(ContextType))
			{
				OutError = FString::Printf(TEXT("This input can't bind directly to a parameter of type %s"), *ContextType->GetName());
				return false;
			}
			return true;
		}

		const UStruct* CurrentStruct = ContextType;
		for (int32 ChainIndex = 0; ChainIndex < PropertyChain.Num(); ChainIndex++)
		{
			const FString Name = PropertyChain[ChainIndex].ToString();
			const bool bLeaf = ChainIndex == PropertyChain.Num() - 1;

			FProperty* Property = CurrentStruct->FindPropertyByName(PropertyChain[ChainIndex]);
			if (!Property)
			{
				// user defined structs have mangled property names, so also check authored names
				for (TFieldIterator<FProperty> It(CurrentStruct); It; ++It)
				{
					if (It->GetAuthoredName().Equals(Name, ESearchCase::IgnoreCase))
					{
						Property = *It;
						break;
					}
				}
			}

			if (Property)
			{
				if (!FBindingFilter::CanAccessProperty(Property))
				{
					OutError = FString::Printf(TEXT("'%s' can't be bound: bindings can only use blueprint visible, non editor only properties"), *Name);
					return false;
				}

				if (bLeaf)
				{
					if (!Filter.CanBindProperty(Property))
					{
						OutError = FString::Printf(TEXT("'%s' is a %s, which can't be bound to this input (it requires '%s')"), *Name, *Property->GetCPPType(), *Filter.TypeFilter);
						return false;
					}
				}
				else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
				{
					CurrentStruct = StructProperty->Struct;
				}
				else if (CastField<FObjectPropertyBase>(Property))
				{
					OutError = FString::Printf(TEXT("'%s' is an object reference: bindings can't follow object properties, use a thread safe function which returns the object instead"), *Name);
					return false;
				}
				else
				{
					OutError = FString::Printf(TEXT("'%s' is not a struct, so the binding can't continue past it"), *Name);
					return false;
				}

				OutBindingChain.Emplace(Property);
			}
			else if (UFunction* Function = Cast<UClass>(CurrentStruct) ? Cast<UClass>(CurrentStruct)->FindFunctionByName(PropertyChain[ChainIndex]) : nullptr)
			{
				if (!FBindingFilter::CanCallFunction(Function))
				{
					OutError = FString::Printf(TEXT("'%s' can't be bound: functions must be blueprint callable, thread safe, take no parameters, and return a value"), *Name);
					return false;
				}

				if (bLeaf)
				{
					if (!Filter.bAllowFunctions)
					{
						OutError = FString::Printf(TEXT("'%s' is a function, and this input doesn't support binding to functions"), *Name);
						return false;
					}
					if (!Filter.CanBindFunction(Function))
					{
						OutError = FString::Printf(TEXT("'%s' returns %s, which can't be bound to this input (it requires '%s')"), *Name, *Function->GetReturnProperty()->GetCPPType(), *Filter.TypeFilter);
						return false;
					}
				}
				else if (const FObjectProperty* ReturnProperty = CastField<FObjectProperty>(Function->GetReturnProperty()))
				{
					CurrentStruct = ReturnProperty->PropertyClass;
				}
				else
				{
					OutError = FString::Printf(TEXT("'%s' doesn't return an object, so the binding can't continue past it"), *Name);
					return false;
				}

				OutBindingChain.Emplace(Function);
			}
			else
			{
				OutError = FString::Printf(TEXT("%s has no property or function named '%s'"), *CurrentStruct->GetName(), *Name);
				return false;
			}
		}

		return true;
	}
}
