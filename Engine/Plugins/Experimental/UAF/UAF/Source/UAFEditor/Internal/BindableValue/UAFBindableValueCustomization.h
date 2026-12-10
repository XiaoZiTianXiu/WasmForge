// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Variables/VariablePickerArgs.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/NotNull.h"
#include "Param/ParamType.h"
#include "BindingPropertyUtils.h"
#include "PropertyHandle.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Styling/SlateColor.h"

struct FAssetData;
struct FBindableValueBase;
struct FUAFPropertyBinding;
struct FSlateBrush;
class SWidget;
class UScriptStruct;
class UUAFRigVMAsset;
class URigVMGraph;
enum class ERigVMGraphNotifType : uint8;

namespace UE::Workspace { class IWorkspaceEditor; }

namespace UE::UAF::Editor
{

// A property handle to one bindable per selected object.
// It points either at the bindable or at the FInstancedStruct holding a function argument's value, and hides which.
class FBindablePropertyHandle
{
public:
	FBindablePropertyHandle() = default;
	explicit UAFEDITOR_API FBindablePropertyHandle(const TSharedPtr<IPropertyHandle>& InHandle);

	// Whether the handle points at an FInstancedStruct rather than directly at a bindable.
	bool IsInstancedStructBindable() const;

	// The FBindableValueBase subclass of the first selected object.
	const UScriptStruct* GetBindableStruct() const;

	// The FBindableValueBase subclass behind one raw entry of the handle.
	const UScriptStruct* GetRawBindableStruct(const void* InRawData) const;

	// The bindable behind one raw entry of the handle.
	const FBindableValueBase* ResolveRaw(const void* InRawData) const;

	// Calls Func with each selected bindable until it returns false.
	template<typename FuncType>
	void ForEachConst(FuncType&& Func) const;

	// Whether the first selected bindable has a binding.
	bool FirstHasBinding() const;

	// Text for the handle's SetPerObjectValues, wrapped in an FInstancedStruct when the handle points at one.
	// Every member is written, so an empty binding still clears the destination's binding.
	UAFEDITOR_API FString ExportText(TNotNull<const UScriptStruct*> InBindableStruct, TNotNull<const uint8*> InBindableMemory) const;

private:
	// The struct type of the property the handle points at, or null when it is not a struct.
	const UScriptStruct* GetPropertyStruct() const;

	TSharedPtr<IPropertyHandle> Handle;
	bool bIsInstancedStructBindable = false;
};

/**
 * Property type customization for FBindableValueBase subclasses
 * (FBindableBool, FBindableFloat, FBindableDouble, etc.).
 */
class FBindableValueCustomization : public IPropertyTypeCustomization
{
public:
	FBindableValueCustomization() = default;
	explicit FBindableValueCustomization(TWeakPtr<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor);
	virtual ~FBindableValueCustomization() override;

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	/**
	 * Returns true if the picker should restrict results to the bindable's
	 * currently-resolved type. Returns false for RequireBinding polymorphic
	 * bindables (FBindableEnum / FBindableStruct / FBindableObject) so the
	 * user can switch to a different enum / struct / object class without
	 * first clearing the binding (which isn't possible when binding is required).
	 * Null BindableStruct returns true via an early return.
	 */
	static UAFEDITOR_API bool ShouldApplyPickerTypeFilter(const UScriptStruct* BindableStruct, bool bRequireBinding);

	/**
	 * Meta tag keys that restrict the element type of a TArray<FBindableStruct> /
	 * TArray<FBindableObject>. Array elements are default-constructed, so unlike single
	 * properties they cannot have their StructClass/ObjectClass set from a node constructor.
	 * These keys carry the path of the allowed type (e.g. "/Script/Engine.TransformTrajectory")
	 * and the customization stamps it onto each element. The lookup transparently reads the tag
	 * from the parent array property (see FPropertyNode::GetMetaDataProperty).
	 */
	static UAFEDITOR_API const FName BindableStructTypeMetaKey;
	static UAFEDITOR_API const FName BindableObjectTypeMetaKey;

	/**
	 * The engine meta tag that restricts an object picker to assets with the specified asset registry tags, for
	 * example RequiredAssetDataTags="InputKind=Modifier". The engine picker reads it from ConstantValue, so the
	 * customization applies the tag of a FBindableObject property itself.
	 */
	static UAFEDITOR_API const FName RequiredAssetDataTagsMetaKey;

	// Parses a RequiredAssetDataTags value in the format of the engine picker: "Tag=Value,Tag". A tag without a value
	// requires an empty value, as in the engine picker. As in the engine picker, white space is not trimmed and
	// DisallowedAssetDataTags is not supported. "Tag=A=B" gives the value "A=B", where the engine picker asserts
	[[nodiscard]] static UAFEDITOR_API TArray<TPair<FName, FString>> ParseRequiredAssetDataTags(const FString& MetaValue);

