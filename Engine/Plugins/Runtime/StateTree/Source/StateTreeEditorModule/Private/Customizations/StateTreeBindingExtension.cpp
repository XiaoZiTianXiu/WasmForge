// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeBindingExtension.h"

#include "ScopedTransaction.h"
#include "DetailLayoutBuilder.h"
#include "Features/IModularFeatures.h"
#include "IPropertyAccessEditor.h"
#include "IPropertyUtilities.h"
#include "Misc/ScopeExit.h"
#include "StateTreeBindingQuery.h"
#include "StateTreeBindingQueryPrivate.h"
#include "PropertyBindingBindingCollectionOwner.h"
#include "StateTreeEditorPropertyBindings.h"
#include "StateTreeEditorStyle.h"
#include "StateTreeGraphSchema.h"
#include "StateTreeNodeBase.h"
#include "StateTreeTaskBase.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "StateTreePropertyRef.h"
#include "StateTreePropertyRefHelpers.h"
#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_6
#include "IPropertyUtilities.h"
#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_6
#include "IDetailChildrenBuilder.h"
#include "IStructureDataProvider.h"
#include "PropertyBindingExtension.h"
#include "Customizations/StateTreeEditorNodeUtils.h"
#include "StateTreeEditorData.h"
#include "StateTreeDelegate.h"
#include "StateTreeEditorDataClipboardHelpers.h"

#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "Styling/StyleColors.h"

#define LOCTEXT_NAMESPACE "StateTreeEditor"

namespace UE::StateTree::PropertyBinding
{

/**
 * Information for the types gathered from a FStateTreePropertyRef property meta-data 
 * Kept this type to facilitate introduction of base type FPropertyInfoOverride.
 */
struct FRefTypeInfo : UE::PropertyBinding::FPropertyInfoOverride
{
};


UObject* FindEditorBindingsOwner(UObject* InObject)
{
	UObject* Result = nullptr;

	for (UObject* Outer = InObject; Outer; Outer = Outer->GetOuter())
	{
		IStateTreeEditorPropertyBindingsOwner* BindingOwner = Cast<IStateTreeEditorPropertyBindingsOwner>(Outer);
		if (BindingOwner)
		{
			Result = Outer;
			break;
		}
	}
	return Result;
}

UObject* FindStateOrEditorDataOwner(UObject* InObject)
{
	UObject* Result = nullptr;

	for (UObject* Outer = InObject; Outer; Outer = Outer->GetOuter())
	{
		if (Outer->IsA<UStateTreeEditorData>() || Outer->IsA<UStateTreeState>())
		{
			Result = Outer;
			break;
		}
	}

	return Result;
}

using UE::StateTree::Editor::Bindings::IsDelegateDispatcherProperty;
using UE::StateTree::Editor::Bindings::IsDelegateListenerProperty;

static bool CanTargetBindToTaskCompletion(const FProperty* InProperty)
{
	return IsDelegateListenerProperty(InProperty);
}

static bool IsSourceTaskCompletionNode(const UStruct* SourceStruct)
{
	// Can only bind to task (or global task) template node.
	//The InstanceData struct is also in the GetAccessibleStructs array.
	return SourceStruct != nullptr && SourceStruct->IsChildOf(FStateTreeTaskBase::StaticStruct());
}


FOnStateTreePropertyBindingChanged STATETREEEDITORMODULE_API OnStateTreePropertyBindingChanged;

struct FStateTreeCachedBindingData : public FStateTreeBindingAdapter, TSharedFromThis<FStateTreeCachedBindingData>
{
	friend FStateTreeBindingExtension;

	using Super = FStateTreeBindingAdapter;

	FStateTreeCachedBindingData(IPropertyBindingBindingCollectionOwner* InPropertyBindingsOwner, const FPropertyBindingPath& InTargetPath,
		const TSharedPtr<const IPropertyHandle>& InPropertyHandle,
		const TConstArrayView<TInstancedStruct<FPropertyBindingBindableStructDescriptor>>& InAccessibleStructs)
		: Super(InPropertyBindingsOwner, InTargetPath, InPropertyHandle, InAccessibleStructs)
	{
		const IStateTreeEditorPropertyBindingsOwner* Owner = CastChecked<IStateTreeEditorPropertyBindingsOwner>(InPropertyBindingsOwner);
		bIsOutputBinding = UE::StateTree::Editor::Bindings::IsOutputBindingTarget(*Owner, InTargetPath);
	}

	virtual TNotNull<const UEdGraphSchema_K2*> GetEdGraphSchema() const override
	{
		return GetDefault<UE::StateTree::Editor::UEdGraphSchema_StateTree>();
	}

	virtual void SetBindingInternal(TConstStructView<FPropertyBindingBindableStructDescriptor> InDescriptor,
		FPropertyBindingPath& InOutSourcePath, const FPropertyBindingPath& InTargetPath) override
	{
		IStateTreeEditorPropertyBindingsOwner* Owner = CastChecked<IStateTreeEditorPropertyBindingsOwner>(GetOwner());

		FStateTreePropertyPathBinding Binding(InOutSourcePath, InTargetPath, false);
		if (NextCompletionCondition.IsSet())
		{
			Binding.SetCompletionBinding(NextCompletionCondition.GetValue());
			NextCompletionCondition.Reset();
		}

		UE::StateTree::Editor::Bindings::Private::ApplyValidatedBinding(*Owner, Binding);

		if (const FStateTreePropertyPathBinding* Stored = UE::StateTree::Editor::Bindings::FindBinding(*Owner, InTargetPath))
		{
			InOutSourcePath = Stored->GetSourcePath();
		}

		UpdateData();
	}

	// Command validation shows refusal toasts; do not use it for menu enablement.
	virtual bool ValidateBinding(
		TConstStructView<FPropertyBindingBindableStructDescriptor> InDescriptor,
		const FPropertyBindingPath& InSourcePath,
		const FPropertyBindingPath& InTargetPath,
		const UE::PropertyBinding::FPropertyCreationDescriptor* InNewParameter) const override
	{
		const IStateTreeEditorPropertyBindingsOwner* Owner = Cast<IStateTreeEditorPropertyBindingsOwner>(GetOwner());
		if (Owner == nullptr || Owner->GetPropertyEditorBindings() == nullptr)
		{
			return false;
		}

		FStateTreePropertyPathBinding Binding(InSourcePath, InTargetPath, false);
		if (NextCompletionCondition.IsSet())
		{
			Binding.SetCompletionBinding(NextCompletionCondition.GetValue());
		}

		const FStateTreeEditorResult Result = InNewParameter != nullptr
			? UE::StateTree::Editor::Bindings::CanBindToNewParameter(*Owner, InDescriptor.Get().ID, *InNewParameter, InTargetPath)
			: UE::StateTree::Editor::Bindings::CanBind(*Owner, Binding);
		if (!Result.bSuccess && !Result.Messages.IsEmpty())
		{
			UE::StateTreeEditor::AddErrorNotification(Result.Messages[0].Message);
		}

		return Result.bSuccess;
	}

