// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UserDefinedStructToolset.h"

#include "BlueprintEditorLibrary.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Factories/StructureFactory.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/StructureEditorUtils.h"
#include "StructUtils/UserDefinedStruct.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"

UUserDefinedStruct* UUserDefinedStructToolset::Create(
	const FString& FolderPath, const FString& AssetName)
{
	UStructureFactory* Factory = NewObject<UStructureFactory>();
	return Cast<UUserDefinedStruct>(
		UE::ToolsetRegistry::CreateAsset(FolderPath, AssetName, UUserDefinedStruct::StaticClass(), Factory));
}

FString UUserDefinedStructToolset::GetTooltip(UUserDefinedStruct* Struct)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return {};
	}
	return FStructureEditorUtils::GetTooltip(Struct);
}

void UUserDefinedStructToolset::SetTooltip(UUserDefinedStruct* Struct, const FString& Tooltip)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	if (FStructureEditorUtils::GetTooltip(Struct) == Tooltip)
	{
		return;
	}
	if (!FStructureEditorUtils::ChangeTooltip(Struct, Tooltip))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to set tooltip on struct '%s'."), *Struct->GetName()));
	}
}

TArray<FUserDefinedStructVariableInfo> UUserDefinedStructToolset::ListVariables(
	UUserDefinedStruct* Struct)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return {};
	}

	const TArray<FStructVariableDescription>& VarDescs = FStructureEditorUtils::GetVarDesc(Struct);
	TArray<FUserDefinedStructVariableInfo> Out;
	Out.Reserve(VarDescs.Num());
	for (const FStructVariableDescription& Var : VarDescs)
	{
		const FEdGraphPinType PinType = Var.ToPinType();
		FUserDefinedStructVariableInfo Info;
		Info.Name = Var.FriendlyName;
		Info.ElementType = PinElementTypeDisplay(PinType);
		Info.ContainerType = PinType.ContainerType;
		Info.DefaultValue = Var.DefaultValue;
		Info.Tooltip = FStructureEditorUtils::GetVariableTooltip(Struct, Var.VarGuid);
		Info.bEditableOnInstance = !Var.bDontEditOnInstance;
		Info.bSaveGame = Var.bEnableSaveGame;
		Out.Add(MoveTemp(Info));
	}
	return Out;
}

void UUserDefinedStructToolset::AddVariable(
	UUserDefinedStruct* Struct,
	const FString& TypeName,
	const FUserDefinedStructVariableInfo& Spec)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	FEdGraphPinType PinType;
	if (!MakeBasicVariableType(TypeName, PinType))
	{
		return;
	}
	AddVariableWithSpec(Struct, ApplyContainer(PinType, Spec.ContainerType), Spec);
}

void UUserDefinedStructToolset::AddStructVariable(
	UUserDefinedStruct* Struct,
	UScriptStruct* StructType,
	const FUserDefinedStructVariableInfo& Spec)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	if (!StructType)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StructType must not be null."));
		return;
	}
	if (StructType == Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("A struct cannot contain a variable of its own type."));
		return;
	}
	const FEdGraphPinType PinType = UBlueprintEditorLibrary::GetStructType(StructType);
	AddVariableWithSpec(Struct, ApplyContainer(PinType, Spec.ContainerType), Spec);
}

void UUserDefinedStructToolset::AddObjectVariable(
	UUserDefinedStruct* Struct,
	UClass* ObjectClass,
	const FUserDefinedStructVariableInfo& Spec)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	if (!ObjectClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ObjectClass must not be null."));
		return;
	}
	const FEdGraphPinType PinType = UBlueprintEditorLibrary::GetObjectReferenceType(ObjectClass);
	AddVariableWithSpec(Struct, ApplyContainer(PinType, Spec.ContainerType), Spec);
}

void UUserDefinedStructToolset::RemoveVariable(
	UUserDefinedStruct* Struct, const FString& VariableName)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	FGuid Guid;
	if (!RequireVariableGuid(Struct, VariableName, Guid))
	{
		return;
	}
	if (!FStructureEditorUtils::RemoveVariable(Struct, Guid))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to remove variable '%s' from struct '%s'."),
			*VariableName, *Struct->GetName()));
	}
}

