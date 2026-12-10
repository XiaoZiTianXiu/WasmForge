// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Variables/VariablePickerArgs.h"

class IPropertyHandle;
class IPropertyUtilities;
class IPropertyTypeCustomization;
class UUAFRigVMAsset;
struct FPropertyBindingPath;
namespace UE::Workspace { class IWorkspaceEditor; }

namespace UE::UAF::Editor
{

// Shared editor mechanics for Input value sources and Output destinations.
struct FBindableCustomizationUtils
{
	static void GatherContextObjects(
		const TSharedPtr<IPropertyHandle>& InPropertyHandle,
		const TSharedPtr<IPropertyUtilities>& InPropertyUtilities,
		TArray<TWeakObjectPtr<UObject>>& OutObjects);
	static UUAFRigVMAsset* ResolveCurrentAsset(TConstArrayView<TWeakObjectPtr<UObject>> InObjects);
	static void CollectContextFilterAssets(TConstArrayView<TWeakObjectPtr<UObject>> InObjects, TArray<TWeakObjectPtr<const UUAFRigVMAsset>>& OutAssets);
	static FString GetSubPropertyDisplayPath(const FAnimNextVariableReference& InVariable, const FPropertyBindingPath& InPath);
	static bool IsCoercionWarning(const FAnimNextParamType& InSourceType, const FAnimNextParamType& InTargetType);
	// InAssets and bInOutIsContextSensitive must outlive the picker; they are members of InOwner.
	static void ConfigureContextFilter(
		FVariablePickerArgs& OutArgs,
		const TSharedRef<IPropertyTypeCustomization>& InOwner,
		const TArray<TWeakObjectPtr<const UUAFRigVMAsset>>& InAssets,
		bool& bInOutIsContextSensitive,
		EAnimNextExportedVariableFlags InExcludedFlags = EAnimNextExportedVariableFlags::NoFlags);
	static TSharedPtr<Workspace::IWorkspaceEditor> GetWorkspaceEditor(const UObject* InAsset, const TWeakPtr<Workspace::IWorkspaceEditor>& InWorkspaceEditor);

	// Dependency authoring and property mutation belong to the same undo transaction.
	static void ApplyBindingEdit(
		const TSharedPtr<IPropertyHandle>& InHandle,
		const FText& InTransactionText,
		TFunctionRef<void()> InPrepare,
		TFunctionRef<void(void*)> InMutation);
};

} // namespace UE::UAF::Editor
