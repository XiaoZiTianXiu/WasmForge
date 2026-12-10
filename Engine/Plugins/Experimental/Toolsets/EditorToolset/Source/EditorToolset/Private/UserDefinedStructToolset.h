// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "EdGraph/EdGraphNode.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "UserDefinedStructToolset.generated.h"

class UScriptStruct;
class UUserDefinedStruct;
struct FEdGraphPinType;

/**
 * A single variable on a user-defined struct. Used both as the result of ListVariables and as
 * the spec passed to the Add* tools. On Add input the ElementType field is ignored — the type
 * is supplied via the Add tool's dedicated argument.
 */
USTRUCT(BlueprintType)
struct FUserDefinedStructVariableInfo
{
	GENERATED_BODY()

	/** Friendly (display) name of the variable. */
	UPROPERTY()
	FString Name;

	/** Human-readable element type. When ContainerType is Map, this is the value type; the key
	 *  is always string by convention. Output-only — ignored when passed to Add tools. */
	UPROPERTY()
	FString ElementType;

	/** Container category for the variable. Maps are keyed by string by convention. */
	UPROPERTY()
	EPinContainerType ContainerType = EPinContainerType::None;

	/** String-encoded default value as authored on the struct. */
	UPROPERTY()
	FString DefaultValue;

	/** Developer tooltip for the variable. */
	UPROPERTY()
	FString Tooltip;

	/** Whether the variable can be edited on instances of the struct. */
	UPROPERTY()
	bool bEditableOnInstance = true;

	/** Whether the variable participates in SaveGame archives. */
	UPROPERTY()
	bool bSaveGame = false;
};

/**
 * Creates and edits user-defined struct assets and the variables they contain.
 */