	// Returns whether AssetData has each tag of RequiredTags with its value, so that the object picker can offer it
	[[nodiscard]] static UAFEDITOR_API bool HasRequiredAssetDataTags(const FAssetData& AssetData, TConstArrayView<TPair<FName, FString>> RequiredTags);

	// Returns the asset filter of the object picker for the RequiredAssetDataTags meta tag of PropertyHandle: it returns
	// true for an asset that the picker must hide. Returns an unset function when the property has no such tag. For an
	// array element, the tag comes from the array property
	[[nodiscard]] static UAFEDITOR_API TFunction<bool(const FAssetData&)> MakeRequiredAssetDataTagsFilter(const IPropertyHandle& PropertyHandle);

private:
	const FBindableValueBase* GetFirstBindable() const;

	template<typename T>
	const T* GetFirstTypedBindable() const
	{
		return GetBindableValueScriptStruct() == T::StaticStruct() ? static_cast<const T*>(GetFirstBindable()) : nullptr;
	}

	// Returns the FBindableValueBase subclass being customized
	const UScriptStruct* GetBindableValueScriptStruct() const;
	template<typename BindableType>
	bool IsBindableA() const
	{
		return GetBindableValueScriptStruct() == BindableType::StaticStruct();
	}
	
	const UScriptStruct* GetBindableStructType() const;
	bool HasValidBindableStructType() const;
	const UClass* GetBindableObjectClass() const;
	const UEnum* GetBindableEnumClass() const;

	// The first selected object's active binding, or null when unbound.
	const FUAFPropertyBinding* GetFirstBinding() const;
	// Whether the first selected object has an active binding (multi-select divergence is surfaced separately).
	bool HasBinding() const;
	bool IsBindingFunction() const;
	// Whether the first selected object's binding sources from a different asset than this bindable
	bool IsBindingExternal() const;

	// Whether the return type of the binding requires coercion to target value type
	bool IsBindingCoerced() const;

	// Applies Mutate to a copy of each selected bindable.
	// When Mutate reports a change for any of them, every copy is written back as text in one call.
	// This gives one undo step and one notification, and each selected object keeps its own values.
	// Nothing is written when a selected object has no data, because SetPerObjectValues stops at that object.
	// Nothing is written either when a selected function argument holds a different bindable type than the first one.
	// Pass EPropertyValueSetFlags::NotTransactable for writes that the user did not make, so they add no undo step.
	template <typename BindableType>
	void ApplyBindableViaFormattedString(TFunctionRef<bool(BindableType*)> Mutate, EPropertyValueSetFlags::Type Flags = EPropertyValueSetFlags::DefaultFlags)
	{
		const UScriptStruct* StructType = GetBindableValueScriptStruct();
		if (!PropertyHandle.IsValid() || StructType == nullptr)
		{
			return;
		}

		check(StructType->IsChildOf(BindableType::StaticStruct()));

		TArray<FString> PerObjectValues;
		bool bApply = false;
		bool bHasMissingData = false;
		PropertyHandle->EnumerateConstRawData([this, StructType, &Mutate, &PerObjectValues, &bApply, &bHasMissingData](const void* RawData, const int32, const int32) -> bool
		{
			const FBindableValueBase* Bindable = BindableHandle.ResolveRaw(RawData);
			if (Bindable == nullptr || BindableHandle.GetRawBindableStruct(RawData) != StructType)
			{
				bHasMissingData = true;
				return false;
			}

			FStructOnScope CopyBuf(StructType);
			StructType->CopyScriptStruct(CopyBuf.GetStructMemory(), Bindable);
			bApply |= Mutate(reinterpret_cast<BindableType*>(CopyBuf.GetStructMemory()));
			PerObjectValues.Add(BindableHandle.ExportText(StructType, CopyBuf.GetStructMemory()));
			return true;
		});

		if (bApply && !bHasMissingData)
		{
			PropertyHandle->SetPerObjectValues(PerObjectValues, Flags);
		}
	};

	// Sets InBinding on every selected bindable, and InEnumClass on every selected FBindableEnum when it is not null.
	void ApplyBinding(FUAFPropertyBinding InBinding, UEnum* InEnumClass);

	FText GetBindingDisplayName() const;
	FText BuildBindingTooltip(const FUAFPropertyBinding& InBinding) const;
	const FSlateBrush* GetBindingTypeIconBrush() const;
	FSlateColor GetBindingTypeColor() const;
	const FSlateBrush* GetBindingIndicatorBrush() const;
	FSlateColor GetBindingIndicatorColor() const;
	FText GetBindingIndicatorTooltip() const;

	// Builds the per-type constant-value widget (enum combo / struct label / object picker / generic value)
	TSharedRef<SWidget> BuildConstantValueWidget();