void UUserDefinedStructToolset::RenameVariable(
	UUserDefinedStruct* Struct, const FString& OldName, const FString& NewName)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	if (NewName.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("New variable name must not be empty."));
		return;
	}
	FGuid Guid;
	if (!RequireVariableGuid(Struct, OldName, Guid)
		|| !RequireUniqueVariableName(Struct, NewName))
	{
		return;
	}
	RaiseOnFailedChange(
		FStructureEditorUtils::RenameVariable(Struct, Guid, NewName),
		FString::Printf(TEXT("rename to '%s'"), *NewName),
		OldName, Struct);
}

void UUserDefinedStructToolset::SetVariableDefaultValue(
	UUserDefinedStruct* Struct, const FString& VariableName, const FString& DefaultValue)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	FGuid Guid;
	if (!RequireVariableGuid(Struct, VariableName, Guid))
	{
		return;
	}
	const FStructVariableDescription* VarDesc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
	if (VarDesc && VarDesc->DefaultValue == DefaultValue)
	{
		return;
	}
	RaiseOnFailedChange(
		FStructureEditorUtils::ChangeVariableDefaultValue(Struct, Guid, DefaultValue),
		FString::Printf(TEXT("set default value '%s'"), *DefaultValue),
		VariableName, Struct);
}

void UUserDefinedStructToolset::SetVariableTooltip(
	UUserDefinedStruct* Struct, const FString& VariableName, const FString& Tooltip)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	FGuid Guid;
	if (!RequireVariableGuid(Struct, VariableName, Guid))
	{
		return;
	}
	if (FStructureEditorUtils::GetVariableTooltip(Struct, Guid) == Tooltip)
	{
		return;
	}
	RaiseOnFailedChange(
		FStructureEditorUtils::ChangeVariableTooltip(Struct, Guid, Tooltip),
		TEXT("set tooltip"), VariableName, Struct);
}

void UUserDefinedStructToolset::SetVariableEditableOnInstance(
	UUserDefinedStruct* Struct, const FString& VariableName, bool bEditableOnInstance)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	FGuid Guid;
	if (!RequireVariableGuid(Struct, VariableName, Guid))
	{
		return;
	}
	const FStructVariableDescription* VarDesc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
	if (VarDesc && (!VarDesc->bDontEditOnInstance) == bEditableOnInstance)
	{
		return;
	}
	RaiseOnFailedChange(
		FStructureEditorUtils::ChangeEditableOnBPInstance(Struct, Guid, bEditableOnInstance),
		TEXT("set editable-on-instance"), VariableName, Struct);
}

void UUserDefinedStructToolset::SetVariableSaveGame(
	UUserDefinedStruct* Struct, const FString& VariableName, bool bSaveGame)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	FGuid Guid;
	if (!RequireVariableGuid(Struct, VariableName, Guid))
	{
		return;
	}
	const FStructVariableDescription* VarDesc = FStructureEditorUtils::GetVarDescByGuid(Struct, Guid);
	if (VarDesc && VarDesc->bEnableSaveGame == bSaveGame)
	{
		return;
	}
	RaiseOnFailedChange(
		FStructureEditorUtils::ChangeSaveGameEnabled(Struct, Guid, bSaveGame),
		TEXT("set save-game"), VariableName, Struct);
}

void UUserDefinedStructToolset::MoveVariable(
	UUserDefinedStruct* Struct,
	const FString& VariableName,
	const FString& RelativeToName,
	bool bAbove)
{
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Struct must not be null."));
		return;
	}
	if (VariableName == RelativeToName)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("VariableName and RelativeToName must differ."));
		return;
	}
	FGuid MoveGuid;
	FGuid AnchorGuid;
	if (!RequireVariableGuid(Struct, VariableName, MoveGuid)
		|| !RequireVariableGuid(Struct, RelativeToName, AnchorGuid))
	{
		return;
	}
	const FStructureEditorUtils::EMovePosition Position = bAbove
		? FStructureEditorUtils::PositionAbove
		: FStructureEditorUtils::PositionBelow;
	RaiseOnFailedChange(
		FStructureEditorUtils::MoveVariable(Struct, MoveGuid, AnchorGuid, Position),
		FString::Printf(TEXT("move %s '%s'"),
			bAbove ? TEXT("above") : TEXT("below"), *RelativeToName),
		VariableName, Struct);
}

