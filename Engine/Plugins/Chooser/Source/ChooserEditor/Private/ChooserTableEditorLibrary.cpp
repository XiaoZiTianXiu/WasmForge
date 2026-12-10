// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserTableEditorLibrary.h"
#include "Chooser.h"
#include "ChooserPropertyAccess.h"
#include "ChooserTableEditing.h"
#include "IPropertyAccessEditor.h"
#include "ObjectChooser_Class.h"
#include "ScopedTransaction.h"
#include "SPropertyAccessChainWidget.h"
#include "StructUtils/PropertyBag.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChooserTableEditorLibrary)

#define LOCTEXT_NAMESPACE "ChooserTableEditorLibrary"

DEFINE_LOG_CATEGORY_STATIC(LogChooserEditorScripting, Log, All);

// Every function validates everything it can (including parsing values) before opening a transaction or modifying anything, so that a
// failed call has no side effects - in particular it must never cancel a transaction, since that would cancel an outer transaction the
// script opened, leaving its earlier edits applied but no longer undoable.

namespace UE::ChooserEditor::ScriptingPrivate
{
	void Warn(const UObject* Asset, const TCHAR* Function, const FString& Message)
	{
		UE_LOGF(LogChooserEditorScripting, Warning, "%ls(%ls): %ls", Function, Asset ? *Asset->GetPathName() : TEXT("None"), *Message);
	}

	bool CheckChooser(const UChooserTable* Chooser, const TCHAR* Function)
	{
		if (!Chooser)
		{
			Warn(nullptr, Function, TEXT("Chooser is null"));
			return false;
		}
		if (Chooser->IsCookedData())
		{
			Warn(Chooser, Function, TEXT("Cooked choosers can't be edited"));
			return false;
		}
		return true;
	}

