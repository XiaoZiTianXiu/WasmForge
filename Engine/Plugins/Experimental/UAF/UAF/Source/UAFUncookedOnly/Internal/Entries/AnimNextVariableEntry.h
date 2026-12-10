// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextRigVMAssetEntry.h"
#include "IAnimNextRigVMExportInterface.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Param/ParamType.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Logging/StructuredLog.h"
#include "Variables/AnimNextVariableBinding.h"
#include "AnimNextVariableEntry.generated.h"

class UUAFRigVMAssetEditorData;
class UUAFSystem_EditorData;
class UUAFSharedVariables_EditorData;
class UAnimNextVariableBinding;
class UUAFSharedVariablesEntry;
class FAnimationAnimNextRuntimeTest_Variables;

namespace UE::UAF::Editor
{
	class FVariableCustomization;
	class FVariableBindingPropertyCustomization;
	class FUniversalObjectLocatorBindingCustomization;
	class FVariablesOutlinerMode;
	class SAddVariablesDialog;
	class FVariablesOutlinerHierarchy;
	class SVariablesOutlinerValue;
	class SVariablesOutlinerScope;
	class FAnimNextEditorModule;
	class SVariablesOutlinerEntryLabel;
	class SVariablesOutlinerAssetLabel;
	class SVariablesOutlinerCategoryLabel;
	struct FVariablesOutlinerCategoryItem;
	struct FVariablesOutlinerEntryItem;
	class FVariablesOutlinerMode;
	class FUAFUserDefinedTypeChangeHelper;
	class SBindableValueDropTarget;
}

namespace UE::UAF::Tests
{
	class FEditor_Variables;
	class FVariables_UOLBindings;
	class FVariables_UOLBindingsFailureFallback;
	class FVariables_BoundNonInputCompile;
	class FEditor_AnimGraph_Variables;
	class FDataInterfaceCompile;
	class FVariableReferenceTest;
}

namespace UE::UAF::UncookedOnly
{
	struct FPublicVariablesImpl;
	struct FUtils;
	struct FVariableBagBuilder;
	class FModule;
}

UCLASS(MinimalAPI, Category = "Variables", DisplayName = "Variable")
class UAnimNextVariableEntry : public UUAFRigVMAssetEntry, public IUAFRigVMVariableInterface, public IUAFRigVMExportInterface
{
	GENERATED_BODY()

	friend class SUAFDiff;
	friend class UUAFRigVMAssetEditorData;
	friend class UUAFSystem_EditorData;
	friend class UUAFSharedVariables_EditorData;
	friend class UUAFSharedVariablesEntry;
	friend class UAnimNextStateTreeTreeEditorData;
	friend class UE::UAF::Tests::FEditor_Variables;
	friend class UE::UAF::Tests::FEditor_AnimGraph_Variables;
	friend class UE::UAF::Tests::FVariables_UOLBindings;
	friend class UE::UAF::Tests::FVariables_UOLBindingsFailureFallback;
	friend class UE::UAF::Tests::FVariables_BoundNonInputCompile;
	friend class FAnimationAnimNextRuntimeTest_Variables;
	friend class UE::UAF::Editor::FVariableCustomization;
	friend class UE::UAF::Editor::FVariableBindingPropertyCustomization;
	friend class UE::UAF::Editor::FUniversalObjectLocatorBindingCustomization;
	friend class UE::UAF::Editor::FVariablesOutlinerMode;
	friend class UE::UAF::Editor::SAddVariablesDialog;
	friend class UE::UAF::Editor::SVariablesOutlinerValue;
	friend class UE::UAF::Editor::FVariablesOutlinerHierarchy;
	friend struct UE::UAF::UncookedOnly::FUtils;
	friend struct UE::UAF::UncookedOnly::FVariableBagBuilder;
	friend struct UE::UAF::UncookedOnly::FPublicVariablesImpl;
	friend class UE::UAF::Editor::FAnimNextEditorModule;
	friend struct FAnimNextSchemaAction_PromoteToVariable;
	friend class UE::UAF::Editor::SVariablesOutlinerEntryLabel;
	friend class UE::UAF::Editor::SVariablesOutlinerAssetLabel;
	friend class UE::UAF::Editor::SVariablesOutlinerCategoryLabel;
	friend class UAnimNextAssetFindReplaceVariables;
	friend struct UE::UAF::Editor::FVariablesOutlinerCategoryItem;
	friend struct UE::UAF::Editor::FVariablesOutlinerEntryItem;
	friend class UE::UAF::Editor::FVariablesOutlinerMode;
	friend class UE::UAF::UncookedOnly::FModule;
	friend class UE::UAF::Tests::FVariableReferenceTest;
	friend class UE::UAF::Editor::FUAFUserDefinedTypeChangeHelper;
	friend class UE::UAF::Editor::SBindableValueDropTarget;
	friend class UE::UAF::Editor::SVariablesOutlinerScope;
	friend struct FAssetVariableTests;