	virtual void RemoveBinding(const FPropertyBindingBindingCollection::ESearchMode RemoveMode) override
	{
		if (IStateTreeEditorPropertyBindingsOwner* Owner = Cast<IStateTreeEditorPropertyBindingsOwner>(GetOwner()))
		{
			const FScopedTransaction Transaction(LOCTEXT("BindingData_RemoveBinding", "Remove Binding"));
			if (UE::StateTree::Editor::Bindings::ClearBinding(*Owner, GetTargetPath(), RemoveMode).bSuccess)
			{
				UpdateData();
			}
		}
	}

	virtual void WithTaskCompletionCondition(UE::StateTree::ETaskCompletionCondition Condition, TFunctionRef<void()> InAction) override
	{
		NextCompletionCondition = Condition;
		ON_SCOPE_EXIT
		{
			NextCompletionCondition.Reset();
		};
		InAction();
	}

	virtual void UpdatePropertyReferenceTooltip(const FProperty& InProperty, FTextBuilder& InOutTextBuilder) const override
	{
		if (InProperty.HasMetaData(PropertyRefHelpers::IsRefToArrayName))
		{
			InOutTextBuilder.AppendLineFormat(LOCTEXT("PropertyRefBindingTooltipArray", "Supported types are Array of {0}"),
				FText::FromString(InProperty.GetMetaData(PropertyRefHelpers::RefTypeName)));
		}
		else
		{
			InOutTextBuilder.AppendLineFormat(LOCTEXT("PropertyRefBindingTooltip", "Supported types are {0}"),
				FText::FromString(InProperty.GetMetaData(PropertyRefHelpers::RefTypeName)));
			if (InProperty.HasMetaData(PropertyRefHelpers::CanRefToArrayName))
			{
				InOutTextBuilder.AppendLine(LOCTEXT("PropertyRefBindingTooltipCanSupportArray", "Supports Arrays"));
			}
		}
	}

	virtual void UpdateSourcePropertyPath(const TConstStructView<FPropertyBindingBindableStructDescriptor> InDescriptor, const FPropertyBindingPath& InSourcePath, FString& OutString) override
	{
		const FStateTreeBindableStructDesc& SourceDesc = InDescriptor.Get<FStateTreeBindableStructDesc>();
		// Making first segment of the path invisible for the user if it's property function's single output property.
		if (SourceDesc.DataSource == EStateTreeBindableStructSource::PropertyFunction && GetStructSingleOutputProperty(*SourceDesc.Struct))
		{
			OutString = InSourcePath.ToString(/*HighlightedSegment*/ INDEX_NONE, /*HighlightPrefix*/ nullptr, /*HighlightPostfix*/ nullptr, /*bOutputInstances*/ false, 1);
		}
		else if (GetPropertyHandle()
			&& CanTargetBindToTaskCompletion(GetPropertyHandle()->GetProperty())
			&& InSourcePath.GetSegments().Num() == 0
			&& IsSourceTaskCompletionNode(SourceDesc.Struct))
		{
			if (const FPropertyBindingBinding* FoundBinding = FindBinding(FPropertyBindingBindingCollection::ESearchMode::Exact))
			{
				const FStateTreePropertyPathBinding* Binding = static_cast<const FStateTreePropertyPathBinding*>(FoundBinding);
				if (Binding->GetCompletionBinding().IsSet())
				{
					OutString = FString::Printf(TEXT("(%s)"), *UEnum::GetDisplayValueAsText(Binding->GetCompletionBinding().GetValue()).ToString());
				}
			}
		}
	}

	virtual void GetSourceDataViewForNewBinding(TNotNull<IPropertyBindingBindingCollectionOwner*> InBindingsOwner, TConstStructView<FPropertyBindingBindableStructDescriptor> InDescriptor, FPropertyBindingDataView& OutSourceDataView) override
	{
		const FStateTreeBindableStructDesc& SourceDesc = InDescriptor.Get<FStateTreeBindableStructDesc>();
		if (SourceDesc.DataSource == EStateTreeBindableStructSource::PropertyFunction)
		{
			OutSourceDataView = FPropertyBindingDataView(SourceDesc.Struct, nullptr);
		}
		else
		{
			Super::GetSourceDataViewForNewBinding(InBindingsOwner, InDescriptor, OutSourceDataView);
		}
	}

	virtual FPinInfo GetPinInfoForProperty(TNotNull<const FProperty*> InProperty, FPropertyBindingDataView InTargetDataView) const override
	{
		const bool bIsPropertyRef = PropertyRefHelpers::IsPropertyRef(*InProperty);
		if (bIsPropertyRef && InTargetDataView.IsValid())
		{
			FPinInfo Result = Super::GetPinInfoForProperty(InProperty, InTargetDataView);
			// Use internal type to construct PinType if it's property of PropertyRef type.
			TArray<FPropertyBindingPathIndirection> TargetIndirections;
			if (ensure(GetTargetPath().ResolveIndirectionsWithValue(InTargetDataView, TargetIndirections)))
			{
				const void* PropertyRef = TargetIndirections.Last().GetPropertyAddress();
				Result.Type = PropertyRefHelpers::GetPropertyRefInternalTypeAsPin(*InProperty, PropertyRef);
			}
			return Result;
		}

		if (IsDelegateListenerProperty(InProperty))
		{
			FPinInfo Result;
			Result.Type.PinCategory = UEdGraphSchema_K2::PC_Struct;
			Result.Type.PinSubCategoryObject = FStateTreeDelegateListener::StaticStruct();
			Result.IconBrush = FAppStyle::GetBrush("Icons.Event");
			Result.IconColor = FLinearColor::White;
			return Result;
		}

		return Super::GetPinInfoForProperty(InProperty, InTargetDataView);
	}

	virtual bool IsPropertyReference(const FProperty& InProperty) override
	{
		return PropertyRefHelpers::IsPropertyRef(InProperty);
	}

	virtual void AddPropertyInfoOverride(const FProperty& Property, TArray<TSharedPtr<const UE::PropertyBinding::FPropertyInfoOverride>>& OutPropertyInfoOverrides) const override
	{
		// Add the PropertyRef property type with its RefTypes
		const FStructProperty* StructProperty = CastField<const FStructProperty>(&Property);
		if (StructProperty && StructProperty->Struct && StructProperty->Struct->IsChildOf(FStateTreePropertyRef::StaticStruct()))
		{
			void* PropertyRefAddress = nullptr;
			if (StructProperty->Struct->IsChildOf(FStateTreeBlueprintPropertyRef::StaticStruct())
				&& GetPropertyHandle()->GetValueData(PropertyRefAddress) != FPropertyAccess::Result::Success)
			{
				PropertyRefAddress = nullptr;
			}

			const TArray<FEdGraphPinType, TInlineAllocator<1>> PinTypes = UE::StateTree::Editor::Bindings::Private::GetPropertyRefParameterTypes(
				Property, PropertyRefAddress, GetPropertyHandle()->HasMetaData(PropertyRefHelpers::CanRefToArrayName));

			for (const FEdGraphPinType& PinType : PinTypes)
			{
				TSharedRef<FRefTypeInfo> RefTypeInfo = MakeShared<FRefTypeInfo>();
				RefTypeInfo->PinType = PinType;

				FString TypeName;
				if (UObject* SubCategoryObject = PinType.PinSubCategoryObject.Get())
				{
					TypeName = SubCategoryObject->GetName();
				}
				else
				{
					TypeName = PinType.PinCategory.ToString() + TEXT(" ") + PinType.PinSubCategory.ToString();
				}

				RefTypeInfo->TypeNameText = FText::FromString(TypeName);
				OutPropertyInfoOverrides.Emplace(MoveTemp(RefTypeInfo));
			}
		}
	}