	FChooserColumnBase* GetColumn(UChooserTable* Chooser, int32 ColumnIndex, const TCHAR* Function)
	{
		if (!CheckChooser(Chooser, Function))
		{
			return nullptr;
		}
		if (!Chooser->ColumnsStructs.IsValidIndex(ColumnIndex))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Column index %d out of range (NumColumns=%d)"), ColumnIndex, Chooser->ColumnsStructs.Num()));
			return nullptr;
		}
		FChooserColumnBase* Column = Chooser->ColumnsStructs[ColumnIndex].GetMutablePtr<FChooserColumnBase>();
		if (!Column)
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Column %d has no valid type (it may be defined in a plugin which is not loaded)"), ColumnIndex));
		}
		return Column;
	}

	bool CheckRow(const UChooserTable* Chooser, int32 RowIndex, const TCHAR* Function)
	{
		if (!Chooser->ResultsStructs.IsValidIndex(RowIndex))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Row index %d out of range (NumRows=%d)"), RowIndex, Chooser->ResultsStructs.Num()));
			return false;
		}
		return true;
	}

	bool CheckGroup(const UChooserTable* Chooser, int32 GroupIndex, const TCHAR* Function)
	{
		if (!Chooser->Groups.IsValidIndex(GroupIndex))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Group index %d out of range (NumGroups=%d)"), GroupIndex, Chooser->Groups.Num()));
			return false;
		}
		return true;
	}

	// Validate a list of row indices, returning them de-duplicated and sorted
	bool CheckRows(const UChooserTable* Chooser, TConstArrayView<int32> RowIndices, TArray<int32>& OutRows, const TCHAR* Function)
	{
		OutRows.Reset();
		for (int32 RowIndex : RowIndices)
		{
			if (!CheckRow(Chooser, RowIndex, Function))
			{
				return false;
			}
			OutRows.AddUnique(RowIndex);
		}
		OutRows.Sort();
		return true;
	}

	bool IsRandomizeColumn(const FInstancedStruct& ColumnData)
	{
		const FChooserColumnBase* Column = ColumnData.GetPtr<FChooserColumnBase>();
		return Column && Column->IsRandomizeColumn();
	}

	bool HasRandomizeColumn(const UChooserTable* Chooser)
	{
		// randomize columns are always last
		return !Chooser->ColumnsStructs.IsEmpty() && IsRandomizeColumn(Chooser->ColumnsStructs.Last());
	}

	const UScriptStruct* FindType(const UObject* Asset, const FString& TypeName, const UScriptStruct* RequiredBase, const TCHAR* Function)
	{
		FString Error;
		const UScriptStruct* Type = TableEditing::FindStructType(TypeName, RequiredBase, Error);
		if (!Type)
		{
			Warn(Asset, Function, Error);
		}
		return Type;
	}

	// Create a result struct of the given type, for a new row or fallback
	bool MakeResult(UChooserTable* Chooser, const FString& ResultType, FInstancedStruct& OutResult, const TCHAR* Function)
	{
		const EObjectChooserResultType ChooserResultType = Chooser->GetResultType();

		if (ResultType.TrimStartAndEnd().IsEmpty())
		{
			if (ChooserResultType != EObjectChooserResultType::NoPrimaryResult)
			{
				Warn(Chooser, Function, TEXT("A result type is required (see GetAvailableResultTypes)"));
				return false;
			}

			// Just construct a dummy result to make sure all rows always have "valid results"
			// You can't just leave a null result otherwise rows don't apply their output.
			OutResult.InitializeAs(FClassChooser::StaticStruct());
			OutResult.GetMutable<FClassChooser>().Class = UClass::StaticClass();
			return true;
		}

		const UScriptStruct* Type = FindType(Chooser, ResultType, FObjectChooserBase::StaticStruct(), Function);
		if (!Type)
		{
			return false;
		}

		// same restrictions as the editor's Add Row menu
		if (Type->HasMetaData("ResultType"))
		{
			const FString ResultTypeMeta = Type->GetMetaData("ResultType");
			if ((ResultTypeMeta == "Class" && ChooserResultType == EObjectChooserResultType::ObjectResult)
				|| (ResultTypeMeta == "Object" && ChooserResultType == EObjectChooserResultType::ClassResult))
			{
				Warn(Chooser, Function, FString::Printf(TEXT("Result type '%s' can only be used in choosers which return a %s"), *Type->GetName(), *ResultTypeMeta));
				return false;
			}
		}

		OutResult.InitializeAs(Type);
		return true;
	}

	FString GetStructProperty(const UObject* Asset, const FInstancedStruct& Struct, const FString& PropertyPath, const TCHAR* Function)
	{
		if (!Struct.IsValid())
		{
			Warn(Asset, Function, TEXT("Struct is empty, or has a type which is not loaded"));
			return FString();
		}

		FString Value, Error;
		if (!TableEditing::ExportPropertyPath(Struct.GetScriptStruct(), Struct.GetMemory(), PropertyPath, const_cast<UObject*>(Asset), Value, Error))
		{
			Warn(Asset, Function, Error);
		}
		return Value;
	}

	// Validates and sets a property.  BeforeWrite is called (to open the edit scope) only once the value is known to be valid.
	bool SetStructProperty(UObject* Asset, FInstancedStruct& Struct, const FString& PropertyPath, const FString& Value, const TCHAR* Function, TFunctionRef<void()> BeforeWrite)
	{
		if (!Struct.IsValid())
		{
			Warn(Asset, Function, TEXT("Struct is empty, or has a type which is not loaded"));
			return false;
		}

		FString Error;
		if (!TableEditing::ImportPropertyPath(Struct.GetScriptStruct(), Struct.GetMutableMemory(), PropertyPath, Asset, Value, Error, BeforeWrite))
		{
			Warn(Asset, Function, Error);
			return false;
		}
		return true;
	}

	// Finds the property binding inside a column input parameter struct
	FChooserPropertyBinding* FindPropertyBinding(FInstancedStruct& InputValue, const FStructProperty** OutBindingProperty = nullptr)
	{
		if (const UScriptStruct* InputType = InputValue.GetScriptStruct())
		{
			for (TFieldIterator<FStructProperty> It(InputType); It; ++It)
			{
				if (It->Struct->IsChildOf(FChooserPropertyBinding::StaticStruct()))
				{
					if (OutBindingProperty)
					{
						*OutBindingProperty = *It;
					}
					return It->ContainerPtrToValuePtr<FChooserPropertyBinding>(InputValue.GetMutableMemory());
				}
			}
		}
		return nullptr;
	}

	// Scope for an edit to a chooser table: opens a transaction, and on destruction keeps row data in sync, calls PostEditChange and refreshes editors.
	// Only create one once the edit is known to succeed.
	class FChooserEditScope
	{
	public:
		FChooserEditScope(UChooserTable* InChooser, const FText& Description)
			: Transaction(Description)
			, Chooser(InChooser)
		{
			Chooser->Modify(true);

			// edits to nested choosers can add nested objects to the root
			UChooserTable* RootChooser = Chooser->GetRootChooser();
			if (RootChooser != Chooser)
			{
				RootChooser->Modify(true);
			}
		}

		~FChooserEditScope()
		{
			TableEditing::SyncRowCounts(Chooser);
			Chooser->PostEditChange();

			UChooserTable* RootChooser = Chooser->GetRootChooser();
			RootChooser->ColumnsChanged.Broadcast();
			RootChooser->RowsChanged.Broadcast();
		}

	private:
		FScopedTransaction Transaction;
		UChooserTable* Chooser;
	};

	// Returns the signature object whose data the given signature (or chooser table) uses: the root chooser for nested choosers.
	// For edits, fails if that data is inherited from another Signature asset.
	UChooserSignature* GetSignatureOwner(UChooserSignature* Signature, bool bForEdit, const TCHAR* Function, bool bRequireLocalData = true)
	{
		if (!Signature)
		{
			Warn(nullptr, Function, TEXT("Signature is null"));
			return nullptr;
		}

		UChooserSignature* Owner = Signature;
		if (UChooserTable* Table = Cast<UChooserTable>(Signature))
		{
			if (bForEdit && Table->IsCookedData())
			{
				Warn(Table, Function, TEXT("Cooked choosers can't be edited"));
				return nullptr;
			}
			Owner = Table->GetRootChooser();
		}

		if (bForEdit && bRequireLocalData && !Owner->IsUsingLocalSignatureData())
		{
			Warn(Owner, Function, FString::Printf(TEXT("The signature is inherited from '%s'.  Edit that asset instead, or clear the reference with SetSignatureAsset."),
				*Owner->GetResolvedSignature()->GetPathName()));
			return nullptr;
		}

		return Owner;
	}

	// Scope for an edit to signature data
	class FSignatureEditScope
	{
	public:
		FSignatureEditScope(UChooserSignature* InSignature, const FText& Description)
			: Transaction(Description)
			, Signature(InSignature)
		{
			Signature->Modify(true);
		}

		~FSignatureEditScope()
		{
			// PostEditChange with no property diffs the signature, then recompiles and broadcasts whatever changed
			Signature->PostEditChange();
			if (UChooserTable* Table = Cast<UChooserTable>(Signature))
			{
				Table->ColumnsChanged.Broadcast();
				Table->RowsChanged.Broadcast();
			}
		}

	private:
		FScopedTransaction Transaction;
		UChooserSignature* Signature;
	};

	// Validates a cell, and adds it to PropertyBag (without modifying anything).  Returns the property name in the bag, or NAME_None on failure.
	FName AddCellToPropertyBag(UChooserTable* Chooser, FChooserColumnBase& Column, int32 ColumnIndex, int32 RowIndex, FInstancedPropertyBag& PropertyBag, const TCHAR* Function)
	{
		if (RowIndex == ChooserColumn_SpecialIndex_Fallback)
		{
			if (!Column.HasOutputs())
			{
				Warn(Chooser, Function, FString::Printf(TEXT("Column %d is not an output column, so has no fallback value"), ColumnIndex));
				return NAME_None;
			}
		}
		else if (!CheckRow(Chooser, RowIndex, Function))
		{
			return NAME_None;
		}

		if (Column.HasPrimaryInput() && Column.GetInputBaseType())
		{
			const FInstancedStruct* InputValue = Column.GetInputValuePtr();
			if (!InputValue || !InputValue->IsValid())
			{
				Warn(Chooser, Function, FString::Printf(TEXT("Column %d has no valid input (it may be defined in a plugin which is not loaded)"), ColumnIndex));
				return NAME_None;
			}
		}

		if (!TableEditing::HasRowData(Chooser->ColumnsStructs[ColumnIndex], RowIndex))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Column %d's cell data is out of sync with the rows (it will be fixed by any edit to the chooser, or by opening it in the editor)"), ColumnIndex));
			return NAME_None;
		}

		Column.AddToDetails(PropertyBag, ColumnIndex, RowIndex);

		const FName PropertyName("RowData", ColumnIndex);
		if (!PropertyBag.FindPropertyDescByName(PropertyName))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Column %d (%s) does not expose a value for this cell"), ColumnIndex, *Chooser->ColumnsStructs[ColumnIndex].GetScriptStruct()->GetName()));
			return NAME_None;
		}
		return PropertyName;
	}

	FString GetCellValueInternal(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex, bool bGetType, const TCHAR* Function)
	{
		FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, Function);
		if (!Column)
		{
			return FString();
		}

		FInstancedPropertyBag PropertyBag;
		const FName PropertyName = AddCellToPropertyBag(Chooser, *Column, ColumnIndex, RowIndex, PropertyBag, Function);
		if (PropertyName.IsNone())
		{
			return FString();
		}

		if (bGetType)
		{
			const FPropertyBagPropertyDesc* Desc = PropertyBag.FindPropertyDescByName(PropertyName);
			return Desc->CachedProperty ? Desc->CachedProperty->GetCPPType() : FString();
		}

		TValueOrError<FString, EPropertyBagResult> Result = PropertyBag.GetValueSerializedString(PropertyName);
		if (!Result.IsValid())
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Failed to read cell value for column %d"), ColumnIndex));
			return FString();
		}
		return Result.StealValue();
	}

	bool SetCellValueInternal(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex, const FString& Value, const TCHAR* Function)
	{
		FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, Function);
		if (!Column)
		{
			return false;
		}

		// parse the value in to the property bag before touching the chooser
		FInstancedPropertyBag PropertyBag;
		const FName PropertyName = AddCellToPropertyBag(Chooser, *Column, ColumnIndex, RowIndex, PropertyBag, Function);
		if (PropertyName.IsNone())
		{
			return false;
		}

		if (PropertyBag.SetValueSerializedString(PropertyName, Value) != EPropertyBagResult::Success)
		{
			const FPropertyBagPropertyDesc* Desc = PropertyBag.FindPropertyDescByName(PropertyName);
			Warn(Chooser, Function, FString::Printf(TEXT("Failed to parse '%s' as a cell value of type %s"), *Value,
				Desc->CachedProperty ? *Desc->CachedProperty->GetCPPType() : TEXT("Unknown")));
			return false;
		}

		FChooserEditScope Edit(Chooser, LOCTEXT("Set Cell Value", "Set Cell Value"));
		Column->SetFromDetails(PropertyBag, ColumnIndex, RowIndex);
		return true;
	}

	// Auto populate all columns' cells for a row (or the fallback), from the row's result.  Call inside an edit scope.
	void AutoPopulateRowInternal(UChooserTable* Chooser, int32 RowIndex)
	{
		TableEditing::SyncRowCounts(Chooser);

		const FInstancedStruct& Result = RowIndex == ChooserColumn_SpecialIndex_Fallback ? Chooser->FallbackResult : Chooser->ResultsStructs[RowIndex];
		if (const FObjectChooserBase* ResultPtr = Result.GetPtr<FObjectChooserBase>())
		{
			UObject* ReferencedObject = ResultPtr->GetReferencedObject();
			for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
			{
				if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
				{
					Column->AutoPopulate(RowIndex, ReferencedObject);
				}
			}
		}
	}

	// Auto populate all of a column's cells (and fallback).  Call inside an edit scope.
	void AutoPopulateColumnInternal(UChooserTable* Chooser, FChooserColumnBase& Column)
	{
		TableEditing::SyncRowCounts(Chooser);

		if (Column.AutoPopulates())
		{
			for (int32 RowIndex = 0; RowIndex < Chooser->ResultsStructs.Num(); RowIndex++)
			{
				const FObjectChooserBase* Result = Chooser->ResultsStructs[RowIndex].GetPtr<FObjectChooserBase>();
				Column.AutoPopulate(RowIndex, Result ? Result->GetReferencedObject() : nullptr);
			}
			const FObjectChooserBase* FallbackResult = Chooser->FallbackResult.GetPtr<FObjectChooserBase>();
			Column.AutoPopulate(ChooserColumn_SpecialIndex_Fallback, FallbackResult ? FallbackResult->GetReferencedObject() : nullptr);
		}
	}

	UObject* FindNestedObject(UChooserTable* Chooser, UObject* NestedObject, const TCHAR* Function)
	{
		UChooserTable* RootChooser = Chooser->GetRootChooser();
		if (!NestedObject || !RootChooser->NestedObjects.Contains(NestedObject))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("'%s' is not a nested object of this chooser"), NestedObject ? *NestedObject->GetPathName() : TEXT("None")));
			return nullptr;
		}
		return NestedObject;
	}
}

