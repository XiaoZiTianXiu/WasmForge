// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindingPropertyUtils.h"
#include "Variables/VariablePickerArgs.h"

class UUAFRigVMAsset;
class FDragDropOperation;
class URigVMGraph;
struct FAssetData;
enum class ERigVMGraphNotifType : uint8;
namespace UE::Workspace { class IWorkspaceEditor; }
namespace UE::UAF::Tests { struct FOutputCustomizationTestAccess; }

namespace UE::UAF::Editor
{

class UAFEDITOR_API FBindableOutputCustomization : public IPropertyTypeCustomization
{
public:
	FBindableOutputCustomization() = default;
	explicit FBindableOutputCustomization(TWeakPtr<Workspace::IWorkspaceEditor> InWorkspaceEditor);
	virtual ~FBindableOutputCustomization() override;
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InHandle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InHandle, IDetailChildrenBuilder& Children, IPropertyTypeCustomizationUtils& Utils) override;

private:
	friend struct UE::UAF::Tests::FOutputCustomizationTestAccess;

	const FBindableOutputBase* GetValue() const;
	FAnimNextParamType GetValueType() const;

	// Struct, enum or class fixed by property metadata or the C++ default; null when the pick decides.
	const UObject* ResolveDeclaredTypeObject() const;
	bool CanTarget(const FAnimNextVariableReference& Reference) const;
	bool CanBind(const FUAFOutputPropertyBinding& InBinding) const;
	void Pick(const FUAFOutputPropertyBinding& InBinding);
	void Apply(TFunctionRef<void(FBindableOutputBase&)> InMutation, TFunctionRef<void()> InPrepare);
	void UpdateType(FBindableOutputBase& Value);
	void ClearBinding();
	void GoToBinding() const;
	FVariablePickerArgs MakePickerArgs();
	TOptional<FAnimNextVariableReference> ResolveDrop(const TSharedPtr<FDragDropOperation>& Operation) const;
	void RecomputeBindingDisplay();
	void RefreshBindingState();
	void HandleAssetRegistryUpdated(const FAssetData& InAssetData);
	void HandleGraphModified(ERigVMGraphNotifType InType, URigVMGraph* InGraph, UObject* InSubject);
	FText GetBindingDisplayName() const;
	FText GetBindingTooltip() const;
	bool IsBindingCoerced() const;

	TSharedPtr<IPropertyHandle> Handle;
	TSharedPtr<IPropertyUtilities> PropertyUtilities;
	TWeakObjectPtr<UUAFRigVMAsset> UsingAsset;
	TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor;
	TArray<TWeakObjectPtr<const UUAFRigVMAsset>> ContextFilterAssets;
	const UScriptStruct* WrapperType = nullptr;
	TWeakObjectPtr<const UObject> DeclaredTypeObject;
	FDelegateHandle OnAssetUpdatedHandle;
	bool bMultipleValues = false;
	bool bIsContextSensitive = true;
	UncookedOnly::EBindingValidationResult CachedValidationResult = UncookedOnly::EBindingValidationResult::Valid;
	FAnimNextParamType CachedTargetType;
	FString CachedSubPropertyDisplayPath;
};

} // namespace UE::UAF::Editor