	virtual bool CanBindToContextStructInternal(const UStruct* InStruct, const int32 InStructIndex) override
	{
		const IStateTreeEditorPropertyBindingsOwner* Owner = Cast<IStateTreeEditorPropertyBindingsOwner>(GetOwner());
		if (Owner == nullptr)
		{
			return false;
		}

		const FStateTreeBindableStructDesc& Desc = GetBindableStructDescriptor(InStructIndex).Get<FStateTreeBindableStructDesc>();
		if (Desc.DataSource == EStateTreeBindableStructSource::PropertyFunction && Desc.Struct != nullptr)
		{
			if (const FProperty* Output = GetStructSingleOutputProperty(*Desc.Struct))
			{
				return CanBindToProperty(Output, {FBindingChainElement(nullptr, InStructIndex), FBindingChainElement(const_cast<FProperty*>(Output))});
			}

			return false;
		}

		return CanUseSourceChain({FBindingChainElement(nullptr, InStructIndex)})
			&& UE::StateTree::Editor::Bindings::Private::CanBindToWholeSource(Desc, *GetPropertyHandle()->GetProperty(), IsOutputBinding(), false);
	}

	bool CanUseSourceChain(TConstArrayView<FBindingChainElement> InBindingChain, const FProperty* InChildProperty = nullptr) const
	{
		const IStateTreeEditorPropertyBindingsOwner* Owner = Cast<IStateTreeEditorPropertyBindingsOwner>(GetOwner());
		if (Owner == nullptr || InBindingChain.IsEmpty())
		{
			return false;
		}

		const FStateTreeBindableStructDesc& Desc = GetBindableStructDescriptor(InBindingChain[0].ArrayIndex).Get<FStateTreeBindableStructDesc>();
		TArray<const FProperty*, TInlineAllocator<8>> Properties;
		for (const FBindingChainElement& Element : InBindingChain)
		{
			if (const FProperty* Property = Element.Field.Get<FProperty>())
			{
				Properties.Add(Property);
			}
		}

		if (InChildProperty != nullptr)
		{
			Properties.Add(InChildProperty);
		}

		FPropertyBindingDataView ExistingFunction;
		const bool bIsFunctionTemplate = Desc.DataSource == EStateTreeBindableStructSource::PropertyFunction
			&& !Owner->GetBindingDataViewByID(Desc.ID, ExistingFunction);
		const FProperty& Target = *GetPropertyHandle()->GetProperty();
		const bool bIsAccessibleForPropertyRef = PropertyRefHelpers::IsPropertyRef(Target) && !Properties.IsEmpty()
			&& PropertyRefHelpers::IsPropertyAccessibleForPropertyRef(*Properties.Last(), InBindingChain, Desc);
		return UE::StateTree::Editor::Bindings::Private::CanUseSource({Desc, Properties, bIsFunctionTemplate, bIsAccessibleForPropertyRef}, Target, IsOutputBinding());
	}

	virtual bool CanBindToProperty(const FProperty* SourceProperty, TConstArrayView<FBindingChainElement> InBindingChain) override
	{
		// The picker asks about its own target before supplying a source selection.
		if (GetPropertyHandle()->GetProperty() == SourceProperty)
		{
			return true;
		}

		return CanUseSourceChain(InBindingChain) && Super::CanBindToProperty(SourceProperty, InBindingChain);
	}

	virtual bool CanAcceptPropertyOrChildrenInternal(const FProperty& SourceProperty, TConstArrayView<FBindingChainElement> InBindingChain) override
	{
		if (!CanUseSourceChain(InBindingChain, &SourceProperty))
		{
			return false;
		}

		const FStateTreeBindableStructDesc& Desc = GetBindableStructDescriptor(InBindingChain[0].ArrayIndex).Get<FStateTreeBindableStructDesc>();
		if (Desc.DataSource == EStateTreeBindableStructSource::PropertyFunction)
		{
			// A compatible single output is already represented by the function's menu entry.
			if (const FProperty* Output = GetStructSingleOutputProperty(*Desc.Struct))
			{
				if (CanBindToProperty(Output, {FBindingChainElement(nullptr, InBindingChain[0].ArrayIndex), FBindingChainElement(const_cast<FProperty*>(Output))}))
				{
					return false;
				}
			}
		}

		return true;
	}

	virtual bool DeterminePropertiesCompatibilityInternal(
		const FProperty* InSourceProperty,
		const FProperty* InTargetProperty,
		const void* InSourcePropertyValue,
		const void* InTargetPropertyValue,
		bool& bOutAreCompatible) const override
	{
		if (InSourceProperty == nullptr || InTargetProperty == nullptr)
		{
			return false;
		}

		// An output binding copies the bound property out into what the user picked, so the roles the
		// details panel reports as source and target are the destination and the output respectively.
		const EPropertyCompatibility Compatibility = IsOutputBinding()
			? UE::StateTree::Editor::Bindings::GetOutputPropertyCompatibility(*InTargetProperty, *InSourceProperty)
			: UE::StateTree::Editor::Bindings::GetPropertyCompatibility(*InSourceProperty, *InTargetProperty, InSourcePropertyValue, InTargetPropertyValue);

		bOutAreCompatible = Compatibility != EPropertyCompatibility::Incompatible;

		return true;
	}

	virtual FText ExplainIncompatibility(
		const FProperty* InSourceProperty,
		const FProperty* InTargetProperty,
		const void* InSourcePropertyValue,
		const void* InTargetPropertyValue) const override
	{
		if (InSourceProperty == nullptr || InTargetProperty == nullptr)
		{
			return FText::GetEmpty();
		}

		const FStateTreeBindingCompatibilityResult Result = IsOutputBinding()
			? UE::StateTree::Editor::Bindings::AreOutputPropertiesCompatible(*InTargetProperty, *InSourceProperty)
			: UE::StateTree::Editor::Bindings::ArePropertiesCompatible(*InSourceProperty, *InTargetProperty, InSourcePropertyValue, InTargetPropertyValue);
		return Result.Messages.IsEmpty() ? FText::GetEmpty() : Result.Messages[0].Message;
	}

	virtual bool DeterminePropertyAndContextStructCompatibleInternal(const UStruct* SourceStruct, const FProperty* TargetProperty) const override
	{
		return TargetProperty != nullptr && UE::StateTree::Editor::Bindings::AreStructAndPropertyCompatible(SourceStruct, *TargetProperty);
	}

	virtual bool GetPropertyFunctionText(FConstStructView InPropertyFunctionStructView, FText& OutText) const override
	{
		const FStateTreeEditorNode& EditorNode = InPropertyFunctionStructView.Get<const FStateTreeEditorNode>();
		if (const FStateTreeNodeBase* Node = EditorNode.GetNode().GetPtr<const FStateTreeNodeBase>())
		{
			IStateTreeEditorPropertyBindingsOwner* BindingOwner = Cast<IStateTreeEditorPropertyBindingsOwner>(GetOwner());
			const FText Description = Node->GetDescription(GetSourcePath().GetStructID(), EditorNode.GetInstance(), FStateTreeBindingLookup(BindingOwner), EStateTreeNodeFormatting::Text);
			if (!Description.IsEmpty())
			{
				OutText = FText::FormatNamed(GetFormatableText(), TEXT("SourceStruct"), Description);
				return true;
			}
		}
		return false;
	}