	// Gathers the objects driving the binding context: the details' selected objects, or the handle's outer objects.
	void GatherContextObjects(TArray<TWeakObjectPtr<UObject>>& OutObjects) const;

	// Resolves the primary asset being edited -- the first UAF asset (self or outer) among the context objects. Sticky: a no-op once set.
	void ResolveCurrentRigVMAsset();

	// Populates ContextFilterAssets from the context objects (self/outer assets) plus their referenced variable assets.
	void CollectContextFilterAssets();

	// Resolves underlying currently customized UAF parameter type 
	FAnimNextParamType GetBindableParamType() const;

	// Cached (perf costly) binding display state, recomputed on AR / RigVM updates
	UncookedOnly::EBindingValidationResult CachedValidationResult = UncookedOnly::EBindingValidationResult::Valid;
	FName CachedFunctionDisplayName;
	FAnimNextParamType CachedBindingSourceType;
	FString CachedSubPropertyDisplayPath;

	void RecomputeBindingDisplay();
	
	// Set from the "RequireBinding" UPROPERTY meta tag; hides the constant value widget and forces the user to pick a binding.
	bool bHasRequiredBindingMetadataTag = false;
	bool bMultipleValues = false;
	bool bIsContextSensitive = true;

	// Reacts to AR changes for the source asset to reflects deleted/renamed/retyped functions and variables
	void HandleAssetRegistryUpdated(const FAssetData& InAssetData);

	// Immediate (pre-save) refresh: reacts to using-asset graph edits (deleted/renamed function or variable) so the
	// warning updates without waiting for a save-time asset-registry retag.
	void HandleGraphModified(ERigVMGraphNotifType InNotifType, URigVMGraph* InGraph, UObject* InSubject);

	void RefreshDetailsView() const;
	void SubscribeToRigVMAssetChanges();
	FDelegateHandle OnAssetUpdatedHandle;

	// Owning Workspace editor for this details customization
	TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor;
	
	void HandleGoToBinding() const;
	void HandleRemoveBinding();

	void BuildFunctionArgumentRows(IDetailChildrenBuilder& ChildBuilder);

	void HandleUpdateArguments();

	TSharedPtr<IPropertyHandle> PropertyHandle;

	// PropertyHandle's view of the bindables it points at, built once in CustomizeHeader.
	FBindablePropertyHandle BindableHandle;

	TSharedPtr<IPropertyHandle> ConstantValueHandle;

	// The bindable's Binding member, which holds the function arguments.
	TSharedPtr<IPropertyHandle> BindingHandle;

	TSharedPtr<IPropertyUtilities> PropertyUtilities;
	TArray<TWeakObjectPtr<const UUAFRigVMAsset>> ContextFilterAssets;
	TWeakObjectPtr<UUAFRigVMAsset> CurrentRigVMAsset;
};

// Shows an FUAFFunctionArgument as its bindable value, in a row named after the argument.
// Reset to Default gives the argument its function input's default value and keeps the argument's name.
class FUAFFunctionArgumentCustomization : public IPropertyTypeCustomization
{
public:
	FUAFFunctionArgumentCustomization() = default;
	explicit FUAFFunctionArgumentCustomization(TWeakPtr<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor);

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

private:
	bool IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> InPropertyHandle) const;
	void ResetToDefault(TSharedPtr<IPropertyHandle> InPropertyHandle);

	TSharedPtr<FBindableValueCustomization> ValueCustomization;
	TSharedPtr<IPropertyHandle> ValueHandle;
	TSharedPtr<IPropertyUtilities> PropertyUtilities;
	TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor;

	// The value Reset to Default writes, or empty when the argument names none of its function's inputs.
	TInstancedStruct<FBindableValueBase> DefaultValue;
};

inline bool FBindablePropertyHandle::IsInstancedStructBindable() const
{
	return bIsInstancedStructBindable;
}

inline const FBindableValueBase* FBindablePropertyHandle::ResolveRaw(const void* InRawData) const
{
	if (InRawData == nullptr)
	{
		return nullptr;
	}
	
	return bIsInstancedStructBindable
		? static_cast<const FInstancedStruct*>(InRawData)->GetPtr<FBindableValueBase>()
		: static_cast<const FBindableValueBase*>(InRawData);
}

template<typename FuncType>
void FBindablePropertyHandle::ForEachConst(FuncType&& Func) const
{
	if (Handle.IsValid())
	{
		Handle->EnumerateConstRawData([this, &Func](const void* RawData, const int32, const int32) -> bool
		{
			const FBindableValueBase* Bindable = ResolveRaw(RawData);
			return Bindable != nullptr ? Func(*Bindable) : true;
		});
	}
}

} // namespace UE::UAF::Editor