UCLASS(BlueprintType, MinimalAPI)
class UUserDefinedStructToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new user-defined struct asset.
	 * The new struct starts with one default bool variable (engine convention).
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @return The created struct.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static UUserDefinedStruct* Create(const FString& FolderPath, const FString& AssetName);

	/**
	 * Returns the struct-level developer tooltip.
	 * @param Struct The struct to read.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "UserDefinedStructToolset")
	static FString GetTooltip(UUserDefinedStruct* Struct);

	/**
	 * Sets the struct-level developer tooltip.
	 * @param Struct The struct to modify.
	 * @param Tooltip The new tooltip text.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void SetTooltip(UUserDefinedStruct* Struct, const FString& Tooltip);

	/**
	 * Returns the variables of a struct in authored order.
	 * @param Struct The struct to read.
	 * @return The variables in their authored order.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "UserDefinedStructToolset")
	static TArray<FUserDefinedStructVariableInfo> ListVariables(UUserDefinedStruct* Struct);

	/**
	 * Adds a variable of a primitive or basic struct type, applying all fields of Spec atomically.
	 * Supported TypeName values (case-insensitive): bool, int, int64, byte, float, double, name,
	 * string, text, Vector, Rotator, Transform, Vector2D, LinearColor.
	 * @param Struct The struct to modify.
	 * @param TypeName One of the supported type names above.
	 * @param Spec Variable spec. Name must be non-empty and unique. ElementType is ignored.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void AddVariable(
		UUserDefinedStruct* Struct,
		const FString& TypeName,
		const FUserDefinedStructVariableInfo& Spec);

	/**
	 * Adds a variable of an arbitrary script-struct type, applying all fields of Spec atomically.
	 * @param Struct The struct to modify.
	 * @param StructType The script-struct type for the new variable.
	 * @param Spec Variable spec. Name must be non-empty and unique. ElementType is ignored.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void AddStructVariable(
		UUserDefinedStruct* Struct,
		UScriptStruct* StructType,
		const FUserDefinedStructVariableInfo& Spec);

	/**
	 * Adds a UObject-reference variable, applying all fields of Spec atomically.
	 * @param Struct The struct to modify.
	 * @param ObjectClass The class of object this variable will reference.
	 * @param Spec Variable spec. Name must be non-empty and unique. ElementType is ignored.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void AddObjectVariable(
		UUserDefinedStruct* Struct,
		UClass* ObjectClass,
		const FUserDefinedStructVariableInfo& Spec);

	/**
	 * Removes a variable from a struct.
	 * @param Struct The struct to modify.
	 * @param VariableName Friendly name of the variable to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void RemoveVariable(UUserDefinedStruct* Struct, const FString& VariableName);

	/**
	 * Renames a variable.
	 * @param Struct The struct to modify.
	 * @param OldName Current friendly name of the variable.
	 * @param NewName New friendly name. Must be non-empty and unique within the struct.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void RenameVariable(
		UUserDefinedStruct* Struct, const FString& OldName, const FString& NewName);

	/**
	 * Sets a variable's default value.
	 * @param Struct The struct to modify.
	 * @param VariableName Friendly name of the variable.
	 * @param DefaultValue String-encoded default value.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void SetVariableDefaultValue(
		UUserDefinedStruct* Struct, const FString& VariableName, const FString& DefaultValue);

	/**
	 * Sets a variable's developer tooltip.
	 * @param Struct The struct to modify.
	 * @param VariableName Friendly name of the variable.
	 * @param Tooltip Tooltip text.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void SetVariableTooltip(
		UUserDefinedStruct* Struct, const FString& VariableName, const FString& Tooltip);

	/**
	 * Sets whether a variable is editable on instances of the struct.
	 * @param Struct The struct to modify.
	 * @param VariableName Friendly name of the variable.
	 * @param bEditableOnInstance Whether the variable can be edited on instances.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void SetVariableEditableOnInstance(
		UUserDefinedStruct* Struct, const FString& VariableName, bool bEditableOnInstance);

	/**
	 * Sets whether a variable participates in SaveGame archives.
	 * @param Struct The struct to modify.
	 * @param VariableName Friendly name of the variable.
	 * @param bSaveGame Whether the variable is included in SaveGame serialization.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void SetVariableSaveGame(
		UUserDefinedStruct* Struct, const FString& VariableName, bool bSaveGame);

	/**
	 * Moves a variable above or below another variable on the struct.
	 * @param Struct The struct to modify.
	 * @param VariableName Friendly name of the variable to move.
	 * @param RelativeToName Friendly name of the anchor variable.
	 * @param bAbove True to move above the anchor, false to move below.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedStructToolset")
	static void MoveVariable(
		UUserDefinedStruct* Struct,
		const FString& VariableName,
		const FString& RelativeToName,
		bool bAbove);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

private:
	/** Looks up the variable's GUID by friendly name. Returns true on success. Raises a script
	 *  error and returns false if the variable doesn't exist. */
	static bool RequireVariableGuid(
		UUserDefinedStruct* Struct, const FString& VariableName, FGuid& OutGuid);

	/** Maps an AI-facing type name to an FEdGraphPinType. Raises and returns false on unknown names. */
	static bool MakeBasicVariableType(const FString& TypeName, FEdGraphPinType& OutType);

	/** Wraps an element pin type in the requested container category. */
	static FEdGraphPinType ApplyContainer(
		const FEdGraphPinType& InType, EPinContainerType ContainerType);

	/** Builds the human-readable element-type string for a pin type, excluding container wrapping. */
	static FString PinElementTypeDisplay(const FEdGraphPinType& PinType);

	/** Adds a variable to the struct from a spec, rolling back on validation failure. */
	static void AddVariableWithSpec(
		UUserDefinedStruct* Struct,
		const FEdGraphPinType& PinType,
		const FUserDefinedStructVariableInfo& Spec);

	/** When EngineResult is false, raises "Failed to <Action> on variable '<Name>' of struct
	 *  '<StructName>'." Returns EngineResult unchanged so callers can branch on the outcome. */
	static bool RaiseOnFailedChange(
		bool EngineResult,
		const FString& Action,
		const FString& VariableName,
		const UUserDefinedStruct* Struct);

	/** Returns true if VariableName is unique on the struct. Raises and returns false otherwise. */
	static bool RequireUniqueVariableName(
		const UUserDefinedStruct* Struct, const FString& VariableName);

	friend class FUserDefinedStructToolsetSpec;
};
