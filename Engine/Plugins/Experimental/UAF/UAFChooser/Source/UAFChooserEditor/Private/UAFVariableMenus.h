// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FProperty;
class UObject;
class UScriptStruct;
class UStruct;
class UUAFRigVMAsset;
struct FAnimNextParamType;
struct FBindableValueBase;
struct FBindingChainElement;
struct FUAFSharedVariablesContext;

namespace UE::UAF::ChooserEditor
{
	void RegisterVariableMenus();

	// How chooser parameters deriving from a parameter base type bind to UAF variables.
	// Shared by the variable binding menus and the editor scripting library, so both apply the same rules.
	struct FVariableBindingRules
	{
		// The UAF parameter struct the column's input is set to when it is bound
		const UScriptStruct* ParameterType = nullptr;
		// Which variable types can be bound (same format as the chooser BindingType metadata)
		FString TypeFilter;
		// Filters out Input scope variables, which UAF can not write
		bool bRequireWritableScope = false;
		// ParameterType writes its value (holds an FBindableOutputBase), rather than reading it (holds an FBindableValueBase)
		bool bOutput = false;
	};

	// Returns false if parameters deriving from ParameterBaseType (exactly, as for the binding menu registration) can't bind to UAF variables.
	// bWrite selects the binding used by output only columns.
	bool GetVariableBindingRules(const UScriptStruct* ParameterBaseType, bool bWrite, FVariableBindingRules& OutRules);

	// The asset and every variable source it references (already flattened by compile): assets and native structs.
	// RigVM assets are skipped, as their variables don't live in UAF property bags.
	void CollectVariableProviders(const UUAFRigVMAsset* InAsset, TArray<const UObject*>& OutVariableProviders);

	// Every variable provider a chooser's UAF Variables Parameter names: its assets with their sources, and its pickable native shared variable structs.
	// Listed structs that aren't pickable are skipped, and added to OutSkippedStructs when given.
	void CollectVariableProviders(const FUAFSharedVariablesContext& InContext, TArray<const UObject*>& OutVariableProviders, TArray<const UScriptStruct*>* OutSkippedStructs = nullptr);

	// The property bag structs holding a variable provider's Internal (and Local), Input and Output variables.  Any may be null.
	void GetVariableProviderStructs(const UObject* VariableProvider, UStruct*& OutInternalStruct, UStruct*& OutInputStruct, UStruct*& OutOutputStruct);

	// Can a variable (or member of a variable) be bound.  InBindingChain is [context index, variable, member path...] and Property is the
	// last element's property.  SharedVariables is the variable provider if it's an asset (null for native structs).
	bool CanBindVariableProperty(const FVariableBindingRules& Rules, const UUAFRigVMAsset* SharedVariables, const FProperty* Property, TConstArrayView<FBindingChainElement> InBindingChain);

	// Polymorphic input bindables (enum, object, struct) carry the bound enum, class or struct, which the chooser uses to type the values
	// in the parameter's column.  BindableStruct is the struct type of Bindable.
	void ApplyBoundType(const UScriptStruct* BindableStruct, FBindableValueBase& Bindable, const FAnimNextParamType& BoundType);
}