	UAnimNextVariableEntry();

	// UObject interface
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostDuplicate(bool bDuplicateForPIE) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	// IAnimNextRigVMExportInterface interface
	virtual FAnimNextParamType GetExportType() const override;
	virtual FName GetExportName() const override;

	// UUAFRigVMAssetEntry interface
	virtual FName GetEntryName() const override;
	virtual void SetEntryName(FName InName, bool bSetupUndoRedo = true) override;
	virtual FText GetDisplayName() const override;
	virtual FText GetDisplayNameTooltip() const override;

	// IAnimNextRigVMVariableInterface interface
	virtual FAnimNextParamType GetType() const override;
	virtual bool SetType(const FAnimNextParamType& InType, bool bSetupUndoRedo = true) override;
	virtual FName GetVariableName() const override;
	virtual void SetVariableName(FName InName, bool bSetupUndoRedo = true) override;
	virtual EUAFVariableScope GetVariableScope() const override;
	virtual bool SetVariableScope(EUAFVariableScope InScope, bool bSetupUndoRedo = true) override;
	virtual bool SetDefaultValue(TConstArrayView<uint8> InValue, bool bSetupUndoRedo = true) override;
	virtual bool SetDefaultValueFromString(const FString& InDefaultValue, bool bSetupUndoRedo = true) override;
	virtual const FInstancedPropertyBag& GetPropertyBag() const override;
	virtual bool GetDefaultValue(const FProperty*& OutProperty, TConstArrayView<uint8>& OutValue) const override;
	virtual bool GetDefaultValueString(FString& OutValueString) const override;
	virtual void SetBindingType(UScriptStruct* InBindingTypeStruct, bool bSetupUndoRedo = true) override;
	virtual void SetBinding(TInstancedStruct<FAnimNextVariableBindingData>&& InBinding, bool bSetupUndoRedo = true) override;
	virtual TConstStructView<FAnimNextVariableBindingData> GetBinding() const override;
	virtual FStringView GetVariableCategory() const override;
	virtual void SetVariableCategory(FStringView InCategoryName, bool bSetupUndoRedo = true) override;
	virtual const FGuid& GetGuid() const override { return Guid; }

	// Set the default value
	template<typename ValueType>
	bool SetDefaultValue(const ValueType& InValue, bool bSetupUndoRedo = true)
	{
		const FPropertyBagPropertyDesc* Desc = DefaultValue.FindPropertyDescByName(IUAFRigVMVariableInterface::ValueName);
		if(Desc == nullptr)
		{
			UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::SetDefaultValue: Could not find default value in property bag");
			return false;
		}

		FAnimNextParamType SuppliedType = FAnimNextParamType::GetType<ValueType>();
		FAnimNextParamType InternalType = FAnimNextParamType(Desc->ValueType, Desc->ContainerTypes.GetFirstContainerType(), Desc->ValueTypeObject);
		if(SuppliedType != InternalType)
		{
			UE_LOGFMT(LogAnimation, Error, "UAnimNextVariableEntry::SetDefaultValue: Mismatched types");
			return false;
		}

		return SetDefaultValue(TConstArrayView<uint8>((uint8*)&InValue, sizeof(ValueType)), bSetupUndoRedo);
	}

	/** Scope of this variable: external input, cross-asset internal, or asset-local */
	UPROPERTY(EditAnywhere, Category = "Variable")
	EUAFVariableScope Scope = EUAFVariableScope::Local;

	/** Parameter name we reference */
	UPROPERTY(VisibleAnywhere, Category = "Variable")
	FName ParameterName;

	/** The variable's type */
	UPROPERTY(EditAnywhere, Category = "Variable")
	FAnimNextParamType Type = FAnimNextParamType::GetType<bool>();

	/** Binding data */
	UPROPERTY(EditAnywhere, Category = "Variable")
	FAnimNextVariableBinding Binding;

	/** Comment to display in editor */
	UPROPERTY(EditAnywhere, Category = "Variable", meta=(MultiLine))
	FString Comment;

	/** Category this variable should be assigned to */
	UPROPERTY(EditAnywhere, Category = "Variable")
	FString Category;

	/** Property bag holding the default value of the variable */
	UPROPERTY()
	FInstancedPropertyBag DefaultValue;
	
	/** Stable (unique) Guid used to reference variable without requiring ParameterName */
	UPROPERTY()
	FGuid Guid;
};