	virtual bool GetPropertyFunctionTooltipText(FConstStructView InPropertyFunctionStructView, FText& OutText) const override
	{
		const FStateTreeEditorNode& EditorNode = InPropertyFunctionStructView.Get<const FStateTreeEditorNode>();
		if (const FStateTreeNodeBase* Node = EditorNode.GetNode().GetPtr<const FStateTreeNodeBase>())
		{
			IStateTreeEditorPropertyBindingsOwner* BindingOwner = Cast<IStateTreeEditorPropertyBindingsOwner>(GetOwner());
			const FText Description = Node->GetDescription(GetSourcePath().GetStructID(), EditorNode.GetInstance(), FStateTreeBindingLookup(BindingOwner), EStateTreeNodeFormatting::Text);
			if (!Description.IsEmpty())
			{
				OutText = FText::FormatNamed(GetFormatableTooltipText(), TEXT("SourceStruct"), Description);
				return true;
			}
		}
		return false;
	}

	virtual bool GetPropertyFunctionIconColor(FConstStructView InPropertyFunctionStructView, FLinearColor& OutColor) const override
	{
		const FStateTreeEditorNode& EditorNode = InPropertyFunctionStructView.Get<const FStateTreeEditorNode>();
		if (const FStateTreeNodeBase* Node = EditorNode.GetNode().GetPtr<const FStateTreeNodeBase>())
		{
			if (GetStructSingleOutputProperty(*Node->GetInstanceDataType()))
			{
				OutColor = Node->GetIconColor();
				return true;
			}
		}
		return false;
	}

	virtual bool GetPropertyFunctionImage(FConstStructView InPropertyFunctionStructView, const FSlateBrush*& OutImage) const override
	{
		const FStateTreeEditorNode& EditorNode = InPropertyFunctionStructView.Get<const FStateTreeEditorNode>();
		if (const FStateTreeNodeBase* Node = EditorNode.GetNode().GetPtr<const FStateTreeNodeBase>())
		{
			if (GetStructSingleOutputProperty(*Node->GetInstanceDataType()))
			{
				OutImage = UE::StateTreeEditor::EditorNodeUtils::ParseIcon(Node->GetIconName()).GetIcon();
				return true;
			}
		}
		return false;
	}

private:
	bool IsOutputBinding() const
	{
		return bIsOutputBinding;
	}

	bool bIsOutputBinding = false;
	// Set before the AddBinding. Use to add TaskCompletion binding.
	TOptional<UE::StateTree::ETaskCompletionCondition> NextCompletionCondition;
};

TSharedRef<FStateTreeBindingAdapter> CreateCachedBindingData(IPropertyBindingBindingCollectionOwner* InOwner, const FPropertyBindingPath& InTargetPath, const TSharedPtr<IPropertyHandle>& InPropertyHandle, TConstArrayView<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> InAccessibleStructs)
{
	return MakeShared<FStateTreeCachedBindingData>(InOwner, InTargetPath, InPropertyHandle, InAccessibleStructs);
}

/* Provides PropertyFunctionNode instance for a property node. */
class FStateTreePropertyFunctionNodeProvider : public IStructureDataProvider
{
public:
	FStateTreePropertyFunctionNodeProvider(IStateTreeEditorPropertyBindingsOwner& InBindingsOwner, FPropertyBindingPath InTargetPath)
		: BindingsOwner(Cast<UObject>(&InBindingsOwner))
		, TargetPath(MoveTemp(InTargetPath))
	{}
	
	virtual bool IsValid() const override
	{
		return GetPropertyFunctionEditorNodeView(BindingsOwner.Get(), TargetPath).IsValid();
	};

	virtual const UStruct* GetBaseStructure() const override
	{
		return FStateTreeEditorNode::StaticStruct();
	}
	
	virtual void GetInstances(TArray<TSharedPtr<FStructOnScope>>& OutInstances, const UStruct* ExpectedBaseStructure) const override
	{
		if (ExpectedBaseStructure)
		{
			const FStructView Node = GetPropertyFunctionEditorNodeView(BindingsOwner.Get(), TargetPath);

			if (Node.IsValid() && Node.GetScriptStruct()->IsChildOf(ExpectedBaseStructure))
			{
				OutInstances.Add(MakeShared<FStructOnScope>(Node.GetScriptStruct(), Node.GetMemory()));
			}
		}
	}

	static bool IsBoundToValidPropertyFunction(UObject& InBindingsOwner, const FPropertyBindingPath& InTargetPath)
	{
		return GetPropertyFunctionEditorNodeView(&InBindingsOwner, InTargetPath).IsValid();
	}
	
private:
	static FStructView GetPropertyFunctionEditorNodeView(UObject* RawBindingsOwner, const FPropertyBindingPath& InTargetPath)
	{
		if(IStateTreeEditorPropertyBindingsOwner* Owner = Cast<IStateTreeEditorPropertyBindingsOwner>(RawBindingsOwner))
		{
			FStateTreeEditorPropertyBindings* EditorBindings = Owner->GetPropertyEditorBindings();
			FPropertyBindingBinding* FoundBinding = EditorBindings->GetMutableBindings().FindByPredicate([&InTargetPath](const FStateTreePropertyPathBinding& Binding)
			{
				return Binding.GetTargetPath() == InTargetPath;
			});

			
			if (FoundBinding)
			{
				const FStructView EditorNodeView = FoundBinding->GetMutablePropertyFunctionNode();
				if (EditorNodeView.IsValid())
				{
					const FStateTreeEditorNode& EditorNode = EditorNodeView.Get<FStateTreeEditorNode>();
					if (EditorNode.GetNode().IsValid() && EditorNode.GetInstance().IsValid())
					{
						return EditorNodeView;
					}
				}
			}
		}

		return FStructView();
	}

	TWeakObjectPtr<UObject> BindingsOwner;
	FPropertyBindingPath TargetPath;
};

} // UE::StateTree::PropertyBinding

bool FStateTreeBindingExtension::IsPropertyExtendable(const UClass* InObjectClass, const IPropertyHandle& InPropertyHandle) const
{
	// Always override to display In/Out/Context.
	//FPropertyBindingExtension::IsPropertyExtendable is checked inside FStateTreeBindingExtension::ExtendWidgetRow
	return true;
}

void FStateTreeBindingExtension::ExtendWidgetRow(FDetailWidgetRow& InWidgetRow, const IDetailLayoutBuilder& InDetailBuilder, const UClass* InObjectClass, TSharedPtr<IPropertyHandle> InPropertyHandle)
{
	// A row of an object with no bindings owner among its outers, such as an asset sharing this details view, has nothing
	// to bind, and the cached binding data below requires an owner
	TArray<UObject*> OuterObjects;
	InPropertyHandle->GetOuterObjects(OuterObjects);
	if (OuterObjects.Num() != 1 || UE::PropertyBinding::FindBindingsOwner(OuterObjects[0]) == nullptr)
	{
		return;
	}

	if (Super::IsPropertyExtendable(InObjectClass, *(InPropertyHandle.Get())))
	{
		Super::ExtendWidgetRow(InWidgetRow, InDetailBuilder, InObjectClass, InPropertyHandle);
	}
	else if (CanModifyWidgetRow(InWidgetRow, InPropertyHandle))
	{
		// Display the In/Out/Context
		TSharedPtr<UE::PropertyBinding::FCachedBindingData> CachedBindingData = FPropertyBindingExtension::CreateCachedBindingData(InPropertyHandle);
		ModifyWidgetRow(InWidgetRow, CachedBindingData);
	}
}