using namespace UE::ChooserEditor;
using namespace UE::ChooserEditor::ScriptingPrivate;

// ---- Type discovery ----

TArray<FString> UChooserTableEditorLibrary::GetAvailableColumnTypes()
{
	return TableEditing::GetAvailableTypes(FChooserColumnBase::StaticStruct());
}

TArray<FString> UChooserTableEditorLibrary::GetAvailableResultTypes()
{
	return TableEditing::GetAvailableTypes(FObjectChooserBase::StaticStruct());
}

TArray<FString> UChooserTableEditorLibrary::GetAvailableParameterTypes()
{
	return TableEditing::GetAvailableTypes(FContextObjectTypeBase::StaticStruct());
}

TArray<FString> UChooserTableEditorLibrary::GetAvailableColumnInputTypes(UChooserTable* Chooser, int32 ColumnIndex)
{
	if (FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("GetAvailableColumnInputTypes")))
	{
		return TableEditing::GetAvailableTypes(Column->GetInputBaseType());
	}
	return {};
}

// ---- Signature ----

UChooserSignature* UChooserTableEditorLibrary::GetSignatureAsset(UChooserSignature* Signature)
{
	if (UChooserSignature* Owner = GetSignatureOwner(Signature, false, TEXT("GetSignatureAsset")))
	{
		return Owner->Signature;
	}
	return nullptr;
}