bool UUserDefinedStructToolset::RaiseOnFailedChange(
	bool EngineResult,
	const FString& Action,
	const FString& VariableName,
	const UUserDefinedStruct* Struct)
{
	if (!EngineResult)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to %s on variable '%s' of struct '%s'."),
			*Action, *VariableName, *Struct->GetName()));
	}
	return EngineResult;
}

bool UUserDefinedStructToolset::RequireUniqueVariableName(
	const UUserDefinedStruct* Struct, const FString& VariableName)
{
	if (FStructureEditorUtils::IsUniqueVariableFriendlyName(Struct, VariableName))
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("A variable named '%s' already exists on struct '%s'."),
		*VariableName, *Struct->GetName()));
	return false;
}

bool UUserDefinedStructToolset::RequireVariableGuid(
	UUserDefinedStruct* Struct, const FString& VariableName, FGuid& OutGuid)
{
	for (const FStructVariableDescription& Var : FStructureEditorUtils::GetVarDesc(Struct))
	{
		if (Var.FriendlyName == VariableName)
		{
			OutGuid = Var.VarGuid;
			return true;
		}
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("No variable named '%s' on struct '%s'."),
		*VariableName, *Struct->GetName()));
	return false;
}

bool UUserDefinedStructToolset::MakeBasicVariableType(
	const FString& TypeName, FEdGraphPinType& OutType)
{
	const FString Normalized = TypeName.ToLower();

	// The Blueprint schema's PC_* category constants are themselves the lowercase strings
	// ("bool", "byte", "int", "int64", "name", "string", "text"), so the user's name doubles as
	// the engine's category FName. GetBasicTypeByName accepts those directly.
	static const TSet<FName> EnginePrimitives = {
		UEdGraphSchema_K2::PC_Boolean,
		UEdGraphSchema_K2::PC_Byte,
		UEdGraphSchema_K2::PC_Int,
		UEdGraphSchema_K2::PC_Int64,
		UEdGraphSchema_K2::PC_Name,
		UEdGraphSchema_K2::PC_String,
		UEdGraphSchema_K2::PC_Text,
	};
	const FName CategoryName(*Normalized);
	if (EnginePrimitives.Contains(CategoryName))
	{
		OutType = UBlueprintEditorLibrary::GetBasicTypeByName(CategoryName);
		return true;
	}

	// "float" / "double" pick the precision subcategory under PC_Real.
	if (Normalized == TEXT("float") || Normalized == TEXT("double"))
	{
		OutType = UBlueprintEditorLibrary::GetBasicTypeByName(UEdGraphSchema_K2::PC_Real);
		OutType.PinSubCategory = (Normalized == TEXT("float"))
			? UEdGraphSchema_K2::PC_Float
			: UEdGraphSchema_K2::PC_Double;
		return true;
	}

	static const TMap<FString, UScriptStruct*> NamedStructMap = {
		{TEXT("vector"),      TBaseStructure<FVector>::Get()},
		{TEXT("rotator"),     TBaseStructure<FRotator>::Get()},
		{TEXT("transform"),   TBaseStructure<FTransform>::Get()},
		{TEXT("vector2d"),    TBaseStructure<FVector2D>::Get()},
		{TEXT("linearcolor"), TBaseStructure<FLinearColor>::Get()},
	};
	if (UScriptStruct* const* Found = NamedStructMap.Find(Normalized))
	{
		OutType = UBlueprintEditorLibrary::GetStructType(*Found);
		return true;
	}

	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Unknown type name '%s'. Supported: bool, int, int64, byte, float, double, "
			 "name, string, text, Vector, Rotator, Transform, Vector2D, LinearColor."),
		*TypeName));
	return false;
}

