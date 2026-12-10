// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "UserDefinedEnumToolset.generated.h"

class UUserDefinedEnum;

/**
 * A single enumerator within a user-defined enum.
 */
USTRUCT(BlueprintType)
struct FUserDefinedEnumerator
{
	GENERATED_BODY()

	/** Position of the enumerator within the enum, starting at zero. */
	UPROPERTY()
	int32 Index = 0;

	/** Stable authored identifier, unique within the enum. */
	UPROPERTY()
	FString Name;

	/** Underlying integer value. */
	UPROPERTY()
	int64 Value = 0;

	/** Human-readable name shown for the enumerator. */
	UPROPERTY()
	FString DisplayName;
};

/**
 * Creates and edits user-defined enum assets and the enumerators they contain.
 */
UCLASS(BlueprintType, MinimalAPI)
class UUserDefinedEnumToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new user-defined enum asset with no enumerators.
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @return The created enum.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedEnumToolset")
	static UUserDefinedEnum* Create(const FString& FolderPath, const FString& AssetName);

	/**
	 * Returns the enumerators of an enum in order.
	 * @param Enum The enum to read.
	 * @return The enumerators, ordered by index.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "UserDefinedEnumToolset")
	static TArray<FUserDefinedEnumerator> GetEnumerators(UUserDefinedEnum* Enum);

	/**
	 * Appends a new enumerator to an enum.
	 * @param Enum The enum to modify.
	 * @param DisplayName The display name for the new enumerator. If empty, a default name is used.
	 * @return The appended enumerator.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedEnumToolset")
	static FUserDefinedEnumerator AddEnumerator(UUserDefinedEnum* Enum, const FString& DisplayName);

	/**
	 * Removes the enumerator at the given index, shifting later enumerators down to fill the gap.
	 * @param Enum The enum to modify.
	 * @param Index The index of the enumerator to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedEnumToolset")
	static void RemoveEnumerator(UUserDefinedEnum* Enum, int32 Index);

	/**
	 * Sets the display name of the enumerator at the given index.
	 * @param Enum The enum to modify.
	 * @param Index The index of the enumerator.
	 * @param DisplayName The new display name. Must be non-empty and unique within the enum.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedEnumToolset")
	static void SetDisplayName(UUserDefinedEnum* Enum, int32 Index, const FString& DisplayName);

	/**
	 * Moves an enumerator to a new position, shifting the others to accommodate it.
	 * @param Enum The enum to modify.
	 * @param FromIndex The current index of the enumerator.
	 * @param ToIndex The index to move it to.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedEnumToolset")
	static void MoveEnumerator(UUserDefinedEnum* Enum, int32 FromIndex, int32 ToIndex);

	/**
	 * Returns whether the enum is marked as a bitflags type.
	 * @param Enum The enum to read.
	 * @return True if the enum is a bitflags type.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "UserDefinedEnumToolset")
	static bool IsBitflags(UUserDefinedEnum* Enum);

	/**
	 * Sets whether the enum is treated as a bitflags type.
	 * @param Enum The enum to modify.
	 * @param bEnabled Whether the enum should be a bitflags type.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "UserDefinedEnumToolset")
	static void SetBitflags(UUserDefinedEnum* Enum, bool bEnabled);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

private:
	/** Number of user-authored enumerators, excluding the implicit _MAX entry. */
	static int32 NumEnumerators(const UUserDefinedEnum* Enum);

	/** Builds the entry describing the enumerator at the given index. */
	static FUserDefinedEnumerator MakeEntry(const UUserDefinedEnum* Enum, int32 Index);

	friend class FUserDefinedEnumToolsetSpec;
};