TSharedPtr<UE::PropertyBinding::FCachedBindingData> FStateTreeBindingExtension::CreateCachedBindingData(IPropertyBindingBindingCollectionOwner* InBindingsOwner, const FPropertyBindingPath& InTargetPath, const TSharedPtr<IPropertyHandle>& InPropertyHandle, const TConstArrayView<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> InAccessibleStructs) const
{
	return UE::StateTree::PropertyBinding::CreateCachedBindingData(InBindingsOwner, InTargetPath, InPropertyHandle, InAccessibleStructs);
}

bool FStateTreeBindingExtension::CanBindToProperty(const IPropertyBindingBindingCollectionOwner& InBindingsOwner, const FPropertyBindingPath& InTargetPath, const IPropertyHandle& InPropertyHandle) const
{
	// @todo Cache binding data views across a details rebuild; resolving each row currently visits every node.
	return UE::StateTree::Editor::Bindings::CanBeBindingTarget(InBindingsOwner, InTargetPath).bSuccess;
}

void FStateTreeBindingExtension::UpdateContextStruct(TConstStructView<FPropertyBindingBindableStructDescriptor> InStructDesc, FBindingContextStruct& InOutContextStruct, TMap<FString, FText>& InOutSectionNames) const
{
	using namespace UE::StateTree::Editor;

	const FStateTreeBindableStructDesc& StructDesc = InStructDesc.Get<FStateTreeBindableStructDesc>();
	// Mare sure same section names get exact same FText representation (binding widget uses IsIdentical() to compare the section names).
	if (const FText* SectionText = InOutSectionNames.Find(StructDesc.StatePath))
	{
		InOutContextStruct.Section = *SectionText;
	}
	else
	{
		InOutContextStruct.Section = InOutSectionNames.Add(StructDesc.StatePath, FText::FromString(StructDesc.StatePath));
	}

	// PropertyFunction overrides it's struct's icon color.
	if (StructDesc.DataSource == EStateTreeBindableStructSource::PropertyFunction)
	{
		if (const FProperty* OutputProperty = UE::StateTree::GetStructSingleOutputProperty(*StructDesc.Struct))
		{
			const UEdGraphSchema_StateTree* Schema = GetDefault<UEdGraphSchema_StateTree>();
			check(Schema);

			FEdGraphPinType PinType;
			if (Schema->ConvertPropertyToPinType(OutputProperty, PinType))
			{
				InOutContextStruct.Color = Schema->GetPinTypeColor(PinType);
			}
		}
	}
}

bool FStateTreeBindingExtension::GetPromotionToParameterOverrideInternal(const FProperty& InProperty, bool& bOutOverride) const
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty))
	{
		// Support Property Refs as even though these aren't bp types, the actual types that would be added are the ones in the meta-data RefType
		if (StructProperty->Struct && StructProperty->Struct->IsChildOf(FStateTreePropertyRef::StaticStruct()))
		{
			bOutOverride = true;
			return true;
		}
	}

	return false;
}

void FStateTreeBindingsChildrenCustomization::CustomizeChildren(IDetailChildrenBuilder& ChildrenBuilder, TSharedPtr<IPropertyHandle> InPropertyHandle)
{
	TArray<UObject*> OuterObjects;
	InPropertyHandle->GetOuterObjects(OuterObjects);
	if (OuterObjects.Num() == 1)
	{
		FPropertyBindingPath TargetPath;
		UE::PropertyBinding::MakeStructPropertyPathFromPropertyHandle(InPropertyHandle, TargetPath);

		using FStateTreePropertyFunctionNodeProvider = UE::StateTree::PropertyBinding::FStateTreePropertyFunctionNodeProvider;
		UObject* BindingsOwner = UE::StateTree::PropertyBinding::FindEditorBindingsOwner(OuterObjects[0]);
		if (BindingsOwner && FStateTreePropertyFunctionNodeProvider::IsBoundToValidPropertyFunction(*BindingsOwner, TargetPath))
		{
			// Bound PropertyFunction takes control over property's children composition.
			const TSharedPtr<FStateTreePropertyFunctionNodeProvider> StructProvider = MakeShared<FStateTreePropertyFunctionNodeProvider>(*CastChecked<IStateTreeEditorPropertyBindingsOwner>(BindingsOwner), MoveTemp(TargetPath));
			// Create unique name to persists expansion state.
			const FName UniqueName = FName(LexToString(TargetPath.GetStructID()) + TargetPath.ToString());
			ChildrenBuilder.AddChildStructure(InPropertyHandle.ToSharedRef(), StructProvider, UniqueName);
		}
	}
}

TNotNull<const UEdGraphSchema_K2*> FStateTreeBindingExtension::GetEdGraphSchema() const
{
	return GetDefault<UE::StateTree::Editor::UEdGraphSchema_StateTree>();
}

bool FStateTreeBindingExtension::CanModifyWidgetRow(const FDetailWidgetRow& WidgetRow, TSharedPtr<IPropertyHandle> PropertyHandle) const
{
	if (!WidgetRow.HasNameContent() || !WidgetRow.HasValueContent())
	{
		return false;
	}

	const FProperty* Property = PropertyHandle->GetProperty();

	/** The usage types that are valid for the UI. Doesn't include parameter and invalid. */
	auto IsValidUsageForUI = [](EStateTreePropertyUsage Usage)
		{
			return Usage == EStateTreePropertyUsage::Input
				|| Usage == EStateTreePropertyUsage::Output
				|| Usage == EStateTreePropertyUsage::Context;
		};

	const EStateTreePropertyUsage Usage = UE::StateTree::GetUsageFromMetaData(Property);
	const bool bValidUsage = IsValidUsageForUI(Usage);
	const bool bIsDelegateDispatcher = UE::StateTree::PropertyBinding::IsDelegateDispatcherProperty(Property);

	if (!bValidUsage && !bIsDelegateDispatcher)
	{
		return false;
	}

	static IConsoleVariable* CVarEnableValidationOfNestedInputProperpertiesInStructFields = IConsoleManager::Get().FindConsoleVariable(TEXT("StateTree.Compiler.EnableValidationOfNestedInputProperpertiesInStructFields"));
	ensure(CVarEnableValidationOfNestedInputProperpertiesInStructFields != nullptr);
	const bool bEnableValidationOfNestedInputProperpertiesInStructFields = CVarEnableValidationOfNestedInputProperpertiesInStructFields ? CVarEnableValidationOfNestedInputProperpertiesInStructFields->GetBool() : false;

	TSharedPtr<IPropertyHandle> ParentPropertyHandle = PropertyHandle->GetParentHandle();
	if (bEnableValidationOfNestedInputProperpertiesInStructFields)
	{
		// Early return when a parent has a valid usage.
		//struct FMyStruct { UPROPERTY(Category="Context") int Hello; };
		//struct FMyInstanceData { UPROPERTY(Category="Output") FMyStruct Toto; };
		//It doesn't make sense if Hello wants to be a context and Toto is an Output.
		//The compiler will only use the first one in the chain of properties.
		while (ParentPropertyHandle)
		{
			const FProperty* ParentProperty = ParentPropertyHandle->GetProperty();
			const EStateTreePropertyUsage ParentUsage = UE::StateTree::GetUsageFromMetaData(ParentProperty);
			if (IsValidUsageForUI(ParentUsage))
			{
				return false;
			}
			ParentPropertyHandle = ParentPropertyHandle->GetParentHandle();
		}
	}
	else
	{
		// The compiler will not check for Input if you are nested.
		while (ParentPropertyHandle)
		{
			const bool bIsParentHasID = ParentPropertyHandle != nullptr && ParentPropertyHandle->GetInstanceMetaData(UE::PropertyBinding::MetaDataStructIDName);
			if (bIsParentHasID)
			{
				return false;
			}
			ParentPropertyHandle = ParentPropertyHandle->GetParentHandle();
		}
	}

	return true;
}