FEdGraphPinType UUserDefinedStructToolset::ApplyContainer(
	const FEdGraphPinType& InType, EPinContainerType ContainerType)
{
	switch (ContainerType)
	{
		case EPinContainerType::Array:
			return UBlueprintEditorLibrary::GetArrayType(InType);
		case EPinContainerType::Set:
			return UBlueprintEditorLibrary::GetSetType(InType);
		case EPinContainerType::Map:
		{
			const FEdGraphPinType KeyType =
				UBlueprintEditorLibrary::GetBasicTypeByName(UEdGraphSchema_K2::PC_String);
			return UBlueprintEditorLibrary::GetMapType(KeyType, InType);
		}
		case EPinContainerType::None:
		default:
			return InType;
	}
}

FString UUserDefinedStructToolset::PinElementTypeDisplay(const FEdGraphPinType& PinType)
{
	// For Map containers the outer pin holds the key type (string by our convention) and
	// PinValueType holds the value type, which is the element we want to report. For Array/Set/
	// None the outer pin already holds the element type itself.
	if (PinType.ContainerType == EPinContainerType::Map)
	{
		return UEdGraphSchema_K2::TerminalTypeToText(
			PinType.PinValueType.TerminalCategory,
			PinType.PinValueType.TerminalSubCategory,
			PinType.PinValueType.TerminalSubCategoryObject.Get(),
			PinType.PinValueType.bTerminalIsWeakPointer).ToString();
	}
	return UEdGraphSchema_K2::TerminalTypeToText(
		PinType.PinCategory,
		PinType.PinSubCategory,
		PinType.PinSubCategoryObject.Get(),
		PinType.bIsWeakPointer).ToString();
}

void UUserDefinedStructToolset::AddVariableWithSpec(
	UUserDefinedStruct* Struct,
	const FEdGraphPinType& PinType,
	const FUserDefinedStructVariableInfo& Spec)
{
	if (Spec.Name.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Spec.Name must not be empty."));
		return;
	}
	if (!RequireUniqueVariableName(Struct, Spec.Name))
	{
		return;
	}

	if (!FStructureEditorUtils::AddVariable(Struct, PinType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to add variable '%s' (type rejected for struct '%s')."),
			*Spec.Name, *Struct->GetName()));
		return;
	}
	const FGuid NewGuid = FStructureEditorUtils::GetVarDesc(Struct).Last().VarGuid;

	// Past this point we own a newly-added variable. On any validation failure roll it back so
	// the caller sees an atomic outcome (either the variable exists with all fields applied, or
	// the struct is unchanged). For each Change* step the freshly-added variable's current value
	// is the engine default and Spec only triggers a call when it asks for something different,
	// so a false return is always a real error (not a no-op).
	auto ApplyOrRollback = [&](bool EngineResult, const FString& Action) -> bool
	{
		if (RaiseOnFailedChange(EngineResult, Action, Spec.Name, Struct))
		{
			return true;
		}
		FStructureEditorUtils::RemoveVariable(Struct, NewGuid);
		return false;
	};

	if (!ApplyOrRollback(
		FStructureEditorUtils::RenameVariable(Struct, NewGuid, Spec.Name), TEXT("set name")))
	{
		return;
	}
	if (!Spec.DefaultValue.IsEmpty()
		&& !ApplyOrRollback(
			FStructureEditorUtils::ChangeVariableDefaultValue(Struct, NewGuid, Spec.DefaultValue),
			FString::Printf(TEXT("set default value '%s'"), *Spec.DefaultValue)))
	{
		return;
	}
	if (!Spec.Tooltip.IsEmpty()
		&& !ApplyOrRollback(
			FStructureEditorUtils::ChangeVariableTooltip(Struct, NewGuid, Spec.Tooltip),
			TEXT("set tooltip")))
	{
		return;
	}
	if (!Spec.bEditableOnInstance
		&& !ApplyOrRollback(
			FStructureEditorUtils::ChangeEditableOnBPInstance(Struct, NewGuid, false),
			TEXT("set editable-on-instance")))
	{
		return;
	}
	if (Spec.bSaveGame
		&& !ApplyOrRollback(
			FStructureEditorUtils::ChangeSaveGameEnabled(Struct, NewGuid, true),
			TEXT("set save-game")))
	{
		return;
	}
}

bool UUserDefinedStructToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