bool UChooserTableEditorLibrary::SetSignatureAsset(UChooserSignature* Signature, UChooserSignature* SignatureAsset)
{
	static const TCHAR* Function = TEXT("SetSignatureAsset");

	UChooserSignature* Owner = GetSignatureOwner(Signature, true, Function, false);
	if (!Owner)
	{
		return false;
	}
	if (Owner->Signature == SignatureAsset)
	{
		return true;
	}
	if (SignatureAsset)
	{
		if (!Owner->SupportsSignatureAsset())
		{
			Warn(Owner, Function, TEXT("This asset doesn't support inheriting its signature from a Signature asset"));
			return false;
		}
		if (Cast<UChooserTable>(SignatureAsset))
		{
			Warn(Owner, Function, TEXT("Chooser Tables can't be used as Signature assets, use a Chooser Signature asset"));
			return false;
		}
		if (UE::Chooser::WouldSignatureReferenceCreateCycle(Owner, SignatureAsset))
		{
			Warn(Owner, Function, FString::Printf(TEXT("Referencing '%s' would create a circular reference"), *SignatureAsset->GetPathName()));
			return false;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("Set Signature Asset", "Set Signature Asset"));
	Owner->Modify(true);
	Owner->Signature = SignatureAsset;

	// notify as an edit of the Signature property, so the signature subscriptions are updated and everything which depends on it is recompiled
	FPropertyChangedEvent PropertyChangedEvent(FindFProperty<FProperty>(UChooserSignature::StaticClass(), GET_MEMBER_NAME_CHECKED(UChooserSignature, Signature)));
	Owner->PostEditChangeProperty(PropertyChangedEvent);

	if (UChooserTable* Table = Cast<UChooserTable>(Owner))
	{
		Table->ColumnsChanged.Broadcast();
		Table->RowsChanged.Broadcast();
	}
	return true;
}

FString UChooserTableEditorLibrary::GetResultType(UChooserSignature* Signature)
{
	if (UChooserSignature* Owner = GetSignatureOwner(Signature, false, TEXT("GetResultType")))
	{
		return StaticEnum<EObjectChooserResultType>()->GetNameStringByValue(static_cast<int64>(Owner->GetResultType()));
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetResultType(UChooserSignature* Signature, const FString& ResultType)
{
	UChooserSignature* Owner = GetSignatureOwner(Signature, true, TEXT("SetResultType"));
	if (!Owner)
	{
		return false;
	}

	const UEnum* Enum = StaticEnum<EObjectChooserResultType>();
	const int64 Value = Enum->GetValueByNameString(ResultType);
	if (Value == INDEX_NONE)
	{
		Warn(Owner, TEXT("SetResultType"), FString::Printf(TEXT("Invalid result type '%s', must be ObjectResult, ClassResult, or NoPrimaryResult"), *ResultType));
		return false;
	}

	FSignatureEditScope Edit(Owner, LOCTEXT("Set Result Type", "Set Result Type"));
	Owner->ResultType = static_cast<EObjectChooserResultType>(Value);
	return true;
}

UClass* UChooserTableEditorLibrary::GetResultClass(UChooserSignature* Signature)
{
	if (UChooserSignature* Owner = GetSignatureOwner(Signature, false, TEXT("GetResultClass")))
	{
		return Owner->GetOutputObjectType();
	}
	return nullptr;
}

bool UChooserTableEditorLibrary::SetResultClass(UChooserSignature* Signature, UClass* ResultClass)
{
	UChooserSignature* Owner = GetSignatureOwner(Signature, true, TEXT("SetResultClass"));
	if (!Owner)
	{
		return false;
	}

	FSignatureEditScope Edit(Owner, LOCTEXT("Set Result Class", "Set Result Class"));
	Owner->OutputObjectType = ResultClass;
	return true;
}

int32 UChooserTableEditorLibrary::GetNumParameters(UChooserSignature* Signature)
{
	if (UChooserSignature* Owner = GetSignatureOwner(Signature, false, TEXT("GetNumParameters")))
	{
		return Owner->GetContextData().Num();
	}
	return 0;
}

int32 UChooserTableEditorLibrary::AddParameter(UChooserSignature* Signature, const FString& ParameterType)
{
	UChooserSignature* Owner = GetSignatureOwner(Signature, true, TEXT("AddParameter"));
	if (!Owner)
	{
		return INDEX_NONE;
	}

	const UScriptStruct* Type = FindType(Owner, ParameterType, FContextObjectTypeBase::StaticStruct(), TEXT("AddParameter"));
	if (!Type)
	{
		return INDEX_NONE;
	}

	FSignatureEditScope Edit(Owner, LOCTEXT("Add Parameter", "Add Parameter"));
	FInstancedStruct& NewParameter = Owner->ContextData.AddDefaulted_GetRef();
	NewParameter.InitializeAs(Type);
	return Owner->ContextData.Num() - 1;
}

bool UChooserTableEditorLibrary::RemoveParameter(UChooserSignature* Signature, int32 ParameterIndex)
{
	UChooserSignature* Owner = GetSignatureOwner(Signature, true, TEXT("RemoveParameter"));
	if (!Owner)
	{
		return false;
	}

	if (!Owner->ContextData.IsValidIndex(ParameterIndex))
	{
		Warn(Owner, TEXT("RemoveParameter"), FString::Printf(TEXT("Parameter index %d out of range (NumParameters=%d)"), ParameterIndex, Owner->ContextData.Num()));
		return false;
	}

	FSignatureEditScope Edit(Owner, LOCTEXT("Remove Parameter", "Remove Parameter"));
	Owner->ContextData.RemoveAt(ParameterIndex);
	return true;
}

FString UChooserTableEditorLibrary::GetParameterType(UChooserSignature* Signature, int32 ParameterIndex)
{
	if (UChooserSignature* Owner = GetSignatureOwner(Signature, false, TEXT("GetParameterType")))
	{
		TConstArrayView<FInstancedStruct> ContextData = Owner->GetContextData();
		if (ContextData.IsValidIndex(ParameterIndex))
		{
			const UScriptStruct* Type = ContextData[ParameterIndex].GetScriptStruct();
			return Type ? Type->GetPathName() : FString();
		}
		Warn(Owner, TEXT("GetParameterType"), FString::Printf(TEXT("Parameter index %d out of range (NumParameters=%d)"), ParameterIndex, ContextData.Num()));
	}
	return FString();
}

FString UChooserTableEditorLibrary::GetParameterProperty(UChooserSignature* Signature, int32 ParameterIndex, const FString& PropertyPath)
{
	if (UChooserSignature* Owner = GetSignatureOwner(Signature, false, TEXT("GetParameterProperty")))
	{
		TConstArrayView<FInstancedStruct> ContextData = Owner->GetContextData();
		if (ContextData.IsValidIndex(ParameterIndex))
		{
			return GetStructProperty(Owner, ContextData[ParameterIndex], PropertyPath, TEXT("GetParameterProperty"));
		}
		Warn(Owner, TEXT("GetParameterProperty"), FString::Printf(TEXT("Parameter index %d out of range (NumParameters=%d)"), ParameterIndex, ContextData.Num()));
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetParameterProperty(UChooserSignature* Signature, int32 ParameterIndex, const FString& PropertyPath, const FString& Value)
{
	UChooserSignature* Owner = GetSignatureOwner(Signature, true, TEXT("SetParameterProperty"));
	if (!Owner)
	{
		return false;
	}

	if (!Owner->ContextData.IsValidIndex(ParameterIndex))
	{
		Warn(Owner, TEXT("SetParameterProperty"), FString::Printf(TEXT("Parameter index %d out of range (NumParameters=%d)"), ParameterIndex, Owner->ContextData.Num()));
		return false;
	}

	TOptional<FSignatureEditScope> Edit;
	return SetStructProperty(Owner, Owner->ContextData[ParameterIndex], PropertyPath, Value, TEXT("SetParameterProperty"),
		[&Edit, Owner]() { Edit.Emplace(Owner, LOCTEXT("Set Parameter Property", "Set Parameter Property")); });
}

// ---- Columns ----

int32 UChooserTableEditorLibrary::GetNumColumns(UChooserTable* Chooser)
{
	return CheckChooser(Chooser, TEXT("GetNumColumns")) ? Chooser->ColumnsStructs.Num() : 0;
}

FString UChooserTableEditorLibrary::GetColumnType(UChooserTable* Chooser, int32 ColumnIndex)
{
	if (CheckChooser(Chooser, TEXT("GetColumnType")))
	{
		if (Chooser->ColumnsStructs.IsValidIndex(ColumnIndex))
		{
			// may be empty if the column's type is not loaded
			const UScriptStruct* Type = Chooser->ColumnsStructs[ColumnIndex].GetScriptStruct();
			return Type ? Type->GetPathName() : FString();
		}
		Warn(Chooser, TEXT("GetColumnType"), FString::Printf(TEXT("Column index %d out of range (NumColumns=%d)"), ColumnIndex, Chooser->ColumnsStructs.Num()));
	}
	return FString();
}

int32 UChooserTableEditorLibrary::AddColumn(UChooserTable* Chooser, const FString& ColumnType)
{
	if (!CheckChooser(Chooser, TEXT("AddColumn")))
	{
		return INDEX_NONE;
	}

	const UScriptStruct* Type = FindType(Chooser, ColumnType, FChooserColumnBase::StaticStruct(), TEXT("AddColumn"));
	if (!Type)
	{
		return INDEX_NONE;
	}

	FInstancedStruct NewColumn;
	NewColumn.InitializeAs(Type);
	if (IsRandomizeColumn(NewColumn) && HasRandomizeColumn(Chooser))
	{
		Warn(Chooser, TEXT("AddColumn"), TEXT("The chooser already has a randomize column"));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Add Column", "Add Column"));
	return TableEditing::AddColumn(Chooser, Type);
}

bool UChooserTableEditorLibrary::DeleteColumn(UChooserTable* Chooser, int32 ColumnIndex)
{
	if (!CheckChooser(Chooser, TEXT("DeleteColumn")))
	{
		return false;
	}
	if (!Chooser->ColumnsStructs.IsValidIndex(ColumnIndex))
	{
		Warn(Chooser, TEXT("DeleteColumn"), FString::Printf(TEXT("Column index %d out of range (NumColumns=%d)"), ColumnIndex, Chooser->ColumnsStructs.Num()));
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Delete Column", "Delete Column"));
	Chooser->ColumnsStructs.RemoveAt(ColumnIndex);
	return true;
}

int32 UChooserTableEditorLibrary::MoveColumn(UChooserTable* Chooser, int32 ColumnIndex, int32 NewIndex)
{
	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("MoveColumn"));
	if (!Column)
	{
		return INDEX_NONE;
	}
	if (Column->IsRandomizeColumn())
	{
		Warn(Chooser, TEXT("MoveColumn"), TEXT("Randomize columns must be the last column, and can't be moved"));
		return INDEX_NONE;
	}
	if (!Chooser->ColumnsStructs.IsValidIndex(NewIndex))
	{
		Warn(Chooser, TEXT("MoveColumn"), FString::Printf(TEXT("New column index %d out of range (NumColumns=%d)"), NewIndex, Chooser->ColumnsStructs.Num()));
		return INDEX_NONE;
	}
	if (NewIndex == ColumnIndex)
	{
		return ColumnIndex;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Move Column", "Move Column"));
	// TableEditing::MoveColumn takes an insertion index from before the column is removed
	return TableEditing::MoveColumn(Chooser, ColumnIndex, NewIndex > ColumnIndex ? NewIndex + 1 : NewIndex);
}

int32 UChooserTableEditorLibrary::DuplicateColumn(UChooserTable* Chooser, int32 ColumnIndex)
{
	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("DuplicateColumn"));
	if (!Column)
	{
		return INDEX_NONE;
	}
	if (Column->IsRandomizeColumn())
	{
		Warn(Chooser, TEXT("DuplicateColumn"), TEXT("A chooser can only have one randomize column"));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Duplicate Column", "Duplicate Column"));
	TableEditing::SyncRowCounts(Chooser);
	return TableEditing::DuplicateColumn(Chooser, ColumnIndex);
}

int32 UChooserTableEditorLibrary::CopyColumn(UChooserTable* Chooser, int32 ColumnIndex, UChooserTable* TargetChooser, int32 InsertIndex)
{
	static const TCHAR* Function = TEXT("CopyColumn");

	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, Function);
	if (!Column || !CheckChooser(TargetChooser, Function))
	{
		return INDEX_NONE;
	}
	if (Column->IsRandomizeColumn() && HasRandomizeColumn(TargetChooser))
	{
		Warn(TargetChooser, Function, TEXT("The target chooser already has a randomize column"));
		return INDEX_NONE;
	}
	if (InsertIndex == INDEX_NONE)
	{
		InsertIndex = TargetChooser->ColumnsStructs.Num();
	}
	else if (InsertIndex < 0 || InsertIndex > TargetChooser->ColumnsStructs.Num())
	{
		Warn(TargetChooser, Function, FString::Printf(TEXT("Insert index %d out of range (NumColumns=%d)"), InsertIndex, TargetChooser->ColumnsStructs.Num()));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(TargetChooser, LOCTEXT("Copy Column", "Copy Column"));
	TableEditing::SyncRowCounts(Chooser);
	UChooserTable* Clipboard = TableEditing::CopyColumnToClipboard(Chooser, ColumnIndex);
	return TableEditing::Paste(TargetChooser, Clipboard, 0, InsertIndex).FirstColumn;
}

bool UChooserTableEditorLibrary::IsColumnDisabled(UChooserTable* Chooser, int32 ColumnIndex)
{
	const FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("IsColumnDisabled"));
	return Column && Column->bDisabled;
}

bool UChooserTableEditorLibrary::SetColumnDisabled(UChooserTable* Chooser, int32 ColumnIndex, bool bDisabled)
{
	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("SetColumnDisabled"));
	if (!Column)
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Column Disabled", "Set Column Disabled"));
	Column->bDisabled = bDisabled;
	return true;
}

FString UChooserTableEditorLibrary::GetColumnInputType(UChooserTable* Chooser, int32 ColumnIndex)
{
	if (FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("GetColumnInputType")))
	{
		const UScriptStruct* Type = Column->GetInputType();
		return Type ? Type->GetPathName() : FString();
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetColumnInputType(UChooserTable* Chooser, int32 ColumnIndex, const FString& InputType)
{
	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("SetColumnInputType"));
	if (!Column)
	{
		return false;
	}

	const UScriptStruct* InputBaseType = Column->GetInputBaseType();
	if (!InputBaseType)
	{
		Warn(Chooser, TEXT("SetColumnInputType"), FString::Printf(TEXT("Column %d has no input"), ColumnIndex));
		return false;
	}

	const UScriptStruct* Type = FindType(Chooser, InputType, InputBaseType, TEXT("SetColumnInputType"));
	if (!Type)
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Column Input Type", "Set Column Input Type"));
	Column->SetInputType(Type);
	Column->InputValueChanged();
	return true;
}

bool UChooserTableEditorLibrary::SetColumnInputBinding(UChooserTable* Chooser, int32 ColumnIndex, int32 ParameterIndex, const TArray<FName>& PropertyChain)
{
	static const TCHAR* Function = TEXT("SetColumnInputBinding");

	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, Function);
	if (!Column)
	{
		return false;
	}

	FInstancedStruct* InputValue = Column->GetInputValuePtr();
	const FStructProperty* BindingProperty = nullptr;
	FChooserPropertyBinding* Binding = InputValue ? FindPropertyBinding(*InputValue, &BindingProperty) : nullptr;
	if (!Binding)
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Column %d's input (%s) does not have a property binding.  Use SetColumnInputType to change it to a property binding type first."),
			ColumnIndex, InputValue && InputValue->GetScriptStruct() ? *InputValue->GetScriptStruct()->GetName() : TEXT("None")));
		return false;
	}

	UChooserTable* ContextOwner = Chooser->GetContextOwner();
	TConstArrayView<FInstancedStruct> ContextData = ContextOwner->GetContextData();
	if (!ContextData.IsValidIndex(ParameterIndex))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Parameter index %d out of range (NumParameters=%d)"), ParameterIndex, ContextData.Num()));
		return false;
	}

	// SetPropertyBinding expects the first chain element to index only the class and struct parameters (as the binding menu lists them)
	int32 MenuParameterIndex = 0;
	for (int32 Index = 0; Index < ParameterIndex; Index++)
	{
		if (ContextData[Index].GetPtr<FContextObjectTypeClass>() || ContextData[Index].GetPtr<FContextObjectTypeStruct>())
		{
			MenuParameterIndex++;
		}
	}

	const UStruct* ContextType = nullptr;
	bool bContextIsStruct = false;
	if (const FContextObjectTypeClass* ClassParameter = ContextData[ParameterIndex].GetPtr<FContextObjectTypeClass>())
	{
		ContextType = ClassParameter->Class;
	}
	else if (const FContextObjectTypeStruct* StructParameter = ContextData[ParameterIndex].GetPtr<FContextObjectTypeStruct>())
	{
		ContextType = StructParameter->Struct;
		bContextIsStruct = true;
	}
	if (!ContextType)
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Parameter %d is not a class or struct parameter with a type assigned"), ParameterIndex));
		return false;
	}

	// apply the same rules as the editor's binding menu, from the binding property's metadata
	const TableEditing::FBindingFilter Filter(BindingProperty->GetMetaData(TEXT("BindingType")), BindingProperty->GetMetaData(TEXT("BindingAllowFunctions")).ToBool());
	TArray<FBindingChainElement> BindingChain;
	FString Error;
	if (!TableEditing::ResolveBindingChain(Filter, ContextType, bContextIsStruct, MenuParameterIndex, PropertyChain, BindingChain, Error))
	{
		Warn(Chooser, Function, Error);
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Column Input Binding", "Set Column Input Binding"));
	SPropertyAccessChainWidget::SetPropertyBinding(ContextOwner, BindingChain, *Binding);
	Column->InputValueChanged();
	return true;
}