void FStateTreeBindingExtension::ModifyWidgetRow(FDetailWidgetRow& WidgetRow, TSharedPtr<UE::PropertyBinding::FCachedBindingData> CachedBindingData) const
{
	const IPropertyHandle* PropertyHandle = CachedBindingData->GetPropertyHandle();
	check(PropertyHandle);
	const FProperty* Property = PropertyHandle->GetProperty();

	/** The usage types that are valid for the UI. Doesn't include parameter and invalid. */
	auto IsValidUsageForUI = [](EStateTreePropertyUsage Usage)
		{
			return Usage == EStateTreePropertyUsage::Input
				|| Usage == EStateTreePropertyUsage::Output
				|| Usage == EStateTreePropertyUsage::Context;
		};

	const EStateTreePropertyUsage Usage = UE::StateTree::GetUsageFromMetaData(Property);
	const bool bValidUsage = IsValidUsageForUI(Usage);
	const bool bIsDelegateDispatcher = UE::StateTree::PropertyBinding::IsDelegateDispatcherProperty(Property);

	if (!bValidUsage && !bIsDelegateDispatcher)
	{
		return;
	}

	FPropertyBindingDataView TargetDataView;
	TScriptInterface<IPropertyBindingBindingCollectionOwner> BindingOwner = CachedBindingData->GetOwner();
	if (ensure(BindingOwner.GetInterface() != nullptr))
	{
		BindingOwner->GetBindingDataViewByID(CachedBindingData->GetTargetPath().GetStructID(), TargetDataView);
	}
	const UE::PropertyBinding::FCachedBindingData::FPinInfo PinInfo = CachedBindingData->GetPinInfoForProperty(Property, TargetDataView);

	/** @return text describing the pin type, matches SPinTypeSelector. */
	auto GetPinTypeText = [](const FEdGraphPinType& PinType) -> FText
		{
			using namespace UE::StateTree::Editor;

			const FName PinSubCategory = PinType.PinSubCategory;
			const UObject* PinSubCategoryObject = PinType.PinSubCategoryObject.Get();
			if (PinSubCategory != UEdGraphSchema_K2::PSC_Bitmask && PinSubCategoryObject)
			{
				if (const UField* Field = Cast<const UField>(PinSubCategoryObject))
				{
					return Field->GetDisplayNameText();
				}
				return FText::FromString(PinSubCategoryObject->GetName());
			}

			return UEdGraphSchema_StateTree::GetCategoryText(PinType.PinCategory, NAME_None, true);
		};

	FText Text = GetPinTypeText(PinInfo.Type);
	const FSlateBrush* Icon = PinInfo.IconBrush;
	FLinearColor IconColor = PinInfo.IconColor;
	FText ToolTip = CachedBindingData->GetTooltipText();

	FText Label;
	FText LabelToolTip;
	FSlateColor TextColor = FSlateColor::UseForeground();

	if (bIsDelegateDispatcher)
	{
		Label = LOCTEXT("LabelDelegate", "DELEGATE");
		LabelToolTip = LOCTEXT("DelegateToolTip", "This is Delegate Dispatcher. You can bind to it from listeners.");
	}
	else if (Usage == EStateTreePropertyUsage::Input)
	{
		Label = LOCTEXT("LabelInput", "IN");
		LabelToolTip = LOCTEXT("InputToolTip", "This is Input property. It is always expected to be bound to some other property.");
	}
	else if (Usage == EStateTreePropertyUsage::Output)
	{
		Label = LOCTEXT("LabelOutput", "OUT");
		LabelToolTip = LOCTEXT("OutputToolTip", "This is Output property. The node will always set it's value. It can bind to another property to push the value. Other nodes can also bind to it to fetch the value.");
	}
	else if (Usage == EStateTreePropertyUsage::Context)
	{
		Label = LOCTEXT("LabelContext", "CONTEXT");
		LabelToolTip = LOCTEXT("ContextObjectToolTip", "This is Context property. It is automatically connected to one of the Contex objects, or can be overridden with property binding.");


		/** @return UClass or UScriptStruct of class or struct property, nullptr for others. */
		auto GetPropertyStruct = [](const FProperty* Property) -> const UStruct*
			{
				if (Property == nullptr)
				{
					return nullptr;
				}

				if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
				{
					return StructProperty->Struct;
				}

				if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
				{
					return ObjectProperty->PropertyClass;
				}

				return nullptr;
			};

		if (const UStruct* Struct = GetPropertyStruct(Property))
		{
			if (IStateTreeEditorPropertyBindingsOwner* BindingsOwner = Cast<IStateTreeEditorPropertyBindingsOwner>(CachedBindingData->GetOwner()))
			{
				const FStateTreeBindableStructDesc Desc = BindingsOwner->FindContextData(Struct, Property->GetName());
				if (Desc.IsValid())
				{
					// Show as connected.
					Icon = FCoreStyle::Get().GetBrush("Icons.Link");
					Text = FText::FromName(Desc.Name);

					ToolTip = FText::Format(LOCTEXT("ToolTipConnected", "Connected to Context {0}."), FText::FromName(Desc.Name));
				}
				else
				{
					// Show as unconnected.
					Icon = FCoreStyle::Get().GetBrush("Icons.Warning");
					ToolTip = LOCTEXT("ToolTipNotConnected", "Could not connect Context property automatically.");
				}
			}
		}
		else
		{
			// Mismatching type.
			Text = LOCTEXT("ContextObjectInvalidType", "Invalid type");
			ToolTip = LOCTEXT("ContextObjectInvalidTypeTooltip", "Context properties must be Object references or Structs.");
			Icon = FCoreStyle::Get().GetBrush("Icons.ErrorWithColor");
			IconColor = FLinearColor::White;
		}
	}

	TSharedRef<SWidget> NameWidget = WidgetRow.NameWidget.Widget;
	TSharedRef<SWidget> ValueWidget = WidgetRow.ValueWidget.Widget;
		
	WidgetRow.NameWidget.Widget = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			NameWidget
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f)
		[
			SNew(SBorder)
			.Padding(FMargin(6.0f, 1.0f))
			.BorderImage(FStateTreeEditorStyle::Get().GetBrush("StateTree.Param.Background"))
			.Visibility(Label.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
			[
				SNew(STextBlock)
				.TextStyle(FStateTreeEditorStyle::Get(), "StateTree.Param.Label")
				.ColorAndOpacity(FStyleColors::Foreground)
				.Text(Label)
				.ToolTipText(LabelToolTip)
			]
		];

	auto IsValueVisible = TAttribute<EVisibility>::Create([CachedBindingData]() -> EVisibility
		{
			return CachedBindingData->HasBinding(FPropertyBindingBindingCollection::ESearchMode::Exact) ? EVisibility::Collapsed : EVisibility::Visible;
		});
	WidgetRow.ValueWidget.Widget = SNew(SHorizontalBox)
		.Visibility(IsValueVisible)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f)
		[
			SNew(SImage)
			.Image(Icon)
			.ColorAndOpacity(IconColor)
			.ToolTipText(ToolTip)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.ColorAndOpacity(TextColor)
			.Text(Text)
			.ToolTipText(ToolTip)
		];
}

