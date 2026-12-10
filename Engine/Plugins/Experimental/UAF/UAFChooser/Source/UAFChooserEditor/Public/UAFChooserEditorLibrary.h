// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "UAFChooserEditorLibrary.generated.h"

#define UE_API UAFCHOOSEREDITOR_API

class UChooserTable;
class UUAFSharedVariables;

/**
 * Editor scripting (Python / Editor Utility Blueprint) support for UAF chooser tables.
 * Use with UChooserTableEditorLibrary, which provides the general chooser table editing functions.
 *
 * Every successful edit is one undoable transaction, and refreshes any open Chooser editors.
 * Failures are logged as warnings and change nothing.
 */
UCLASS(MinimalAPI)
class UUAFChooserEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Create a UAF Animation Chooser asset (a UUAFAnimChooserTable), set up the same way as choosing "UAF Animation Chooser" when creating a
	 * Chooser Table in the editor: its Parameters are the given UAF Shared Variables assets, and a UAF Chooser Player Settings struct.
	 * @param PackagePath		folder for the new asset, eg "/Game/Animation"
	 * @param AssetName			name of the new asset
	 * @param SharedVariables	UAF Shared Variables assets the chooser's columns can bind to
	 * Returns the new chooser, or null on failure (eg if the asset already exists).
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing")
	static UE_API UChooserTable* CreateUAFChooser(const FString& PackagePath, const FString& AssetName, const TArray<UUAFSharedVariables*>& SharedVariables);

	/** Returns the UAF Shared Variables assets referenced by the chooser's UAF Shared Variables parameter (nested choosers use their root's) */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API TArray<UUAFSharedVariables*> GetSharedVariables(UChooserTable* Chooser);

	/** Add a UAF Shared Variables asset to the chooser's UAF Shared Variables parameter, so its variables can be bound to columns */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API bool AddSharedVariables(UChooserTable* Chooser, UUAFSharedVariables* SharedVariables);

	/**
	 * Remove a UAF Shared Variables asset from the chooser's UAF Shared Variables parameter.
	 * Column bindings to its variables are kept, but report errors until it's added back (or they're rebound).
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API bool RemoveSharedVariables(UChooserTable* Chooser, UUAFSharedVariables* SharedVariables);

	/** Returns the native shared variable structs named by the chooser's UAF Shared Variables parameter (nested choosers use their root's) */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API TArray<UScriptStruct*> GetSharedVariablesStructs(UChooserTable* Chooser);

	/**
	 * Add a native shared variable struct to the chooser's UAF Shared Variables parameter, so its members can be bound to columns.
	 * The struct must be one the variables outliner can add: native, BlueprintType and not Hidden.
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API bool AddSharedVariablesStruct(UChooserTable* Chooser, UScriptStruct* Struct);

	/**
	 * Remove a native shared variable struct from the chooser's UAF Shared Variables parameter.
	 * Column bindings to its members are kept, but report errors until it's added back (or they're rebound).
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API bool RemoveSharedVariablesStruct(UChooserTable* Chooser, UScriptStruct* Struct);

	/**
	 * Bind a column's input to a UAF variable (or a member of a struct variable), like picking the variable in the column's binding menu.
	 * The column's input is set to the UAF parameter type for the column (eg "Bool Anim Param", or a UAF output parameter for output columns).
	 * The same rules as the binding menu apply: the variable must be of a type the column supports and must not be Local scope, output columns
	 * can't write Input scope variables, and members can only be reached through single value struct properties.
	 * @param VariableName		name of the variable, from the chooser's UAF Shared Variables (or the variable sources they reference)
	 * @param SubPropertyPath	optional path to a member of a struct variable, eg ["X"] for a Vector variable
	 * @param VariableSource	the Shared Variables asset (or native variables struct) declaring the variable.  Only needed if several declare
	 *							a variable with the same name.
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod, AutoCreateRefTerm = "SubPropertyPath"))
	static UE_API bool SetColumnInputVariableBinding(UChooserTable* Chooser, int32 ColumnIndex, FName VariableName, const TArray<FName>& SubPropertyPath, UObject* VariableSource = nullptr);

	/** Get the UAF variable (and struct member path) a column's input is bound to.  Returns false if the input isn't bound to a UAF variable. */
	UFUNCTION(BlueprintCallable, Category = "UAF|Chooser|Editing", meta = (ScriptMethod))
	static UE_API bool GetColumnInputVariableBinding(UChooserTable* Chooser, int32 ColumnIndex, FName& OutVariableName, TArray<FName>& OutSubPropertyPath);
};

#undef UE_API
