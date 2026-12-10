// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

#include "CustomizableObjectMacroLibrary.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API


class UEdGraph;
class UCustomizableObjectNodeMacroInstance;
class UCustomizableObjectNodeTunnel;
class UEdGraphPin;

UENUM()
enum class ECOMacroIOType : uint8
{
	COMVT_Input,
	COMVT_Output
};

UCLASS()
class UCustomizableObjectMacroInputOutput : public UObject
{
	GENERATED_BODY()

public:

	/**
	 * Name of the variable and pin that represents it. Unique among the inputs, and among the outputs, of its macro, compared
	 * ignoring case: an input and an output can have the same Name.
	 */
	UPROPERTY()
	FName Name;

	/** Whether it is an input or output variable. */
	UPROPERTY()
	ECOMacroIOType Type = ECOMacroIOType::COMVT_Input;

	/** Type of the variable and pin. */
	UPROPERTY()
	FName PinCategoryType;

	/** Unique id that identifies this variable. Usefull for pin reconstruction and name repetitions. */
	UPROPERTY()
	FGuid UniqueId;
};

/** A reusable graph of a Macro Library, with the input and output variables that its Macro Instance nodes show as pins. */
UCLASS(MinimalAPI, BlueprintType)
class UCustomizableObjectMacro : public UObject
{
	GENERATED_BODY()

public:

	/** Adds a new variable of that type (input or output) to the macro, with a unique Name. */
	UE_API UCustomizableObjectMacroInputOutput* AddVariable(ECOMacroIOType VarType);

	/** Removes a variable from the specified Macro. */
	UE_API void RemoveVariable(UCustomizableObjectMacroInputOutput* Variable);

	/** Returns the input or output node */
	UE_API UCustomizableObjectNodeTunnel* GetIONode(ECOMacroIOType Type) const;

	/**
	 * Rebuilds the pins of its graph's input and output nodes from the macro's variables. Call it after adding, removing,
	 * renaming or retyping a variable.
	 */
	UE_API void NotifyVariablesChanged();

	/** The loaded Macro Instance nodes that use the macro, in Customizable Objects and in macro graphs. */
	UE_API TArray<UCustomizableObjectNodeMacroInstance*> FindLoadedInstances() const;

	/** The pins that show a variable of the macro: on its graph's input or output node, and on its loaded Macro Instance nodes. */
	UE_API TArray<UEdGraphPin*> FindVariablePins(const UCustomizableObjectMacroInputOutput& Variable) const;

	/** The variable of the macro with that Name and type, or null. */
	UE_API UCustomizableObjectMacroInputOutput* FindVariable(FName VariableName, ECOMacroIOType Type) const;

	/**
	 * Whether VariableName can be the Name of a variable of that type: not None, nor the Name of another variable of the macro of that type.
	 * @param Variable The variable of this macro to rename, or null for a new one.
	 * @param OutReason Why it cannot, to show to the user.
	 */
	UE_API bool IsValidVariableName(FName VariableName, ECOMacroIOType Type, const UCustomizableObjectMacroInputOutput* Variable, FText& OutReason) const;

	/** Upgrades the macro's own data from a version, as the Macro Library loads. */
	void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion);

	// UObject interface
	UE_API virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

private:

	/** A Name no variable of that type has: BaseName, or BaseName with a "_N" suffix. */
	FName MakeUniqueVariableName(FName BaseName, ECOMacroIOType Type) const;

	/** The Name before a property edit, put back if the edit sets one the library refuses. */
	FName NameBeforeEdit;

public:

	/** Name of the Macro. Unique within its Macro Library, compared ignoring case. */
	UPROPERTY(EditAnywhere, Category = Macro)
	FName Name;

	/** Description of what this macro does. */
	UPROPERTY(EditAnywhere, Category = Macro)
	FString Description = "Macro Description";

	/** Container of all input and output variables of this Macro. */
	UPROPERTY()
	TArray<TObjectPtr<UCustomizableObjectMacroInputOutput>> InputOutputs;

	/** Graph of the Macro. */
	UPROPERTY()
	TObjectPtr<UEdGraph> Graph;

};

/** A Macro Library is an asset that stores reusable mutable graphs. */
UCLASS(MinimalAPI, BlueprintType)
class UCustomizableObjectMacroLibrary : public UObject
{
	GENERATED_BODY()

public:

	UCustomizableObjectMacroLibrary() {};

	// UObject interface
	UE_API virtual void PostLoad() override;
	UE_API virtual void Serialize(FArchive& Ar) override;

	/** Creates a new macro with the basic nodes and adds it to the library, with a unique Name. */
	UE_API UCustomizableObjectMacro* AddMacro();

	/** Removes the specified macro from the library. */
	UE_API void RemoveMacro(UCustomizableObjectMacro* MacroToRemove);

	/** The macro of the library with that Name, or null. */
	UE_API UCustomizableObjectMacro* FindMacro(FName Name) const;

	/**
	 * Whether Name can be the Name of a macro of the library: not None, nor the Name of another macro of the library.
	 * @param Macro The macro of this library to rename, or null for a new one.
	 * @param OutReason Why it cannot, to show to the user.
	 */
	UE_API bool IsValidMacroName(FName Name, const UCustomizableObjectMacro* Macro, FText& OutReason) const;

	/**
	 * The name a text gives, for macro and variable Names. False if the text is too long for a name.
	 * @param OutReason Why it cannot, to show to the user.
	 */
	UE_API static bool TextToName(FStringView Text, FName& OutName, FText& OutReason);

private:

	/** Upgrades the library's own data from a version, as it loads. */
	void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion);

	/** A Name no macro of the library has: BaseName, or BaseName with a "_N" suffix. */
	FName MakeUniqueMacroName(FName BaseName) const;

public:

	/** List of macros. */
	UPROPERTY();
	TArray<TObjectPtr<UCustomizableObjectMacro>> Macros;
};

#undef UE_API