void FStateTreeBindingExtension::CustomizeDetailWidgetRow(FDetailWidgetRow& InWidgetRow, const IDetailLayoutBuilder& InDetailBuilder, IPropertyBindingBindingCollectionOwner* InBindingsOwner,
	TSharedPtr<IPropertyHandle> InPropertyHandle, const FPropertyBindingPath& InTargetPath,
	TSharedPtr<UE::PropertyBinding::FCachedBindingData> InCachedBindingData) const
{
	auto IsClipboardSingleBinding = [](const UE::StateTreeEditor::FClipboardEditorData& InClipboard)
		{
			if (!(InClipboard.GetEditorNodesInBuffer().IsEmpty() && InClipboard.GetTransitionsInBuffer().IsEmpty()))
			{
				return false;
			}

			TConstArrayView<FStateTreePropertyPathBinding> Bindings = InClipboard.GetBindingsInBuffer();
			if (Bindings.IsEmpty())
			{
				return false;
			}

			// Every Binding target should either be a property function, or the target node.
			// @todo: detect cyclic reference of property function nodes
			const FGuid TargetNodeID = Bindings[0].GetTargetPath().GetStructID();
			TArray<FGuid, TInlineAllocator<8>> PropertyFunctionIDs;
			for (const FStateTreePropertyPathBinding& Binding : Bindings)
			{
				if (Binding.GetPropertyFunctionNode().IsValid())
				{
					PropertyFunctionIDs.Add(Binding.GetPropertyFunctionNode().Get<const FStateTreeEditorNode>().ID);
				}
			}

			for (const FStateTreePropertyPathBinding& Binding : Bindings)
			{
				const FGuid BindingTargetID = Binding.GetTargetPath().GetStructID();
				if (BindingTargetID != TargetNodeID && !PropertyFunctionIDs.Contains(BindingTargetID))
				{
					return false;
				}
			}

			return true;
		};

	auto ImportTextAsSingleBindingClipboard = [IsClipboardSingleBinding, InBindingsOwner, InPropertyHandle](bool bInProcessBuffer, UE::StateTreeEditor::FClipboardEditorData& OutClipboard)
		{
			TArray<UObject*> OuterObjects;
			InPropertyHandle->GetOuterObjects(OuterObjects);
			if (OuterObjects.Num() != 1)
			{
				return false;
			}

			constexpr UScriptStruct* TargetType = nullptr;
			UE::StateTreeEditor::ImportTextAsClipboardEditorData(TargetType, Cast<UStateTreeEditorData>(InBindingsOwner), UE::StateTree::PropertyBinding::FindStateOrEditorDataOwner(OuterObjects[0]), OutClipboard, bInProcessBuffer);

			return (OutClipboard.IsValid() || !bInProcessBuffer) && IsClipboardSingleBinding(OutClipboard);
		};

	FPropertyBindingExtension::CustomizeDetailWidgetRow(InWidgetRow, InDetailBuilder, InBindingsOwner, InPropertyHandle, InTargetPath, InCachedBindingData);
	if (CanModifyWidgetRow(InWidgetRow, InPropertyHandle))
	{
		ModifyWidgetRow(InWidgetRow, InCachedBindingData);
	}

	// We will refresh the details view when any binding changed, so we can cache the value here
	constexpr FPropertyBindingBindingCollection::ESearchMode SearchMode = FPropertyBindingBindingCollection::ESearchMode::Exact;
	const bool bHasBinding = InCachedBindingData->HasBinding(SearchMode);

	if (bHasBinding)
	{
		// Disable Copy and Paste if it has a binding
		// SDetailSingleItemRow will override the default copy and paste action if FDetailWidgetRow::IsCopyPasteBound == true
		FUIAction EmptyUIAction = FUIAction(
			// create an empty ExecuteAction so that FDetailWidgetRow::IsCopyPasteBound returns true
			FExecuteAction::CreateLambda([](){}),
			FCanExecuteAction::CreateLambda([bHasBinding](){ return false; })
			);

		InWidgetRow.CopyAction(EmptyUIAction);
		InWidgetRow.PasteAction(EmptyUIAction);
	}

	// Copy binding action
	InWidgetRow.AddCustomContextMenuAction(FUIAction(
		FExecuteAction::CreateLambda([InCachedBindingData, SearchMode]()
			{
				using namespace UE::StateTree::PropertyBinding;
				if (const FStateTreeCachedBindingData* StateTreeCachedBindingData = static_cast<FStateTreeCachedBindingData*>(InCachedBindingData.Get()))
				{
					if (const FPropertyBindingBinding* PropertyBinding = StateTreeCachedBindingData->FindBinding(SearchMode))
					{
						if (const UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTreeCachedBindingData->GetOwner()))
						{
							UE::StateTreeEditor::FClipboardEditorData Clipboard;
							Clipboard.Append(EditorData, {&PropertyBinding, 1 });

							UE::StateTreeEditor::ExportTextAsClipboardEditorData(Clipboard);
						}
					}
				}
			}),
			FCanExecuteAction::CreateLambda([bHasBinding]()
			{
				return bHasBinding;
			})),

		LOCTEXT("CopyBinding", "Copy Binding"),
		LOCTEXT("CopyBindingTooltip", "Copy the binding of this property"),
		FSlateIcon());

	// Paste binding action
	InWidgetRow.AddCustomContextMenuAction(FUIAction(
		FExecuteAction::CreateLambda([ImportTextAsSingleBindingClipboard, InCachedBindingData, &InDetailBuilder]()
			{
				using namespace UE::StateTree::PropertyBinding;

				if (FStateTreeCachedBindingData* StateTreeCachedBindingData = static_cast<FStateTreeCachedBindingData*>(InCachedBindingData.Get()))
				{
					UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTreeCachedBindingData->GetOwner());
					if (!EditorData)
					{
						return;
					}

					UE::StateTreeEditor::FClipboardEditorData Clipboard;

					constexpr bool bProcessBuffer = true;
					if (ImportTextAsSingleBindingClipboard(bProcessBuffer, Clipboard))
					{
						const FScopedTransaction Transaction(LOCTEXT("StateTreeBindingData_PasteBinding", "Paste Binding"));
						const FStateTreeEditorResult Result = UE::StateTree::Editor::Bindings::ImportBindings(
							*EditorData, Clipboard.GetBindingsInBuffer(), StateTreeCachedBindingData->GetTargetPath());
						if (!Result.bSuccess)
						{
							if (!Result.Messages.IsEmpty())
							{
								UE::StateTreeEditor::AddErrorNotification(Result.Messages[0].Message);
							}

							return;
						}

						StateTreeCachedBindingData->UpdateData();

						InDetailBuilder.GetPropertyUtilities()->RequestForceRefresh();
					}
				}
			}),
			FCanExecuteAction::CreateLambda([ImportTextAsSingleBindingClipboard]()
			{
				UE::StateTreeEditor::FClipboardEditorData Clipboard;
				constexpr bool bProcessBuffer = false;
				return ImportTextAsSingleBindingClipboard(bProcessBuffer, Clipboard);
			})),
		LOCTEXT("PasteBinding", "Paste Binding"),
		LOCTEXT("PasteBindingTooltip", "Paste the binding from clipboard into this property"),
		FSlateIcon());
}