bool UChooserTableEditorLibrary::GetColumnInputBinding(UChooserTable* Chooser, int32 ColumnIndex, int32& OutParameterIndex, TArray<FName>& OutPropertyChain)
{
	OutParameterIndex = INDEX_NONE;
	OutPropertyChain.Reset();

	if (FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("GetColumnInputBinding")))
	{
		FInstancedStruct* InputValue = Column->GetInputValuePtr();
		if (const FChooserPropertyBinding* Binding = InputValue ? FindPropertyBinding(*InputValue) : nullptr)
		{
			OutParameterIndex = Binding->ContextIndex;
			OutPropertyChain = Binding->PropertyBindingChain;
			return true;
		}
	}
	return false;
}

FString UChooserTableEditorLibrary::GetColumnProperty(UChooserTable* Chooser, int32 ColumnIndex, const FString& PropertyPath)
{
	if (GetColumn(Chooser, ColumnIndex, TEXT("GetColumnProperty")))
	{
		return GetStructProperty(Chooser, Chooser->ColumnsStructs[ColumnIndex], PropertyPath, TEXT("GetColumnProperty"));
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetColumnProperty(UChooserTable* Chooser, int32 ColumnIndex, const FString& PropertyPath, const FString& Value)
{
	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("SetColumnProperty"));
	if (!Column)
	{
		return false;
	}

	TOptional<FChooserEditScope> Edit;
	if (!SetStructProperty(Chooser, Chooser->ColumnsStructs[ColumnIndex], PropertyPath, Value, TEXT("SetColumnProperty"),
		[&Edit, Chooser]() { Edit.Emplace(Chooser, LOCTEXT("Set Column Property", "Set Column Property")); }))
	{
		return false;
	}

	if (PropertyPath.IsEmpty() || PropertyPath.StartsWith(TEXT("InputValue")))
	{
		Column->InputValueChanged();
	}
	return true;
}

bool UChooserTableEditorLibrary::AutoPopulateColumn(UChooserTable* Chooser, int32 ColumnIndex)
{
	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("AutoPopulateColumn"));
	if (!Column)
	{
		return false;
	}
	if (!Column->AutoPopulates())
	{
		Warn(Chooser, TEXT("AutoPopulateColumn"), FString::Printf(TEXT("Column %d does not support auto populate"), ColumnIndex));
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Autopopulate Column", "Autopopulate Column"));
	AutoPopulateColumnInternal(Chooser, *Column);
	return true;
}

// ---- Rows ----

int32 UChooserTableEditorLibrary::GetNumRows(UChooserTable* Chooser)
{
	return CheckChooser(Chooser, TEXT("GetNumRows")) ? Chooser->ResultsStructs.Num() : 0;
}

int32 UChooserTableEditorLibrary::AddRow(UChooserTable* Chooser, const FString& ResultType)
{
	if (!CheckChooser(Chooser, TEXT("AddRow")))
	{
		return INDEX_NONE;
	}
	return InsertRow(Chooser, Chooser->ResultsStructs.Num(), ResultType);
}

int32 UChooserTableEditorLibrary::InsertRow(UChooserTable* Chooser, int32 RowIndex, const FString& ResultType)
{
	if (!CheckChooser(Chooser, TEXT("InsertRow")))
	{
		return INDEX_NONE;
	}
	if (RowIndex < 0 || RowIndex > Chooser->ResultsStructs.Num())
	{
		Warn(Chooser, TEXT("InsertRow"), FString::Printf(TEXT("Row index %d out of range (NumRows=%d)"), RowIndex, Chooser->ResultsStructs.Num()));
		return INDEX_NONE;
	}

	FInstancedStruct NewResult;
	if (!MakeResult(Chooser, ResultType, NewResult, TEXT("InsertRow")))
	{
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Add Row", "Add Row"));
	TableEditing::InsertRow(Chooser, RowIndex, MoveTemp(NewResult));
	TableEditing::ShiftGroupsForInsertedRows(Chooser, RowIndex, 1, false);
	return RowIndex;
}

bool UChooserTableEditorLibrary::DeleteRows(UChooserTable* Chooser, const TArray<int32>& RowIndices)
{
	TArray<int32> Rows;
	if (!CheckChooser(Chooser, TEXT("DeleteRows")) || !CheckRows(Chooser, RowIndices, Rows, TEXT("DeleteRows")))
	{
		return false;
	}
	if (Rows.IsEmpty())
	{
		return true;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Delete Rows", "Delete Rows"));
	TableEditing::SyncRowCounts(Chooser);
	TableEditing::DeleteRows(Chooser, Rows);
	return true;
}

bool UChooserTableEditorLibrary::MoveRow(UChooserTable* Chooser, int32 RowIndex, int32 NewIndex)
{
	if (!CheckChooser(Chooser, TEXT("MoveRow")) || !CheckRow(Chooser, RowIndex, TEXT("MoveRow")) || !CheckRow(Chooser, NewIndex, TEXT("MoveRow")))
	{
		return false;
	}
	if (RowIndex == NewIndex)
	{
		return true;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Move Row", "Move Row"));
	// TableEditing::MoveRows takes an insertion index from before the move
	TableEditing::MoveRows(Chooser, { RowIndex }, NewIndex > RowIndex ? NewIndex + 1 : NewIndex);
	return true;
}

int32 UChooserTableEditorLibrary::MoveRows(UChooserTable* Chooser, const TArray<int32>& RowIndices, int32 TargetIndex)
{
	TArray<int32> Rows;
	if (!CheckChooser(Chooser, TEXT("MoveRows")) || !CheckRows(Chooser, RowIndices, Rows, TEXT("MoveRows")))
	{
		return INDEX_NONE;
	}
	if (Rows.IsEmpty())
	{
		Warn(Chooser, TEXT("MoveRows"), TEXT("No rows to move"));
		return INDEX_NONE;
	}
	if (TargetIndex < 0 || TargetIndex > Chooser->ResultsStructs.Num())
	{
		Warn(Chooser, TEXT("MoveRows"), FString::Printf(TEXT("Target index %d out of range (NumRows=%d)"), TargetIndex, Chooser->ResultsStructs.Num()));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Move Rows", "Move Rows"));
	return TableEditing::MoveRows(Chooser, Rows, TargetIndex);
}

int32 UChooserTableEditorLibrary::DuplicateRows(UChooserTable* Chooser, const TArray<int32>& RowIndices)
{
	TArray<int32> Rows;
	if (!CheckChooser(Chooser, TEXT("DuplicateRows")) || !CheckRows(Chooser, RowIndices, Rows, TEXT("DuplicateRows")))
	{
		return INDEX_NONE;
	}
	if (Rows.IsEmpty())
	{
		Warn(Chooser, TEXT("DuplicateRows"), TEXT("No rows to duplicate"));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Duplicate Rows", "Duplicate Rows"));
	TableEditing::SyncRowCounts(Chooser);

	const int32 InsertIndex = Rows.Last() + 1;

	TableEditing::FDuplicatedChoosers DuplicatedChoosers;
	TArray<FInstancedStruct> NewResults;
	TArray<bool> NewDisabledRows;
	for (int32 RowIndex : Rows)
	{
		FInstancedStruct& NewResult = NewResults.Add_GetRef(Chooser->ResultsStructs[RowIndex]);
		if (FNestedChooser* NestedChooser = NewResult.GetMutablePtr<FNestedChooser>())
		{
			if (NestedChooser->Chooser)
			{
				NestedChooser->Chooser = TableEditing::DuplicateNestedChooser(NestedChooser->Chooser, Chooser, DuplicatedChoosers);
			}
		}
		NewDisabledRows.Add(Chooser->DisabledRows[RowIndex]);
	}

	Chooser->ResultsStructs.Insert(MoveTemp(NewResults), InsertIndex);
	Chooser->DisabledRows.Insert(MoveTemp(NewDisabledRows), InsertIndex);

	for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
	{
		if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
		{
			Column->InsertRows(InsertIndex, Rows.Num());
			// source rows are all before InsertIndex, so their indices are unchanged
			for (int32 Index = 0; Index < Rows.Num(); Index++)
			{
				Column->CopyRow(*Column, Rows[Index], InsertIndex + Index);
			}
		}
	}
	TableEditing::ShiftGroupsForInsertedRows(Chooser, InsertIndex, Rows.Num(), true);

	return InsertIndex;
}

int32 UChooserTableEditorLibrary::CopyRows(UChooserTable* Chooser, const TArray<int32>& RowIndices, UChooserTable* TargetChooser, int32 InsertIndex, bool bIncludeFallback)
{
	static const TCHAR* Function = TEXT("CopyRows");

	TArray<int32> Rows;
	if (!CheckChooser(Chooser, Function) || !CheckChooser(TargetChooser, Function) || !CheckRows(Chooser, RowIndices, Rows, Function))
	{
		return INDEX_NONE;
	}
	if (Rows.IsEmpty())
	{
		Warn(Chooser, Function, TEXT("No rows to copy"));
		return INDEX_NONE;
	}
	if (bIncludeFallback && !Chooser->FallbackResult.IsValid())
	{
		Warn(Chooser, Function, TEXT("The chooser has no fallback result to copy"));
		return INDEX_NONE;
	}
	if (InsertIndex == INDEX_NONE)
	{
		InsertIndex = TargetChooser->ResultsStructs.Num();
	}
	else if (InsertIndex < 0 || InsertIndex > TargetChooser->ResultsStructs.Num())
	{
		Warn(TargetChooser, Function, FString::Printf(TEXT("Insert index %d out of range (NumRows=%d)"), InsertIndex, TargetChooser->ResultsStructs.Num()));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(TargetChooser, LOCTEXT("Copy Rows", "Copy Rows"));
	TableEditing::SyncRowCounts(Chooser);

	TArray<int32> RowsToCopy = Rows;
	if (bIncludeFallback)
	{
		RowsToCopy.Add(ChooserColumn_SpecialIndex_Fallback);
	}
	UChooserTable* Clipboard = TableEditing::CopyRowsToClipboard(Chooser, RowsToCopy);
	return TableEditing::Paste(TargetChooser, Clipboard, InsertIndex, 0).FirstRow;
}

bool UChooserTableEditorLibrary::IsRowDisabled(UChooserTable* Chooser, int32 RowIndex)
{
	return CheckChooser(Chooser, TEXT("IsRowDisabled")) && CheckRow(Chooser, RowIndex, TEXT("IsRowDisabled")) && Chooser->IsRowDisabled(RowIndex);
}

bool UChooserTableEditorLibrary::SetRowDisabled(UChooserTable* Chooser, int32 RowIndex, bool bDisabled)
{
	if (!CheckChooser(Chooser, TEXT("SetRowDisabled")) || !CheckRow(Chooser, RowIndex, TEXT("SetRowDisabled")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Row Disabled", "Set Row Disabled"));
	TableEditing::SyncRowCounts(Chooser);
	Chooser->DisabledRows[RowIndex] = bDisabled;
	return true;
}

int32 UChooserTableEditorLibrary::GetNumGroups(UChooserTable* Chooser)
{
	return CheckChooser(Chooser, TEXT("GetNumGroups")) ? Chooser->Groups.Num() : 0;
}

int32 UChooserTableEditorLibrary::AddGroup(UChooserTable* Chooser, int32 RowIndex, const FString& GroupName)
{
	if (!CheckChooser(Chooser, TEXT("AddGroup")))
	{
		return INDEX_NONE;
	}
	if (RowIndex < 0 || RowIndex > Chooser->ResultsStructs.Num())
	{
		Warn(Chooser, TEXT("AddGroup"), FString::Printf(TEXT("Row index %d out of range (NumRows=%d)"), RowIndex, Chooser->ResultsStructs.Num()));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Add Group", "Add Group"));
	return TableEditing::AddGroup(Chooser, RowIndex, GroupName);
}

bool UChooserTableEditorLibrary::DeleteGroup(UChooserTable* Chooser, int32 GroupIndex)
{
	if (!CheckChooser(Chooser, TEXT("DeleteGroup")) || !CheckGroup(Chooser, GroupIndex, TEXT("DeleteGroup")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Delete Group", "Delete Group"));
	return TableEditing::DeleteGroup(Chooser, GroupIndex);
}

FString UChooserTableEditorLibrary::GetGroupName(UChooserTable* Chooser, int32 GroupIndex)
{
	if (CheckChooser(Chooser, TEXT("GetGroupName")) && CheckGroup(Chooser, GroupIndex, TEXT("GetGroupName")))
	{
		return Chooser->Groups[GroupIndex].GroupName;
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetGroupName(UChooserTable* Chooser, int32 GroupIndex, const FString& GroupName)
{
	if (!CheckChooser(Chooser, TEXT("SetGroupName")) || !CheckGroup(Chooser, GroupIndex, TEXT("SetGroupName")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Rename Group", "Rename Group"));
	Chooser->Groups[GroupIndex].GroupName = GroupName;
	return true;
}

bool UChooserTableEditorLibrary::IsGroupExpanded(UChooserTable* Chooser, int32 GroupIndex)
{
	if (CheckChooser(Chooser, TEXT("IsGroupExpanded")) && CheckGroup(Chooser, GroupIndex, TEXT("IsGroupExpanded")))
	{
		return Chooser->Groups[GroupIndex].bExpanded;
	}
	return false;
}

bool UChooserTableEditorLibrary::SetGroupExpanded(UChooserTable* Chooser, int32 GroupIndex, bool bExpanded)
{
	if (!CheckChooser(Chooser, TEXT("SetGroupExpanded")) || !CheckGroup(Chooser, GroupIndex, TEXT("SetGroupExpanded")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, bExpanded ? LOCTEXT("Expand Group", "Expand Group") : LOCTEXT("Collapse Group", "Collapse Group"));
	Chooser->Groups[GroupIndex].bExpanded = bExpanded;
	return true;
}

int32 UChooserTableEditorLibrary::GetGroupRowIndex(UChooserTable* Chooser, int32 GroupIndex)
{
	if (CheckChooser(Chooser, TEXT("GetGroupRowIndex")) && CheckGroup(Chooser, GroupIndex, TEXT("GetGroupRowIndex")))
	{
		return Chooser->Groups[GroupIndex].RowIndex;
	}
	return INDEX_NONE;
}

int32 UChooserTableEditorLibrary::SetGroupRowIndex(UChooserTable* Chooser, int32 GroupIndex, int32 RowIndex)
{
	static const TCHAR* Function = TEXT("SetGroupRowIndex");
	if (!CheckChooser(Chooser, Function) || !CheckGroup(Chooser, GroupIndex, Function))
	{
		return INDEX_NONE;
	}
	if (RowIndex < 0 || RowIndex > Chooser->ResultsStructs.Num())
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Row index %d out of range (NumRows=%d)"), RowIndex, Chooser->ResultsStructs.Num()));
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Group Row", "Set Group Row"));
	return TableEditing::SetGroupRowIndex(Chooser, GroupIndex, RowIndex);
}

int32 UChooserTableEditorLibrary::AddRowToGroup(UChooserTable* Chooser, int32 GroupIndex, const FString& ResultType)
{
	if (!CheckChooser(Chooser, TEXT("AddRowToGroup")) || !CheckGroup(Chooser, GroupIndex, TEXT("AddRowToGroup")))
	{
		return INDEX_NONE;
	}

	FInstancedStruct NewResult;
	if (!MakeResult(Chooser, ResultType, NewResult, TEXT("AddRowToGroup")))
	{
		return INDEX_NONE;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Add Row", "Add Row"));
	return TableEditing::AddRowToGroup(Chooser, GroupIndex, MoveTemp(NewResult));
}

TArray<int32> UChooserTableEditorLibrary::GetGroupRows(UChooserTable* Chooser, int32 GroupIndex)
{
	TArray<int32> Rows;
	if (CheckChooser(Chooser, TEXT("GetGroupRows")) && CheckGroup(Chooser, GroupIndex, TEXT("GetGroupRows")))
	{
		int32 FirstRow, EndRow;
		TableEditing::GetGroupRowRange(Chooser, GroupIndex, FirstRow, EndRow);
		for (int32 RowIndex = FirstRow; RowIndex < EndRow; RowIndex++)
		{
			Rows.Add(RowIndex);
		}
	}
	return Rows;
}

int32 UChooserTableEditorLibrary::GetRowGroup(UChooserTable* Chooser, int32 RowIndex)
{
	if (CheckChooser(Chooser, TEXT("GetRowGroup")) && CheckRow(Chooser, RowIndex, TEXT("GetRowGroup")))
	{
		return TableEditing::FindGroupForRow(Chooser, RowIndex);
	}
	return INDEX_NONE;
}

FString UChooserTableEditorLibrary::GetRowResultType(UChooserTable* Chooser, int32 RowIndex)
{
	if (CheckChooser(Chooser, TEXT("GetRowResultType")) && CheckRow(Chooser, RowIndex, TEXT("GetRowResultType")))
	{
		const UScriptStruct* Type = Chooser->ResultsStructs[RowIndex].GetScriptStruct();
		return Type ? Type->GetPathName() : FString();
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetRowResultType(UChooserTable* Chooser, int32 RowIndex, const FString& ResultType)
{
	if (!CheckChooser(Chooser, TEXT("SetRowResultType")) || !CheckRow(Chooser, RowIndex, TEXT("SetRowResultType")))
	{
		return false;
	}

	FInstancedStruct NewResult;
	if (!MakeResult(Chooser, ResultType, NewResult, TEXT("SetRowResultType")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Row Result Type", "Set Row Result Type"));
	Chooser->ResultsStructs[RowIndex] = MoveTemp(NewResult);
	// the editor auto populates a row when its result changes
	AutoPopulateRowInternal(Chooser, RowIndex);
	return true;
}

FString UChooserTableEditorLibrary::GetRowResultProperty(UChooserTable* Chooser, int32 RowIndex, const FString& PropertyPath)
{
	if (CheckChooser(Chooser, TEXT("GetRowResultProperty")) && CheckRow(Chooser, RowIndex, TEXT("GetRowResultProperty")))
	{
		return GetStructProperty(Chooser, Chooser->ResultsStructs[RowIndex], PropertyPath, TEXT("GetRowResultProperty"));
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetRowResultProperty(UChooserTable* Chooser, int32 RowIndex, const FString& PropertyPath, const FString& Value)
{
	if (!CheckChooser(Chooser, TEXT("SetRowResultProperty")) || !CheckRow(Chooser, RowIndex, TEXT("SetRowResultProperty")))
	{
		return false;
	}

	TOptional<FChooserEditScope> Edit;
	if (!SetStructProperty(Chooser, Chooser->ResultsStructs[RowIndex], PropertyPath, Value, TEXT("SetRowResultProperty"),
		[&Edit, Chooser]() { Edit.Emplace(Chooser, LOCTEXT("Set Row Result Property", "Set Row Result Property")); }))
	{
		return false;
	}

	// the editor auto populates a row when its result changes
	AutoPopulateRowInternal(Chooser, RowIndex);
	return true;
}

bool UChooserTableEditorLibrary::AutoPopulateRows(UChooserTable* Chooser, const TArray<int32>& RowIndices, bool bIncludeFallback)
{
	TArray<int32> Rows;
	if (!CheckChooser(Chooser, TEXT("AutoPopulateRows")) || !CheckRows(Chooser, RowIndices, Rows, TEXT("AutoPopulateRows")))
	{
		return false;
	}
	if (Rows.IsEmpty() && !bIncludeFallback)
	{
		return true;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Auto Populate Rows", "Auto Populate Rows"));
	for (int32 RowIndex : Rows)
	{
		AutoPopulateRowInternal(Chooser, RowIndex);
	}
	if (bIncludeFallback)
	{
		AutoPopulateRowInternal(Chooser, ChooserColumn_SpecialIndex_Fallback);
	}
	return true;
}

bool UChooserTableEditorLibrary::AutoPopulateAll(UChooserTable* Chooser)
{
	if (!CheckChooser(Chooser, TEXT("AutoPopulateAll")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Auto Populate All", "Auto Populate All"));
	for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
	{
		if (FChooserColumnBase* Column = ColumnData.GetMutablePtr<FChooserColumnBase>())
		{
			AutoPopulateColumnInternal(Chooser, *Column);
		}
	}
	return true;
}

// ---- Cells ----

FString UChooserTableEditorLibrary::GetCellValue(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex)
{
	return GetCellValueInternal(Chooser, ColumnIndex, RowIndex, false, TEXT("GetCellValue"));
}

bool UChooserTableEditorLibrary::SetCellValue(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex, const FString& Value)
{
	return SetCellValueInternal(Chooser, ColumnIndex, RowIndex, Value, TEXT("SetCellValue"));
}

FString UChooserTableEditorLibrary::GetCellValueType(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex)
{
	return GetCellValueInternal(Chooser, ColumnIndex, RowIndex, true, TEXT("GetCellValueType"));
}

// ---- Fallback ----

bool UChooserTableEditorLibrary::HasFallback(UChooserTable* Chooser)
{
	return CheckChooser(Chooser, TEXT("HasFallback")) && Chooser->FallbackResult.IsValid();
}

bool UChooserTableEditorLibrary::SetFallbackResultType(UChooserTable* Chooser, const FString& ResultType)
{
	if (!CheckChooser(Chooser, TEXT("SetFallbackResultType")))
	{
		return false;
	}

	FInstancedStruct NewResult;
	if (!MakeResult(Chooser, ResultType, NewResult, TEXT("SetFallbackResultType")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Set Fallback Result", "Set Fallback Result"));
	Chooser->FallbackResult = MoveTemp(NewResult);
	AutoPopulateRowInternal(Chooser, ChooserColumn_SpecialIndex_Fallback);
	return true;
}

bool UChooserTableEditorLibrary::RemoveFallback(UChooserTable* Chooser)
{
	if (!CheckChooser(Chooser, TEXT("RemoveFallback")))
	{
		return false;
	}
	if (!Chooser->FallbackResult.IsValid())
	{
		Warn(Chooser, TEXT("RemoveFallback"), TEXT("The chooser has no fallback result"));
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Remove Fallback", "Remove Fallback"));
	TableEditing::DeleteRows(Chooser, { static_cast<int32>(ChooserColumn_SpecialIndex_Fallback) });
	return true;
}

FString UChooserTableEditorLibrary::GetFallbackResultType(UChooserTable* Chooser)
{
	if (CheckChooser(Chooser, TEXT("GetFallbackResultType")))
	{
		const UScriptStruct* Type = Chooser->FallbackResult.GetScriptStruct();
		return Type ? Type->GetPathName() : FString();
	}
	return FString();
}

FString UChooserTableEditorLibrary::GetFallbackResultProperty(UChooserTable* Chooser, const FString& PropertyPath)
{
	if (CheckChooser(Chooser, TEXT("GetFallbackResultProperty")))
	{
		return GetStructProperty(Chooser, Chooser->FallbackResult, PropertyPath, TEXT("GetFallbackResultProperty"));
	}
	return FString();
}

bool UChooserTableEditorLibrary::SetFallbackResultProperty(UChooserTable* Chooser, const FString& PropertyPath, const FString& Value)
{
	if (!CheckChooser(Chooser, TEXT("SetFallbackResultProperty")))
	{
		return false;
	}

	TOptional<FChooserEditScope> Edit;
	if (!SetStructProperty(Chooser, Chooser->FallbackResult, PropertyPath, Value, TEXT("SetFallbackResultProperty"),
		[&Edit, Chooser]() { Edit.Emplace(Chooser, LOCTEXT("Set Fallback Result Property", "Set Fallback Result Property")); }))
	{
		return false;
	}

	AutoPopulateRowInternal(Chooser, ChooserColumn_SpecialIndex_Fallback);
	return true;
}

FString UChooserTableEditorLibrary::GetFallbackCellValue(UChooserTable* Chooser, int32 ColumnIndex)
{
	return GetCellValueInternal(Chooser, ColumnIndex, ChooserColumn_SpecialIndex_Fallback, false, TEXT("GetFallbackCellValue"));
}

bool UChooserTableEditorLibrary::SetFallbackCellValue(UChooserTable* Chooser, int32 ColumnIndex, const FString& Value)
{
	return SetCellValueInternal(Chooser, ColumnIndex, ChooserColumn_SpecialIndex_Fallback, Value, TEXT("SetFallbackCellValue"));
}

// ---- Nested choosers and objects ----

UChooserTable* UChooserTableEditorLibrary::CreateNestedChooser(UChooserTable* Chooser, int32 RowIndex, FName Name)
{
	if (!CheckChooser(Chooser, TEXT("CreateNestedChooser")))
	{
		return nullptr;
	}
	if (RowIndex != INDEX_NONE && !CheckRow(Chooser, RowIndex, TEXT("CreateNestedChooser")))
	{
		return nullptr;
	}

	FText Reason;
	if (!Name.IsNone() && !Name.IsValidXName(INVALID_OBJECTNAME_CHARACTERS, &Reason))
	{
		Warn(Chooser, TEXT("CreateNestedChooser"), FString::Printf(TEXT("'%s' is not a valid name: %s"), *Name.ToString(), *Reason.ToString()));
		return nullptr;
	}

	UChooserTable* RootChooser = Chooser->GetRootChooser();

	FChooserEditScope Edit(Chooser, LOCTEXT("Create Nested Chooser", "Create Nested Chooser"));

	FName NewChooserName = Name.IsNone() ? FName("NestedChooser") : Name;
	if (FindObject<UObject>(Chooser, *NewChooserName.ToString()))
	{
		NewChooserName = MakeUniqueObjectName(Chooser, UChooserTable::StaticClass(), NewChooserName);
	}

	UChooserTable* NewChooser = NewObject<UChooserTable>(Chooser, UChooserTable::StaticClass(), NewChooserName, RF_Transactional);
	NewChooser->RootChooser = RootChooser;
	RootChooser->AddNestedObject(NewChooser);

	FInstancedStruct NewResult;
	NewResult.InitializeAs(FNestedChooser::StaticStruct());
	NewResult.GetMutable<FNestedChooser>().Chooser = NewChooser;

	if (RowIndex == INDEX_NONE)
	{
		TableEditing::SyncRowCounts(Chooser);
		Chooser->ResultsStructs.Add(MoveTemp(NewResult));
	}
	else
	{
		Chooser->ResultsStructs[RowIndex] = MoveTemp(NewResult);
	}

	if (RootChooser != Chooser)
	{
		RootChooser->PostEditChange();
	}

	return NewChooser;
}

TArray<UChooserTable*> UChooserTableEditorLibrary::GetNestedChoosers(UChooserTable* Chooser)
{
	TArray<UChooserTable*> Result;
	if (CheckChooser(Chooser, TEXT("GetNestedChoosers")))
	{
		for (UObject* NestedObject : Chooser->GetRootChooser()->NestedObjects)
		{
			if (UChooserTable* NestedChooser = Cast<UChooserTable>(NestedObject))
			{
				Result.Add(NestedChooser);
			}
		}
	}
	return Result;
}

TArray<UObject*> UChooserTableEditorLibrary::GetNestedObjects(UChooserTable* Chooser)
{
	TArray<UObject*> Result;
	if (CheckChooser(Chooser, TEXT("GetNestedObjects")))
	{
		for (UObject* NestedObject : Chooser->GetRootChooser()->NestedObjects)
		{
			if (NestedObject)
			{
				Result.Add(NestedObject);
			}
		}
	}
	return Result;
}

bool UChooserTableEditorLibrary::DeleteNestedObject(UChooserTable* Chooser, UObject* NestedObject)
{
	if (!CheckChooser(Chooser, TEXT("DeleteNestedObject")) || !FindNestedObject(Chooser, NestedObject, TEXT("DeleteNestedObject")))
	{
		return false;
	}

	UChooserTable* RootChooser = Chooser->GetRootChooser();
	FChooserEditScope Edit(RootChooser, LOCTEXT("Delete Nested Object", "Delete Nested Object"));
	if (UChooserTable* NestedChooser = Cast<UChooserTable>(NestedObject))
	{
		// removes the nested chooser, and clears all references to it (from rows in any table)
		RootChooser->DeleteNestedChooser(NestedChooser);
	}
	else
	{
		RootChooser->DeleteNestedObject(NestedObject);
	}
	return true;
}

bool UChooserTableEditorLibrary::RenameNestedObject(UChooserTable* Chooser, UObject* NestedObject, FName NewName)
{
	static const TCHAR* Function = TEXT("RenameNestedObject");

	if (!CheckChooser(Chooser, Function) || !FindNestedObject(Chooser, NestedObject, Function))
	{
		return false;
	}
	if (NestedObject->GetFName() == NewName)
	{
		return true;
	}

	FText Reason;
	if (NewName.IsNone() || !NewName.IsValidXName(INVALID_OBJECTNAME_CHARACTERS, &Reason))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' is not a valid name: %s"), *NewName.ToString(), *Reason.ToString()));
		return false;
	}

	// same check as the editor's nested object tree, plus making sure the rename itself can succeed
	UChooserTable* RootChooser = Chooser->GetRootChooser();
	for (UObject* Object : RootChooser->NestedObjects)
	{
		if (Object && Object->GetFName() == NewName)
		{
			Warn(Chooser, Function, FString::Printf(TEXT("A nested object named '%s' already exists"), *NewName.ToString()));
			return false;
		}
	}
	if (!NestedObject->Rename(*NewName.ToString(), nullptr, REN_Test))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' can't be renamed to '%s'"), *NestedObject->GetName(), *NewName.ToString()));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("Rename Nested Object", "Rename Nested Object"));
	NestedObject->Modify(true);
	NestedObject->Rename(*NewName.ToString());
	NestedObject->PostEditChange();
	RootChooser->NestedObjectsChanged.Broadcast();
	return true;
}

UChooserTable* UChooserTableEditorLibrary::GetRootChooser(UChooserTable* Chooser)
{
	return Chooser ? Chooser->GetRootChooser() : nullptr;
}

bool UChooserTableEditorLibrary::RemoveDisabledData(UChooserTable* Chooser)
{
	if (!CheckChooser(Chooser, TEXT("RemoveDisabledData")))
	{
		return false;
	}

	FChooserEditScope Edit(Chooser, LOCTEXT("Remove Disabled Data", "Remove Disabled Data"));
	TableEditing::SyncRowCounts(Chooser);
	Chooser->RemoveDisabledData();
	return true;
}

#undef LOCTEXT_NAMESPACE