void FStateTreeBindingExtension::CustomizePropertyBindingWidgetArgs(
	FPropertyBindingWidgetArgs& Args,
	IPropertyBindingBindingCollectionOwner* InBindingsOwner,
	const FPropertyBindingPath& InTargetPath,
	TSharedPtr<UE::PropertyBinding::FCachedBindingData> InCachedBindingData)
{
	// Create a menu for TaskCompletion binding.
	// For each struct that are Task (Global Task), add an entry (grouped by states) with 3 entry for completes, success and failure.
	FOnAddBinding& OnAddBinding = Args.OnAddBinding;
	if (OnAddBinding.IsBound()
		&& InCachedBindingData
		&& UE::StateTree::PropertyBinding::CanTargetBindToTaskCompletion(Args.Property))
	{
		auto AddBinding = [OnAddBinding, InCachedBindingData](int32 StructIndex, UE::StateTree::ETaskCompletionCondition Condition)
			{
				using namespace UE::StateTree::PropertyBinding;

				const FScopedTransaction Transaction(LOCTEXT("BindTaskCompletionDelegate", "Set Task Completion Binding"));

				static_cast<FStateTreeBindingAdapter&>(*InCachedBindingData).WithTaskCompletionCondition(Condition, [OnAddBinding, StructIndex]()
				{
					OnAddBinding.Execute(FName(), {FBindingChainElement(nullptr, StructIndex)});
				});
			};

		if (Args.MenuExtender == nullptr)
		{
			Args.MenuExtender = MakeShared<FExtender>();
		}
		Args.MenuExtender->AddMenuExtension(
			TEXT("BindingActions"),
			EExtensionHook::After,
			/*CommandList*/ nullptr,
			FMenuExtensionDelegate::CreateLambda([InCachedBindingData, AddBinding](FMenuBuilder& ExtensionMenuBuilder)
				{
					ExtensionMenuBuilder.AddSubMenu(
						LOCTEXT("TaskCompletion", "Task Completion Dispatcher"),
						LOCTEXT("TaskCompletionTooltip", "Bind a delegate listener to a task completion. When the task completes, it will broadcast the hidden dispatcher and trigger the listener."),
						FNewMenuDelegate::CreateLambda([InCachedBindingData, AddBinding](FMenuBuilder& StructMenuBuilder)
							{
								TConstArrayView<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> AccessibleStructs = InCachedBindingData->GetAccessibleStructs();
								FString CurrentSection;
								bool bSectionOpenned = false;
								for (int32 StructIndex = 0; StructIndex < AccessibleStructs.Num(); ++StructIndex)
								{
									const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& InstancedContextStruct = AccessibleStructs[StructIndex];
									const FStateTreeBindableStructDesc& SourceDesc = InstancedContextStruct.Get<FStateTreeBindableStructDesc>();
									if (UE::StateTree::PropertyBinding::IsSourceTaskCompletionNode(SourceDesc.Struct))
									{
										const FString Section = SourceDesc.GetSection();
										if (!Section.IsEmpty())
										{
											if (CurrentSection != Section)
											{
												if (bSectionOpenned)
												{
													StructMenuBuilder.EndSection();
												}
												CurrentSection = Section;
												StructMenuBuilder.BeginSection(NAME_None, FText::FromString(Section));
												bSectionOpenned = true;
											}
										}

										StructMenuBuilder.AddSubMenu(
											FText::FromName(SourceDesc.Name),
											FText::GetEmpty(),
											FNewMenuDelegate::CreateLambda([StructIndex, AddBinding](FMenuBuilder& ConditionMenuBuilder)
												{
														ConditionMenuBuilder.AddMenuEntry(
															LOCTEXT("ConditionCompleted", "Completes"),
															LOCTEXT("ConditionCompletedTooltip", "Broadcast on either Succeeded or Failed (or Stopped for backward compatibility)."),
															FSlateIcon(),
															FExecuteAction::CreateLambda([StructIndex, AddBinding]()
																{
																	AddBinding(StructIndex, UE::StateTree::ETaskCompletionCondition::Completes);
																}));
														ConditionMenuBuilder.AddMenuEntry(
															LOCTEXT("ConditionSucceeded", "Succeeds"),
															LOCTEXT("ConditionSucceededTooltip", "Broadcast only when task Succeeded"),
															FSlateIcon(),
															FExecuteAction::CreateLambda([StructIndex, AddBinding]()
																{
																	AddBinding(StructIndex, UE::StateTree::ETaskCompletionCondition::Succeeds);
																}));
														ConditionMenuBuilder.AddMenuEntry(
															LOCTEXT("ConditionFailed", "Fails"),
															LOCTEXT("ConditionFailedTooltip", "Broadcast only when task Failed (or Stopped for backward compatibility)."),
															FSlateIcon(),
															FExecuteAction::CreateLambda([StructIndex, AddBinding]()
																{
																	AddBinding(StructIndex, UE::StateTree::ETaskCompletionCondition::Fails);
																}));
												})
											);
									}
								}

								if (bSectionOpenned)
								{
									StructMenuBuilder.EndSection();
								}
							})
					);
				}
			));
	}
}

bool FStateTreeBindingsChildrenCustomization::ShouldCustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle)
{
	TArray<UObject*> OuterObjects;
	InPropertyHandle->GetOuterObjects(OuterObjects);
	if (OuterObjects.Num() == 1)
	{
		// Bound property's children composition gets overridden.
		FPropertyBindingPath TargetPath;
		UE::PropertyBinding::MakeStructPropertyPathFromPropertyHandle(InPropertyHandle, TargetPath);
		IStateTreeEditorPropertyBindingsOwner* BindingOwner = Cast<IStateTreeEditorPropertyBindingsOwner>(UE::StateTree::PropertyBinding::FindEditorBindingsOwner(OuterObjects[0]));
		if (!TargetPath.IsPathEmpty() && BindingOwner)
		{
			if (const FStateTreeEditorPropertyBindings* EditorBindings = BindingOwner->GetPropertyEditorBindings())
			{
				return EditorBindings->HasBinding(TargetPath);
			}
		}
	}

	return false;
}

#undef LOCTEXT_NAMESPACE
