// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFBindableValueCustomization.h"
#include "BindableValue/UAFBindableCustomizationUtils.h"
#include "BindableValue/UAFFunctionCallCustomization.h"

#include "DetailWidgetRow.h"
#include "HAL/IConsoleManager.h"
#include "Logging/TokenizedMessage.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Textures/SlateIcon.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"
#include "IPropertyUtilities.h"
#include "Modules/ModuleManager.h"

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Common/SRigVMFunctionPicker.h"
#include "Variables/SVariablePicker.h"
#include "UncookedOnlyUtils.h"
#include "Variables/VariablePickerArgs.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Param/ParamType.h"

#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindableValue/SBindableValueDropTarget.h"
#include "PropertyBindingPath.h"
#include "BindingPropertyUtils.h"
#include "Settings/UAFEditorUserSettings.h"
#include "SEnumCombo.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "DetailLayoutBuilder.h"
#include "InstancedStructDetails.h"
#include "PropertyBagDetails.h"
#include "Widgets/Images/SImage.h"
#include "Styling/StyleColors.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SCompoundWidget.h"
#include "Rendering/DrawElements.h"
#include "PropertyCustomizationHelpers.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMNotifications.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "EditorUtils.h"
#include "UAFStyle.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IWorkspaceEditor.h"

#include "Widgets/Input/SComboButton.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "Fonts/FontMeasure.h"

#define LOCTEXT_NAMESPACE "UAFBindableValueCustomization"

DEFINE_LOG_CATEGORY_STATIC(LogUAFBindableValue, Log, All);

namespace
{

// Below this the picker is arranged narrower than its own chrome and the dropdown caret lands on the type lozenge.
constexpr float BindingPickerMinWidth = 72.f;

// How far the details panel indents the name column for each nested level.
constexpr float DetailIndentWidth = 16.f;

// The padding the details panel puts in front of every value, from DetailWidgetConstants::RightRowPadding.
constexpr float DetailValuePadding = 12.f;

// Every concrete bindable names its constant this.
const FName NAME_ConstantValue("ConstantValue");

// Makes the struct held by InHandle's FInstancedStruct its only child, and returns the handles to that struct's members.
// Those members have no handles until then.
TArray<TSharedPtr<IPropertyHandle>> AddHeldStructChildren(const TSharedRef<IPropertyHandle>& InHandle)
{
	InHandle->RemoveChildren();
	return InHandle->AddChildStructure(MakeShared<FInstancedStructProvider>(InHandle));
}

// The handle in InHandles to the member called InName, or null when there is none.
TSharedPtr<IPropertyHandle> FindMemberHandle(TConstArrayView<TSharedPtr<IPropertyHandle>> InHandles, FName InName)
{
	const TSharedPtr<IPropertyHandle>* MemberHandle = InHandles.FindByPredicate([InName](const TSharedPtr<IPropertyHandle>& InHandle)
	{
		const FProperty* Property = InHandle.IsValid() ? InHandle->GetProperty() : nullptr;
		return Property != nullptr && Property->GetFName() == InName;
	});
	return MemberHandle != nullptr ? *MemberHandle : TSharedPtr<IPropertyHandle>();
}

// How many function arguments InHandle is nested in, counting itself when it is one.
int32 GetFunctionArgumentDepth(const TSharedRef<IPropertyHandle>& InHandle)
{
	int32 Depth = 0;
	for (TSharedPtr<IPropertyHandle> Handle = InHandle; Handle.IsValid(); Handle = Handle->GetParentHandle())
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(Handle->GetProperty());
		if (StructProperty != nullptr && StructProperty->Struct == FUAFFunctionArgument::StaticStruct())
		{
			++Depth;
		}
	}
	return Depth;
}

// The default value of the function input that InArgumentHandle's argument supplies.
// Empty when the argument names none of the function's inputs, or the function can't be found.
TInstancedStruct<FBindableValueBase> FindDefaultArgumentValue(const TSharedRef<IPropertyHandle>& InArgumentHandle)
{
	// The argument's call is two levels up, past its Arguments array.
	const TSharedPtr<IPropertyHandle> ArgumentsHandle = InArgumentHandle->GetParentHandle();
	const TSharedPtr<IPropertyHandle> CallHandle = ArgumentsHandle.IsValid() ? ArgumentsHandle->GetParentHandle() : nullptr;
	const FStructProperty* CallProperty = CallHandle.IsValid() ? CastField<FStructProperty>(CallHandle->GetProperty()) : nullptr;
	if (CallProperty == nullptr || CallProperty->Struct != FUAFFunctionCall::StaticStruct())
	{
		return TInstancedStruct<FBindableValueBase>();
	}

	// The details panel only lists the arguments of calls that are the same in every selected object, so the first one will do.
	const FUAFFunctionCall* Call = nullptr;
	CallHandle->EnumerateConstRawData([&Call](const void* InRawData, const int32, const int32)
	{
		Call = static_cast<const FUAFFunctionCall*>(InRawData);
		return false;
	});
	const FUAFFunctionArgument* Argument = nullptr;
	InArgumentHandle->EnumerateConstRawData([&Argument](const void* InRawData, const int32, const int32)
	{
		Argument = static_cast<const FUAFFunctionArgument*>(InRawData);
		return false;
	});
	if (Call == nullptr || Argument == nullptr)
	{
		return TInstancedStruct<FBindableValueBase>();
	}

	const FRigVMGraphFunctionHeader Header = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(Call->GetFunction());
	const FRigVMGraphFunctionArgument* Input = Header.Arguments.FindByPredicate([Argument](const FRigVMGraphFunctionArgument& InInput)
	{
		return UE::UAF::UncookedOnly::BindingPropertyUtils::IsCallerSuppliedInput(InInput) && InInput.Name == Argument->GetName();
	});
	return Input != nullptr ? UE::UAF::UncookedOnly::BindingPropertyUtils::MakeDefaultArgumentValue(*Input) : TInstancedStruct<FBindableValueBase>();
}

// Indents a function argument's value by one level for each call the argument is nested in.
// The deepest level gets the same drop shadow as the details panel's name column indent.
class SFunctionArgumentIndent : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFunctionArgumentIndent) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	// InDepth comes from GetFunctionArgumentDepth.
	void Construct(const FArguments& InArgs, int32 InDepth)
	{
		Depth = InDepth;

		ChildSlot
		.Padding(FMargin(DetailIndentWidth * Depth, 0.f, 0.f, 0.f))
		.VAlign(VAlign_Center)
		[
			InArgs._Content.Widget
		];
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		// The indent starts at the edge of the value column, in the details panel's padding in front of this widget.
		// The shadow is shifted by that padding, so the value keeps the same padding as in any other row.
		if (Depth > 0)
		{
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(DetailIndentWidth, AllottedGeometry.GetLocalSize().Y), FSlateLayoutTransform(FVector2f(DetailIndentWidth * (Depth - 1) - DetailValuePadding, 0.f))),
				FAppStyle::GetBrush("DetailsView.ArrayDropShadow"));
		}

		return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	}

private:
	int32 Depth = 0;
};

/**
 * Resolves the allowed element type from a meta tag on InPropertyHandle. For an array element the
 * lookup transparently reads the tag from the parent array property. Returns null (and warns) if
 * the tag is present but unresolvable. T is UScriptStruct or UClass.
 */
template<typename T>
T* ResolveTypeFromMetaTag(TSharedPtr<IPropertyHandle> InPropertyHandle, const FName MetaKey)
{
	if (!InPropertyHandle.IsValid() || !InPropertyHandle->HasMetaData(MetaKey))
	{
		return nullptr;
	}

	const FString& TypePath = InPropertyHandle->GetMetaData(MetaKey);
	if (TypePath.IsEmpty())
	{
		return nullptr;
	}

	T* ResolvedType = UClass::TryFindTypeSlow<T>(TypePath);
	if (ResolvedType == nullptr)
	{
		ResolvedType = LoadObject<T>(nullptr, *TypePath);
	}

	UE_CLOGF(ResolvedType == nullptr, LogUAFBindableValue, Warning,
		"Bindable element-type meta tag '%ls=\"%ls\" could not be resolved; element will be unrestricted.",
		*MetaKey.ToString(), *TypePath);

	return ResolvedType;
}

/** Value rows of a FBindableContainer's constant bag: fixed layout (the node declares the type), disabled while bound. */
class FBindableContainerValueDetails : public FPropertyBagInstanceDataDetails
{
public:
	FBindableContainerValueDetails(const FConstructParams& InParams, TAttribute<bool> bInIsEnabled)
		: FPropertyBagInstanceDataDetails(InParams)
		, bIsEnabled(MoveTemp(bInIsEnabled))
	{
	}

	virtual void OnChildRowAdded(IDetailPropertyRow& ChildRow) override
	{
		FPropertyBagInstanceDataDetails::OnChildRowAdded(ChildRow);
		ChildRow.IsEnabled(bIsEnabled);
	}

private:
	TAttribute<bool> bIsEnabled;
};

} // anonymous namespace

namespace UE::UAF::Editor
{

FBindablePropertyHandle::FBindablePropertyHandle(const TSharedPtr<IPropertyHandle>& InHandle)
	: Handle(InHandle)
{
	bIsInstancedStructBindable = GetPropertyStruct() == TBaseStructure<FInstancedStruct>::Get();
}

const UScriptStruct* FBindablePropertyHandle::GetPropertyStruct() const
{
	const FStructProperty* StructProperty = Handle.IsValid() ? CastField<FStructProperty>(Handle->GetProperty()) : nullptr;
	return StructProperty != nullptr ? StructProperty->Struct : nullptr;
}

const UScriptStruct* FBindablePropertyHandle::GetBindableStruct() const
{
	if (!bIsInstancedStructBindable)
	{
		return GetPropertyStruct();
	}

	const UScriptStruct* HeldStruct = nullptr;
	Handle->EnumerateConstRawData([this, &HeldStruct](const void* RawData, const int32, const int32) -> bool
	{
		HeldStruct = GetRawBindableStruct(RawData);
		return false;
	});
	return HeldStruct;
}

const UScriptStruct* FBindablePropertyHandle::GetRawBindableStruct(const void* InRawData) const
{
	if (!bIsInstancedStructBindable)
	{
		return GetPropertyStruct();
	}

	return InRawData != nullptr ? static_cast<const FInstancedStruct*>(InRawData)->GetScriptStruct() : nullptr;
}

bool FBindablePropertyHandle::FirstHasBinding() const
{
	bool bResult = false;
	ForEachConst([&bResult](const FBindableValueBase& Bindable) -> bool
	{
		bResult = Bindable.HasBinding();
		return false;
	});
	return bResult;
}

FString FBindablePropertyHandle::ExportText(TNotNull<const UScriptStruct*> InBindableStruct, TNotNull<const uint8*> InBindableMemory) const
{
	FString TextValue;
	if (bIsInstancedStructBindable)
	{
		FInstancedStruct Wrapper;
		Wrapper.InitializeAs(InBindableStruct, InBindableMemory);
		FInstancedStruct::StaticStruct()->ExportText(TextValue, &Wrapper, &Wrapper, nullptr, 0, nullptr, /*bAllowNativeOverride=*/true);
		return TextValue;
	}

	// Passing the value as its own defaults writes every member, including an empty binding.
	InBindableStruct->ExportText(TextValue, InBindableMemory, InBindableMemory, nullptr, 0, nullptr, /*bAllowNativeOverride=*/true);
	return TextValue;
}

const FName FBindableValueCustomization::BindableStructTypeMetaKey(TEXT("BindableStructType"));
const FName FBindableValueCustomization::BindableObjectTypeMetaKey(TEXT("BindableObjectType"));
const FName FBindableValueCustomization::RequiredAssetDataTagsMetaKey(TEXT("RequiredAssetDataTags"));

TArray<TPair<FName, FString>> FBindableValueCustomization::ParseRequiredAssetDataTags(const FString& MetaValue)
{
	TArray<TPair<FName, FString>> RequiredTags;

	TArray<FString> TagsAndValues;
	MetaValue.ParseIntoArray(TagsAndValues, TEXT(","), /*bCullEmpty*/ true);

	for (const FString& TagAndValue : TagsAndValues)
	{
		FString Tag;
		FString Value;
		if (!TagAndValue.Split(TEXT("="), &Tag, &Value))
		{
			Tag = TagAndValue;
		}

		RequiredTags.Emplace(FName(*Tag), MoveTemp(Value));
	}

	return RequiredTags;
}

bool FBindableValueCustomization::HasRequiredAssetDataTags(const FAssetData& AssetData, TConstArrayView<TPair<FName, FString>> RequiredTags)
{
	for (const TPair<FName, FString>& RequiredTag : RequiredTags)
	{
		if (!AssetData.TagsAndValues.ContainsKeyValue(RequiredTag.Key, RequiredTag.Value))
		{
			return false;
		}
	}

	return true;
}

TFunction<bool(const FAssetData&)> FBindableValueCustomization::MakeRequiredAssetDataTagsFilter(const IPropertyHandle& InPropertyHandle)
{
	if (!InPropertyHandle.HasMetaData(RequiredAssetDataTagsMetaKey))
	{
		return TFunction<bool(const FAssetData&)>();
	}

	TArray<TPair<FName, FString>> RequiredTags = ParseRequiredAssetDataTags(InPropertyHandle.GetMetaData(RequiredAssetDataTagsMetaKey));
	if (RequiredTags.IsEmpty())
	{
		return TFunction<bool(const FAssetData&)>();
	}

	return [RequiredTags = MoveTemp(RequiredTags)](const FAssetData& AssetData)
	{
		return !HasRequiredAssetDataTags(AssetData, RequiredTags);
	};
}

bool FBindableValueCustomization::ShouldApplyPickerTypeFilter(const UScriptStruct* BindableStruct, bool bRequireBinding)
{
	if (BindableStruct == nullptr)
	{
		return true;
	}

	if (!bRequireBinding)
	{
		return true;
	}

	// For polymorphic bindables with RequireBinding, the type discriminator
	// (EnumClass / StructClass / ObjectClass) is set from the picked variable.
	// Filtering the picker by it would lock the user into the first-picked type.
	// FBindableContainer is not among them: its type is declared by the node, so filtering applies.
	return BindableStruct != FBindableEnum::StaticStruct()
		&& BindableStruct != FBindableStruct::StaticStruct()
		&& BindableStruct != FBindableObject::StaticStruct();
}


FBindableValueCustomization::FBindableValueCustomization(TWeakPtr<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor) 
	: WeakWorkspaceEditor(MoveTemp(InWorkspaceEditor))
{
}

FBindableValueCustomization::~FBindableValueCustomization()
{
	if (OnAssetUpdatedHandle.IsValid())
	{
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->OnAssetUpdated().Remove(OnAssetUpdatedHandle);
		}
	}
}

FText FBindableValueCustomization::BuildBindingTooltip(const FUAFPropertyBinding& InBinding) const
{
	TStringBuilder<256> Builder;
	if (InBinding.SourceType == EUAFBindingSourceType::Function && !InBinding.FunctionCall.IsNone())
	{
		Builder.Append(TEXT("Function: "));
		Builder.Append(InBinding.FunctionCall.GetFunction().GetDisplayName());
		if (const UObject* Asset = InBinding.FunctionCall.GetObject())
		{
			Builder.Append(TEXT("\nAsset: "));
			Builder.Append(Asset->GetPathName());
		}
	}
	else if (!InBinding.SourceVariable.IsNone())
	{
		Builder.Append(TEXT("Variable: "));
		Builder.Append(InBinding.SourceVariable.GetName().ToString());
		if (InBinding.SourceType == EUAFBindingSourceType::SubProperty && InBinding.SubPropertyPath.NumSegments() > 0)
		{
			Builder.Append(TEXT("."));
			Builder.Append(CachedSubPropertyDisplayPath.IsEmpty() ? InBinding.SubPropertyPath.ToString() : CachedSubPropertyDisplayPath);
		}
		if (const UObject* Asset = InBinding.SourceVariable.GetObject())
		{
			Builder.Append(TEXT("\nAsset: "));
			Builder.Append(Asset->GetPathName());
		}
	}

	if (CachedValidationResult != UE::UAF::UncookedOnly::EBindingValidationResult::Valid)
	{
		if (Builder.Len() > 0)
		{
			Builder.Append(LINE_TERMINATOR);
			Builder.Append(LINE_TERMINATOR);
		}
		Builder.Append(UE::UAF::UncookedOnly::BindingPropertyUtils::Validation::ResultToText(CachedValidationResult).ToString());
	}

	return FText::FromString(Builder.ToString());
}

void FBindableValueCustomization::ApplyBinding(FUAFPropertyBinding InBinding, UEnum* InEnumClass)
{
	const FScopedTransaction Transaction(LOCTEXT("SetBindingTransaction", "Set Binding"));

	// A function binding needs an argument for each of the function's inputs, which start at the inputs' pin defaults.
	UncookedOnly::BindingPropertyUtils::RegenerateFunctionArguments(InBinding.FunctionCall);

	// Any cross-asset variable source needs promotion, not only shared-variables assets:
	// a Local variable of a module/system picked (or dropped) here would otherwise bind
	// but never resolve at runtime
	const UUAFRigVMAsset* SourceVariableAsset = Cast<UUAFRigVMAsset>(InBinding.SourceVariable.GetObject());
	if (SourceVariableAsset && CurrentRigVMAsset.IsValid() && SourceVariableAsset != CurrentRigVMAsset.Get())
	{
		// Promote variable to public if necessary
		UncookedOnly::FUtils::EnsureVariableIsPublic(UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(SourceVariableAsset), InBinding.SourceVariable.GetName());
		// Introduce shared variables reference if required
		if (const UUAFSharedVariables* SourceSharedVariables = Cast<UUAFSharedVariables>(SourceVariableAsset))
		{
			UncookedOnly::FUtils::EnsureSharedVariableDependency(UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(CurrentRigVMAsset.Get()), SourceSharedVariables);
		}
	}
	else if (const UScriptStruct* SourceVariableStruct = Cast<UScriptStruct>(InBinding.SourceVariable.GetObject()); SourceVariableStruct && CurrentRigVMAsset.IsValid())
	{
		UncookedOnly::FUtils::EnsureSharedVariableStructDependency(UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(CurrentRigVMAsset.Get()), SourceVariableStruct);
	}

	// Promote function to public if necessary
	const UObject* SourceFunctionOwner = InBinding.FunctionCall.GetObject();
	if (SourceFunctionOwner && SourceFunctionOwner != CurrentRigVMAsset.Get())
	{
		UncookedOnly::FUtils::EnsureFunctionIsPublic(InBinding.FunctionCall.GetFunction());
	}

	const bool bSetEnumClass = InEnumClass != nullptr && IsBindableA<FBindableEnum>();
	ApplyBindableViaFormattedString<FBindableValueBase>([&InBinding, InEnumClass, bSetEnumClass](FBindableValueBase* Bindable) -> bool
	{
		if (bSetEnumClass)
		{
			static_cast<FBindableEnum*>(Bindable)->SetEnumClass(InEnumClass);
		}
		Bindable->SetBinding(InBinding);
		return true;
	});

	RefreshDetailsView();
}

const FBindableValueBase* FBindableValueCustomization::GetFirstBindable() const
{
	const FBindableValueBase* Result = nullptr;
	BindableHandle.ForEachConst([&Result](const FBindableValueBase& Bindable) -> bool
	{
		Result = &Bindable;
		return false;
	});

	return Result;
}

const FUAFPropertyBinding* FBindableValueCustomization::GetFirstBinding() const
{
	const FBindableValueBase* Bindable = GetFirstBindable();
	return Bindable != nullptr ? Bindable->GetBinding() : nullptr;
}

FText FBindableValueCustomization::GetBindingDisplayName() const
{
	const FUAFPropertyBinding* Binding = GetFirstBinding();
	if (Binding == nullptr)
	{
		return FText::GetEmpty();
	}

	if (Binding->SourceType == EUAFBindingSourceType::Function && !Binding->FunctionCall.IsNone())
	{
		// Resolved name from GUID lookup (handles renames); fall back to the legacy EventName for data without a GUID.
		if (!CachedFunctionDisplayName.IsNone())
		{
			return FText::FromName(CachedFunctionDisplayName);
		}

		FString Name = Binding->FunctionCall.GetFunction().GetEventName().ToString();
		Name.RemoveFromStart(UE::UAF::InternalFunctionPrefix);

		return FText::FromString(Name);
	}

	if (!Binding->SourceVariable.IsNone())
	{
		FString DisplayName = Binding->SourceVariable.GetName().ToString();
		if (Binding->SourceType == EUAFBindingSourceType::SubProperty && Binding->SubPropertyPath.NumSegments() > 0)
		{
			DisplayName += TEXT(".") + (CachedSubPropertyDisplayPath.IsEmpty() ? Binding->SubPropertyPath.ToString() : CachedSubPropertyDisplayPath);
		}

		return FText::FromString(DisplayName);
	}

	return FText::GetEmpty();
}

const FSlateBrush* FBindableValueCustomization::GetBindingTypeIconBrush() const
{
	return FBlueprintEditorUtils::GetIconFromPin(UncookedOnly::FUtils::GetPinTypeFromParamType(GetBindableParamType()), true);
}

FSlateColor FBindableValueCustomization::GetBindingTypeColor() const
{
	return GetDefault<UEdGraphSchema_K2>()->GetPinTypeColor(UncookedOnly::FUtils::GetPinTypeFromParamType(GetBindableParamType()));
}

bool FBindableValueCustomization::IsBindingFunction() const
{
	const FUAFPropertyBinding* Binding = GetFirstBinding();
	return Binding != nullptr && Binding->SourceType == EUAFBindingSourceType::Function && !Binding->FunctionCall.IsNone();
}

bool FBindableValueCustomization::IsBindingExternal() const
{
	// Check owning outer asset on the first found binding, to see if != BindableValue owning asset
	const FUAFPropertyBinding* Binding = GetFirstBinding();
	if (Binding == nullptr)
	{
		return false;
	}

	const UObject* SourceAsset = Binding->GetSourceObject();
	return SourceAsset != nullptr && SourceAsset != CurrentRigVMAsset.Get();
}

bool FBindableValueCustomization::IsBindingCoerced() const
{
	return CachedValidationResult == UncookedOnly::EBindingValidationResult::Valid
		&& FBindableCustomizationUtils::IsCoercionWarning(CachedBindingSourceType, GetBindableParamType());
}

const FSlateBrush* FBindableValueCustomization::GetBindingIndicatorBrush() const
{
	if (UncookedOnly::BindingPropertyUtils::Validation::GetSeverity(CachedValidationResult) == EMessageSeverity::Error)
	{
		return FAppStyle::GetBrush(TEXT("Icons.Error"));
	}

	// Invalid underlying struct type on FBindableStruct
	if ((IsBindableA<FBindableStruct>() && !HasValidBindableStructType()) || CachedValidationResult != UncookedOnly::EBindingValidationResult::Valid)
	{
		return FAppStyle::GetBrush(TEXT("Icons.Warning"));
	}

	if (!HasBinding())
	{
		return GetBindingTypeIconBrush();
	}

	if (IsBindingCoerced())
	{
		return FAppStyle::GetBrush(TEXT("Icons.Convert"));
	}

	return nullptr;
}

FSlateColor FBindableValueCustomization::GetBindingIndicatorColor() const
{
	if (UncookedOnly::BindingPropertyUtils::Validation::GetSeverity(CachedValidationResult) == EMessageSeverity::Error)
	{
		return FSlateColor(FStyleColors::Error);
	}

	if ((IsBindableA<FBindableStruct>() && !HasValidBindableStructType()) || CachedValidationResult != UncookedOnly::EBindingValidationResult::Valid)
	{
		return FSlateColor(FStyleColors::Warning);
	}

	if (!HasBinding())
	{
		return GetBindingTypeColor();
	}

	if (IsBindingCoerced())
	{
		return GetDefault<UUAFEditorUserSettings>()->GetCoercionGlyphColor(CachedBindingSourceType);
	}

	return FSlateColor::UseForeground();
}

FText FBindableValueCustomization::GetBindingIndicatorTooltip() const
{
	if (IsBindableA<FBindableStruct>() && !HasValidBindableStructType())
	{
		return LOCTEXT("LozengeNoStructTypeTooltip", "This FBindableStruct has no struct type. Set one via the owning node's constructor or the meta=(BindableStructType=\"...\") tag.");
	}

	const FAnimNextParamType TargetType = GetBindableParamType();
	if (!HasBinding())
	{
		return FText::Format(LOCTEXT("LozengeIconTypeTooltip", "Type: {0}"), FText::FromString(TargetType.ToString()));
	}

	if (CachedValidationResult != UE::UAF::UncookedOnly::EBindingValidationResult::Valid)
	{
		return UE::UAF::UncookedOnly::BindingPropertyUtils::Validation::ResultToText(CachedValidationResult);
	}

	if (IsBindingCoerced())
	{
		const FText CoercedSourceKind = IsBindingFunction()
			? LOCTEXT("CoercedSourceFunction", "function's return")
			: LOCTEXT("CoercedSourceVariable", "bound variable's");
		return FText::Format(
			LOCTEXT("LozengeCoercedTooltip", "Converts the {0} value from {1} to {2} (possible data loss)"),
			CoercedSourceKind,
			FUtils::GetFriendlyTypeName(CachedBindingSourceType),
			FUtils::GetFriendlyTypeName(TargetType));
	}

	return FText::GetEmpty();
}

void FBindableValueCustomization::RecomputeBindingDisplay()
{
	using namespace UE::UAF::UncookedOnly;

	if (!PropertyHandle.IsValid())
	{
		return;
	}

	const FAnimNextParamType TargetParamType = GetBindableParamType();
	const UObject* UsingAsset = CurrentRigVMAsset.Get();

	EBindingValidationResult ValidationResult = EBindingValidationResult::Valid;
	FName FunctionDisplayName;
	FString SubPropertyDisplayPath;
	FAnimNextParamType BindingSourceType;

	const FUAFPropertyBinding* FirstBinding = GetFirstBinding();
	if (FirstBinding)
	{
		// Cache validation result (invalidated on data/binding changes)
		ValidationResult = BindingPropertyUtils::Validation::ValidatePropertyBinding(*FirstBinding, TargetParamType, UsingAsset, &FunctionDisplayName, &BindingSourceType);

		// Sub-property: resolve the path to authored member names so user-defined-struct members show friendly names.
		if (FirstBinding->SourceType == EUAFBindingSourceType::SubProperty && FirstBinding->SubPropertyPath.NumSegments() > 0)
		{
			SubPropertyDisplayPath = FBindableCustomizationUtils::GetSubPropertyDisplayPath(FirstBinding->SourceVariable, FirstBinding->SubPropertyPath);
		}

	}

	bMultipleValues = false;
	BindableHandle.ForEachConst([this, FirstBinding](const FBindableValueBase& Base) -> bool
	{
		const FUAFPropertyBinding* Binding = Base.GetBinding();
		const bool bDivergent = (Binding == nullptr) != (FirstBinding == nullptr) || (Binding != nullptr && *Binding != *FirstBinding);

		if (bDivergent)
		{
			bMultipleValues = true;
			return false;
		}

		return true;
	});

	CachedValidationResult = ValidationResult;
	CachedFunctionDisplayName = FunctionDisplayName;
	CachedBindingSourceType = BindingSourceType;
	CachedSubPropertyDisplayPath = MoveTemp(SubPropertyDisplayPath);
}

void FBindableValueCustomization::HandleAssetRegistryUpdated(const FAssetData& InAssetData)
{
	if (!PropertyHandle.IsValid() || !CurrentRigVMAsset.IsValid())
	{
		return;
	}

	// Filter against bindable owning asset or any bound function its owning asset
	const bool bRelevantARUpdate = [UpdatedPackageName = InAssetData.PackageName, this]()
    { 
		const UUAFRigVMAsset* OwningAsset = CurrentRigVMAsset.Get();
		if (OwningAsset->GetOutermost()->GetFName() == UpdatedPackageName)
        {
        	return true;
        }
        
		if (const FUAFPropertyBinding* Binding = GetFirstBinding())
		{
			const UObject* SourceObject = Binding->GetSourceObject();
			if (SourceObject != nullptr && SourceObject->GetOutermost()->GetFName() == UpdatedPackageName)
			{
				return true;
			}
		}
		
		return false;
    }();

	if (bRelevantARUpdate)
	{
		RecomputeBindingDisplay();
	}
}

void FBindableValueCustomization::HandleGraphModified(ERigVMGraphNotifType InNotifType, URigVMGraph* /*InGraph*/, UObject* /*InSubject*/)
{
	switch (InNotifType)
	{
	case ERigVMGraphNotifType::PinAdded:
	case ERigVMGraphNotifType::PinRemoved:
	case ERigVMGraphNotifType::PinRenamed:
	case ERigVMGraphNotifType::PinDirectionChanged:
	case ERigVMGraphNotifType::PinTypeChanged:
	case ERigVMGraphNotifType::PinIndexChanged:
		RecomputeBindingDisplay();
		RefreshDetailsView();
		break;
	case ERigVMGraphNotifType::NodeRemoved:
	case ERigVMGraphNotifType::NodeAdded:
	case ERigVMGraphNotifType::NodeRenamed:
	case ERigVMGraphNotifType::FunctionRenamed:
	case ERigVMGraphNotifType::FunctionAccessChanged:
	case ERigVMGraphNotifType::VariableAdded:
	case ERigVMGraphNotifType::VariableRemoved:
	case ERigVMGraphNotifType::VariableRenamed:
	case ERigVMGraphNotifType::GraphChanged:
		RecomputeBindingDisplay();
		break;
	default:
		break;
	}
}

bool FBindableValueCustomization::HasBinding() const
{
	const FBindableValueBase* Bindable = GetFirstBindable();
	return Bindable != nullptr && Bindable->HasBinding();
}

void FBindableValueCustomization::HandleRemoveBinding()
{
	if (!PropertyHandle.IsValid())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ClearBindingTransaction", "Clear Binding"));
	ApplyBindableViaFormattedString<FBindableValueBase>([](FBindableValueBase* Bindable) -> bool
	{
		const bool bHadBinding = Bindable->HasBinding();
		Bindable->ClearBinding();
		return bHadBinding;
	});

	RefreshDetailsView();
}

void FBindableValueCustomization::HandleGoToBinding() const
{
	if (!PropertyHandle.IsValid())
	{
		return;
	}

	const FUAFPropertyBinding* Binding = GetFirstBinding();
	const UObject* BindingAsset = Binding ? Binding->GetSourceObject() : nullptr;
	if (Binding && BindingAsset)
	{		
		// In case details customization is running outside a Workspace editor attempt to open a fresh one instead
		TSharedPtr<Workspace::IWorkspaceEditor> TargetWorkspaceEditor = FBindableCustomizationUtils::GetWorkspaceEditor(BindingAsset, WeakWorkspaceEditor);

		if (TargetWorkspaceEditor.IsValid())
		{
			const bool bIsValidBoundFunction = Binding->SourceType == EUAFBindingSourceType::Function && !Binding->FunctionCall.IsNone();
			if (bIsValidBoundFunction)
			{
				const FRigVMGraphFunctionHeader Header = UncookedOnly::FUtils::ResolveFunctionHeader(Binding->FunctionCall.GetFunction());
				if (Header.IsValid())
				{
					if (IRigVMClientHost* Host = Cast<IRigVMClientHost>(Header.GetFunctionHostObject().GetObject()))
					{
						if (URigVMFunctionLibrary* Library = Host->GetLocalFunctionLibrary())
						{
							if (URigVMLibraryNode* FunctionNode = Library->FindFunction(Header.Name))
							{
								FUtils::OpenFunctionInWorkspace(TargetWorkspaceEditor.ToSharedRef(), FunctionNode);
							}
						}
					}
				}
			}
			else
			{
				FUtils::OpenAssetInWorkspace(TargetWorkspaceEditor.ToSharedRef(), const_cast<UObject*>(BindingAsset));
			}
		}
	}
}

const UScriptStruct* FBindableValueCustomization::GetBindableValueScriptStruct() const
{
	return BindableHandle.GetBindableStruct();
}

const UScriptStruct* FBindableValueCustomization::GetBindableStructType() const
{
	const FBindableStruct* BindableStruct = GetFirstTypedBindable<FBindableStruct>();
	return BindableStruct && BindableStruct->GetStructClass() ? BindableStruct->GetStructClass() : ResolveTypeFromMetaTag<UScriptStruct>(PropertyHandle, BindableStructTypeMetaKey);
}

bool FBindableValueCustomization::HasValidBindableStructType() const
{
	const FBindableStruct* BindableStruct = GetFirstTypedBindable<FBindableStruct>();
	return GetBindableStructType() || (BindableStruct && BindableStruct->GetConstantValue().IsValid());
}

const UClass* FBindableValueCustomization::GetBindableObjectClass() const
{
	const FBindableObject* BindableObject = GetFirstTypedBindable<FBindableObject>();
	return BindableObject && BindableObject->GetObjectClass() ? BindableObject->GetObjectClass() : ResolveTypeFromMetaTag<UClass>(PropertyHandle, BindableObjectTypeMetaKey);
}

const UEnum* FBindableValueCustomization::GetBindableEnumClass() const
{
	const FBindableEnum* BindableEnum = GetFirstTypedBindable<FBindableEnum>();
	return BindableEnum ? BindableEnum->GetEnumClass() : nullptr;
}

TSharedRef<SWidget> FBindableValueCustomization::BuildConstantValueWidget()
{
	const UScriptStruct* BindableType = GetBindableValueScriptStruct();

	TSharedRef<SWidget> ConstantWidget = SNullWidget::NullWidget;

	if (IsBindableA<FBindableEnum>())
	{
		if (const UEnum* EnumClass = GetBindableEnumClass())
		{
			// Match the UENUM property editor row
			ConstantWidget = SNew(SEnumComboBox, EnumClass)
				.ContentPadding(FMargin(2.f, 0.f))
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.CurrentValue_Lambda([Handle = ConstantValueHandle]() -> int32
				{
					int32 Value = 0;
					Handle->GetValue(Value);
					return Value;
				})
				.OnEnumSelectionChanged_Lambda([Handle = ConstantValueHandle](int32 NewValue, ESelectInfo::Type)
				{
					Handle->SetValue(NewValue);
				});
		}
	}
	else if (BindableType == FBindableStruct::StaticStruct())
	{
		if (const UScriptStruct* EffectiveType = GetBindableStructType())
		{
			// FBindableStruct with known type: show type name label
			ConstantWidget = SNew(STextBlock).Text(EffectiveType->GetDisplayNameText());
		}
	}
	else if (BindableType == FBindableObject::StaticStruct())
	{
		// Array elements fall back to the meta-tag class when ObjectClass isn't set.
		const UClass* EffectiveClass = GetBindableObjectClass();

		const bool bShowThumbnail = !PropertyHandle->HasMetaData(TEXT("DisplayThumbnail")) || PropertyHandle->GetBoolMetaData(TEXT("DisplayThumbnail"));

		// The engine picker reads its tag filter from ConstantValue, which has none, so apply the tag filter of the
		// bindable property here. The delegate stays unbound without a tag, so the picker keeps its own behavior
		FOnShouldFilterAsset OnShouldFilterAsset;
		if (TFunction<bool(const FAssetData&)> ShouldFilterAsset = MakeRequiredAssetDataTagsFilter(*PropertyHandle))
		{
			OnShouldFilterAsset.BindLambda([ShouldFilterAsset = MoveTemp(ShouldFilterAsset)](const FAssetData& AssetData)
			{
				return ShouldFilterAsset(AssetData);
			});
		}

		ConstantWidget = SNew(SObjectPropertyEntryBox)
			.PropertyHandle(ConstantValueHandle)
			.AllowedClass(EffectiveClass ? EffectiveClass : UObject::StaticClass())
			.OnShouldFilterAsset(OnShouldFilterAsset)
			.DisplayThumbnail(bShowThumbnail);
	}
	else if (BindableType == FBindableContainer::StaticStruct())
	{
		// The elements are edited in the child rows; the header summarizes the declared type and element count
		ConstantWidget = SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text_Lambda([this]() -> FText
			{
				const FBindableContainer* Container = GetFirstTypedBindable<FBindableContainer>();
				if (Container == nullptr || !Container->GetValueType().IsValid())
				{
					return LOCTEXT("ContainerUntyped", "No container type declared");
				}

				// Blueprint's type wording, e.g. "Array of Object References"
				const FText TypeText = FUtils::GetFriendlyTypeName(Container->GetValueType());
				if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Container->GetValueProperty()))
				{
					const FScriptArrayHelper Helper(ArrayProperty, Container->GetConstantValueMemory());
					return FText::Format(LOCTEXT("ContainerArraySummary", "{0} ({1} {1}|plural(one=element,other=elements))"), TypeText, Helper.Num());
				}
				return TypeText;
			});
	}
	else
	{
		ConstantWidget = ConstantValueHandle->CreatePropertyValueWidgetWithCustomization(nullptr);
	}

	return ConstantWidget;
}

void FBindableValueCustomization::GatherContextObjects(TArray<TWeakObjectPtr<UObject>>& OutObjects) const
{
	FBindableCustomizationUtils::GatherContextObjects(PropertyHandle, PropertyUtilities, OutObjects);
}

void FBindableValueCustomization::ResolveCurrentRigVMAsset()
{
	if (!CurrentRigVMAsset.IsValid())
	{
		TArray<TWeakObjectPtr<UObject>> Objects;
		GatherContextObjects(Objects);
		CurrentRigVMAsset = FBindableCustomizationUtils::ResolveCurrentAsset(Objects);
	}
}

void FBindableValueCustomization::CollectContextFilterAssets()
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	GatherContextObjects(Objects);
	FBindableCustomizationUtils::CollectContextFilterAssets(Objects, ContextFilterAssets);
}

FAnimNextParamType FBindableValueCustomization::GetBindableParamType() const
{
	// Resolves a bindable's target FAnimNextParamType: scalar/math from the type, enum/struct/object from underlying dynamic typing, tag classes as the array-element fallback.
	using EValueType = EPropertyBagPropertyType;
	using EContainerType = EPropertyBagContainerType;

	const UScriptStruct* BindableStructType = GetBindableValueScriptStruct();
	if (!BindableStructType)
	{
		return FAnimNextParamType();
	}

	// FBindableObject resolves via the tag-aware accessor: array elements carry the class only in the meta tag,
	// and the shared GetBindableValueType would fall back to UObject and lose that. So resolve it before delegating.
	if (IsBindableA<FBindableObject>())
	{
		const UClass* ObjClass = GetBindableObjectClass();
		return FAnimNextParamType(EValueType::Object, EContainerType::None, ObjClass ? ObjClass : UObject::StaticClass());
	}

	// Scalar / math / enum / struct resolve from the first selected instance's runtime type.
	const FAnimNextParamType InstanceType = FBindableValueBase::GetBindableValueType(BindableStructType, GetFirstBindable());
	if (InstanceType.IsValid())
	{
		return InstanceType;
	}

	// Array-element FBindableStruct has no instance discriminator (null StructClass, empty ConstantValue); fall back to the meta tag.
	if (IsBindableA<FBindableStruct>())
	{
		if (const UScriptStruct* TagStruct = GetBindableStructType())
		{
			return FAnimNextParamType(EValueType::Struct, EContainerType::None, TagStruct);
		}
	}

	return FAnimNextParamType();
}

void FBindableValueCustomization::RefreshDetailsView() const
{
	if (PropertyUtilities.IsValid())
	{
		PropertyUtilities->RequestForceRefresh();
	}
}

void FBindableValueCustomization::SubscribeToRigVMAssetChanges()
{
	// Some changes are not covered by AR-data updates so we subscribe directly to RigVM client host modified delegate
	TSet<const UObject*> SubscribedEditorDatas;
	auto SubscribeToModified = [this, &SubscribedEditorDatas](const UUAFRigVMAsset* InAsset)
	{
		if (InAsset == nullptr)
		{
			return;
		}

		UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(const_cast<UUAFRigVMAsset*>(InAsset));
		if (EditorData == nullptr || SubscribedEditorDatas.Contains(EditorData))
		{
			return;
		}

		SubscribedEditorDatas.Add(EditorData);
		if (IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData))
		{
			ClientHost->OnModified().RemoveAll(this);
			ClientHost->OnModified().AddSP(this, &FBindableValueCustomization::HandleGraphModified);
		}
	};

	SubscribeToModified(CurrentRigVMAsset.Get());
	BindableHandle.ForEachConst([&SubscribeToModified](const FBindableValueBase& Bindable) -> bool
	{
		if (const FUAFPropertyBinding* Binding = Bindable.GetBinding())
		{
			const UObject* SourceObject = Binding->GetSourceObject();
			SubscribeToModified(Cast<UUAFRigVMAsset>(SourceObject));
		}
		return true;
	});
}

void FBindableValueCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	PropertyHandle = InPropertyHandle;
	BindableHandle = FBindablePropertyHandle(PropertyHandle);
	PropertyUtilities = InCustomizationUtils.GetPropertyUtilities();
	ResolveCurrentRigVMAsset();

	const UScriptStruct* BindableStructType = GetBindableValueScriptStruct();
	if (BindableStructType == nullptr)
	{
		return;
	}
	
	// React to AR changes and any RigVM notifications
	SubscribeToRigVMAssetChanges();
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		OnAssetUpdatedHandle = AssetRegistry->OnAssetUpdated().AddSP(this, &FBindableValueCustomization::HandleAssetRegistryUpdated);
	}

	bHasRequiredBindingMetadataTag = PropertyHandle->HasMetaData(TEXT("RequireBinding"));

	// Element-type restriction for TArray<FBindableStruct>/TArray<FBindableObject>. Array elements are
	// default-constructed (null StructClass/ObjectClass), so the type must come from a property meta tag.
	// HasMetaData/GetMetaData on an element handle transparently reads from the parent array property. The struct
	// and object tags are mutually exclusive, so only the one matching the bindable type is resolved.
	if (IsBindableA<FBindableStruct>())
	{
		UScriptStruct* StructBasedMetadataBindableType = ResolveTypeFromMetaTag<UScriptStruct>(PropertyHandle, BindableStructTypeMetaKey);

		// Align StructClass + constant to the effective type; SetStructClass reports no change when already matching,
		// so ApplyBindableViaFormattedString only writes (and notifies) when something actually changes.
		// The write is not transacted: undoing it would rebuild this row and write it again, which blocks undo.
		ApplyBindableViaFormattedString<FBindableStruct>([StructBasedMetadataBindableType](FBindableStruct* CopyData) -> bool
		{
			UScriptStruct* EffectiveClass = CopyData->GetStructClass() ? CopyData->GetStructClass() : StructBasedMetadataBindableType;
			return CopyData->SetStructClass(EffectiveClass);
		}, EPropertyValueSetFlags::NotTransactable);
	}
	else if (IsBindableA<FBindableObject>())
	{
		// FBindableObject array elements: stamp ObjectClass from the meta tag so the object picker (AllowedClass) and
		// the runtime GetValue<T> check are restricted like a single property; a no-op when ObjectClass is already set.
		if (UClass* ClassBasedMetadataBindableType = ResolveTypeFromMetaTag<UClass>(PropertyHandle, BindableObjectTypeMetaKey))
		{
			ApplyBindableViaFormattedString<FBindableObject>([ClassBasedMetadataBindableType](FBindableObject* CopyData) -> bool
			{
				UClass* EffectiveClass = CopyData->GetObjectClass() ? CopyData->GetObjectClass() : ClassBasedMetadataBindableType;
				return CopyData->SetObjectClass(EffectiveClass);
			}, EPropertyValueSetFlags::NotTransactable);
		}
	}

	// Cache any costly display data to prevent per-frame computations
	RecomputeBindingDisplay();

	const FAnimNextParamType TargetParamType = GetBindableParamType();

	FVariablePickerArgs PickerArgs;
	{
		if (TargetParamType.IsValid() && ShouldApplyPickerTypeFilter(BindableStructType, bHasRequiredBindingMetadataTag))
		{
			PickerArgs.CompatibleTypes = { TargetParamType };
		}

		// Filter out non-enum variable types in case of a FBindableEnum
		if (IsBindableA<FBindableEnum>())
		{
			PickerArgs.OnFilterVariableType = FOnFilterVariableType::CreateLambda([](const FAnimNextParamType& InType) -> EFilterVariableResult
			{
				return InType.GetValueType() == EPropertyBagPropertyType::Enum ? EFilterVariableResult::Include : EFilterVariableResult::Exclude;
			});

			// Enums have multiple types, so generally allow for struct expansion so they can be reached (We can't filter by type)
			PickerArgs.bAllowStructExpansion = true;
		}

		// Write a Variable binding.
		PickerArgs.OnVariablePicked = FOnVariablePicked::CreateSPLambda(this, [this](const FAnimNextSoftVariableReference& SoftRef, const FAnimNextParamType& Type)
		{
			UEnum* EnumClass = Type.IsValid() ? const_cast<UEnum*>(Cast<UEnum>(Type.GetValueTypeObject())) : nullptr;

			FUAFPropertyBinding NewBinding;
			NewBinding.SourceType = EUAFBindingSourceType::Variable;
			NewBinding.SourceVariable = FAnimNextVariableReference(SoftRef);
			ApplyBinding(NewBinding, EnumClass);
		});

		// Write a SubProperty binding.
		PickerArgs.OnSubPropertyVariablePicked = FOnSubPropertyVariablePicked::CreateSPLambda(this, [this](const FAnimNextSoftVariableReference& TopVarRef, const TArray<FName>& SubPropertyPath, const FAnimNextParamType& LeafType)
		{
			UEnum* EnumClass = LeafType.IsValid() ? const_cast<UEnum*>(Cast<UEnum>(LeafType.GetValueTypeObject())) : nullptr;

			FUAFPropertyBinding NewBinding;
			NewBinding.SourceType = EUAFBindingSourceType::SubProperty;
			NewBinding.SourceVariable = FAnimNextVariableReference(TopVarRef);
			for (const FName& Seg : SubPropertyPath)
			{
				NewBinding.SubPropertyPath.AddPathSegment(Seg);
			}
			ApplyBinding(NewBinding, EnumClass);

			FSlateApplication::Get().DismissAllMenus();
		});

		// Resolve the current asset, then populate the context-filter list (selected/outer assets + their referenced variable assets).
		CollectContextFilterAssets();
		FBindableCustomizationUtils::ConfigureContextFilter(PickerArgs, AsShared(), ContextFilterAssets, bIsContextSensitive);
	}

	// Generate the widget representing the ConstantValue part of a FBindableValue type
	TSharedRef<SWidget> ConstantWidget = SNullWidget::NullWidget;
	const FName BindingMemberName = GET_MEMBER_NAME_CHECKED(FBindableValueBase, Binding);
	if (BindableHandle.IsInstancedStructBindable())
	{
		// A function argument holds its bindable in an FInstancedStruct.
		const TArray<TSharedPtr<IPropertyHandle>> MemberHandles = AddHeldStructChildren(PropertyHandle.ToSharedRef());
		ConstantValueHandle = FindMemberHandle(MemberHandles, NAME_ConstantValue);
		BindingHandle = FindMemberHandle(MemberHandles, BindingMemberName);
	}
	else
	{
		ConstantValueHandle = PropertyHandle->GetChildHandle(NAME_ConstantValue);
		BindingHandle = PropertyHandle->GetChildHandle(BindingMemberName, /*bRecurse=*/false);
	}

	if (ConstantValueHandle.IsValid())
	{
		// Forwards any UProperty and runtime metadata to the constant value handle
		if (const FProperty* OuterProperty = PropertyHandle->GetMetaDataProperty())
		{
			if (const TMap<FName, FString>* MetaDataMap = OuterProperty->GetMetaDataMap())
			{
				for (const TPair<FName, FString>& Entry : *MetaDataMap)
				{
					ConstantValueHandle->SetInstanceMetaData(Entry.Key, Entry.Value);
				}
			}
		}
		if (const TMap<FName, FString>* InstanceMap = PropertyHandle->GetInstanceMetaDataMap())
		{
			for (const TPair<FName, FString>& Entry : *InstanceMap)
			{
				ConstantValueHandle->SetInstanceMetaData(Entry.Key, Entry.Value);
			}
		}

		ConstantWidget = BuildConstantValueWidget();
		
		// When the constant value changes through the widget, also notify the parent FBindable(struct) property
		ConstantValueHandle->SetOnPropertyValuePreChange(FSimpleDelegate::CreateSPLambda(this, [this]()
		{
			PropertyHandle->NotifyPreChange();
		}));
		ConstantValueHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSPLambda(this, [this]()
		{
			PropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		}));
	}

	const FProperty* Property = PropertyHandle->GetProperty();
	const bool bIsBoolValue = ConstantValueHandle.IsValid() && ConstantValueHandle->GetPropertyClass() == FBoolProperty::StaticClass();
	if (Property && bIsBoolValue && !PropertyHandle->HasMetaData(TEXT("DisplayName")) && PropertyHandle->GetPropertyDisplayName().EqualTo(Property->GetDisplayNameText()))
	{
		PropertyHandle->SetPropertyDisplayName(FText::FromString(FName::NameToDisplayString(Property->GetAuthoredName(), /*bIsBool=*/true)));
	}

	// Generate the custom row widgets
	InHeaderRow.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.HAlign(HAlign_Fill)
	[
		SNew(SBindableValueDropTarget)
		.TargetType(TargetParamType)
		.BindableStruct(BindableStructType)
		.UsingAsset(CurrentRigVMAsset)
		.OnBindingDropped(SBindableValueDropTarget::FOnBindingDropped::CreateSPLambda(this, [this](const FUAFPropertyBinding& InBinding)
		{
			UEnum* EnumClass = nullptr;
			if (IsBindableA<FBindableEnum>())
			{
				const FAnimNextParamType SourceType = UncookedOnly::BindingPropertyUtils::Validation::GetBindingValueType(InBinding);
				EnumClass = const_cast<UEnum*>(Cast<UEnum>(SourceType.GetValueTypeObject()));
			}

			ApplyBinding(InBinding, EnumClass);
		}))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillContentWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.Clipping(EWidgetClipping::ClipToBounds)
				.MinDesiredWidth(150.f)
				.Visibility_Lambda([this]() -> EVisibility
				{
					// Hide constant value in case binding is set (or required according to UProperty metadata)
					return (bHasRequiredBindingMetadataTag || HasBinding()) ? EVisibility::Collapsed : EVisibility::Visible;
				})
				[
					ConstantWidget
				]
			]

			// Combo-button as the binding (variable/function) picker, full-row in case of bHasRequiredBindingMetadataTag otherwise shown to the right off ConstantWidget
			+ SHorizontalBox::Slot()
			.FillContentWidth(1.f)
			.MinWidth(BindingPickerMinWidth)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.MinDesiredWidth(BindingPickerMinWidth)
				.HAlign(bHasRequiredBindingMetadataTag || HasBinding() ? HAlign_Fill : HAlign_Right)
				[
					SNew(SComboButton)
					.ComboButtonStyle(FAppStyle::Get(), bHasRequiredBindingMetadataTag ? "ComboButton" : "SimpleComboButton")
					.ContentPadding(1.f)
					.ToolTipText_Lambda([this]() -> FText
					{
						if (bMultipleValues)
						{
							return LOCTEXT("LozengeMultipleValues", "Multiple Values");
						}

						FText Result;
						if (const FUAFPropertyBinding* PropertyBinding = GetFirstBinding())
						{
							Result = BuildBindingTooltip(*PropertyBinding);
						}

						return Result;
					})
					.ButtonContent()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.f, 0.f, 2.f, 0.f)
						[
							SNew(SImage)
							.Image_Lambda([this]() -> const FSlateBrush*
							{
								return IsBindingFunction() ? FAppStyle::GetBrush(TEXT("GraphEditor.Function_16x")) : GetBindingTypeIconBrush();
							})
							.ColorAndOpacity_Lambda([this]() -> FSlateColor
							{
								return GetBindingTypeColor();
							})
							.ToolTipText(FText::Format(LOCTEXT("LozengeIconTypeTooltip", "Type: {0}"), FText::FromString(TargetParamType.ToString())))
							.Visibility_Lambda([this]() -> EVisibility
							{
								// Only visible when bound, otherwise type widget is already shown right off the binding label
								return (!bMultipleValues && HasBinding()) ? EVisibility::Visible : EVisibility::Collapsed;
							})
						]
						// Binding-locality iconography  a link glyph for a shared (cross-asset) source, or a bullet-point for a local (same-asset) source (either is shown according to user editor setting)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(4.f, 0.f, 1.f, 0.f)
						[
							SNew(SImage)
							.Image_Lambda([]() -> const FSlateBrush*
							{
								return GetDefault<UUAFEditorUserSettings>()->bMarkLocalBindings ? FAppStyle::GetBrush("Icons.BulletPoint") : FUAFStyle::Get().GetBrush("BindableValue.ExternalLink");
							})
							// Match the detail text height so the marker reads as inline with the binding label
							.DesiredSizeOverride(FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->GetMaxCharacterHeight(IDetailLayoutBuilder::GetDetailFont())))
							.ColorAndOpacity(FSlateColor::UseForeground())
							.ToolTipText_Lambda([]() -> FText
							{
								return GetDefault<UUAFEditorUserSettings>()->bMarkLocalBindings 
									? LOCTEXT("LozengeLocalTooltip", "Bound to a source in this asset")
									: LOCTEXT("LozengeExternalTooltip", "Bound to a source in another asset");
							})
							.Visibility_Lambda([this]() -> EVisibility
							{
								// Only mark an actual binding (in mark-local mode !IsBindingExternal() is also true when unbound).
								if (bMultipleValues || !HasBinding())
								{
									return EVisibility::Collapsed;
								}
								
								const bool bShow = GetDefault<UUAFEditorUserSettings>()->bMarkLocalBindings ? !IsBindingExternal() : IsBindingExternal();
								return bShow ? EVisibility::Visible : EVisibility::Collapsed;
							})
						]
						// Binding label
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						.VAlign(VAlign_Center)
						.HAlign(HAlign_Left)
						.Padding(2.f, 0.f, 0.f, 0.f)
						[
							SNew(STextBlock)
							.Font(IDetailLayoutBuilder::GetDetailFont())
							.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							.Text_Lambda([this]() -> FText
							{
								if (bMultipleValues)
								{
									return LOCTEXT("LozengeMultipleValues", "Multiple Values");
								}

								return GetBindingDisplayName();
							})
						]
						// Repair button, shown when a function binding's arguments no longer match the function's inputs
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(4.f, 0.f, 0.f, 0.f)
						[
							SNew(SButton)
							// SimpleButton's hover colour is the same as the binding picker's, so it wouldn't show.
							.ButtonStyle(FAppStyle::Get(), "HoverHintOnly")
							.ContentPadding(FMargin(2.f, 1.f))
							.IsFocusable(false)
							.ToolTipText(LOCTEXT("UpdateArgumentsTooltip", "Update arguments to match the current function's signature. Existing values are kept where possible."))
							.Visibility_Lambda([this]() -> EVisibility
							{
								const bool bArgumentsOutOfDate = !bMultipleValues && IsBindingFunction() && CachedValidationResult == UncookedOnly::EBindingValidationResult::FunctionArgumentsInvalid;
								return bArgumentsOutOfDate ? EVisibility::Visible : EVisibility::Collapsed;
							})
							.OnClicked_Lambda([this]() -> FReply
							{
								HandleUpdateArguments();
								return FReply::Handled();
							})
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("MessageLog.Fix"))
								.ColorAndOpacity(FSlateColor::UseForeground())
							]
						]
						// Slot for type/warning/coercion iconography
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(4.f, 0.f, 2.f, 0.f)
						[
							SNew(SBox)
							// Forced to 16px in both dimensions
							.HeightOverride(16.f)
							.WidthOverride(16.f)
							.ToolTipText_Lambda([this]() -> FText
							{
								return GetBindingIndicatorTooltip();
							})
							[
								SNew(SImage)
								.Image_Lambda([this]() -> const FSlateBrush*
								{
									return bMultipleValues ? nullptr : GetBindingIndicatorBrush();
								})
								.ColorAndOpacity_Lambda([this]() -> FSlateColor
								{
									return GetBindingIndicatorColor();
								})
							]
						]
					]
					.OnGetMenuContent_Lambda([this, PickerArgs, TargetParamType]() -> TSharedRef<SWidget>
					{
						TSharedRef<SWidgetSwitcher> Switcher = SNew(SWidgetSwitcher);

						// Variables tab
						Switcher->AddSlot()
						[
							SNew(SVariablePicker)
							.Args(PickerArgs)
						];

						// Functions tab
						Switcher->AddSlot()
						[
							SNew(SRigVMFunctionPicker)
							.CurrentAsset(FAssetData(CurrentRigVMAsset.Get()))
							.AllowNew(false)
							.AllowClear(false)
							.ContentOnly(true)
							.FilterAssets(ContextFilterAssets)
							.IsContextSensitive(bIsContextSensitive)
							.OnFilterFunction_Lambda([TargetParamType](const FRigVMGraphFunctionHeader& InHeader) -> bool
							{
								return UncookedOnly::BindingPropertyUtils::Validation::CanFunctionBindToType(InHeader, TargetParamType);
							})
							.OnRigVMFunctionPicked(FOnRigVMFunctionPicked::CreateSPLambda(this, [this](const FRigVMGraphFunctionHeader& InHeader)
							{
								if (!InHeader.IsValid())
								{
									return;
								}

								if (const UUAFRigVMAssetEditorData* EditorData = Cast<UUAFRigVMAssetEditorData>(InHeader.LibraryPointer.GetAssetData().GetAsset()))
								{
									const UUAFRigVMAsset* Asset = UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(EditorData);
									FUAFPropertyBinding NewBinding;
									NewBinding.SourceType = EUAFBindingSourceType::Function;
									NewBinding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(InHeader, Asset));
									ApplyBinding(NewBinding, nullptr);
								}
							}))
						];

						// Tabs in the binding-source picker; the value doubles as the switcher slot index.
						enum class EBindingSourceTab : int32
						{
							Variables = 0,
							Functions = 1,
						};

						// Fixed size box containing switcher for Variables/Function tabs
						TSharedRef<SWidget> SourcePicker = SNew(SBox)
						.WidthOverride(400.f)
						.HeightOverride(400.f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(4.f)
							[
								SNew(SSegmentedControl<EBindingSourceTab>)
								.Value(EBindingSourceTab::Variables)
								.OnValueChanged_Lambda([Switcher](EBindingSourceTab Value)
								{
									Switcher->SetActiveWidgetIndex(static_cast<int32>(Value));
								})
								+SSegmentedControl<EBindingSourceTab>::Slot(EBindingSourceTab::Variables).Text(LOCTEXT("VariablesTab", "Variables"))
								+SSegmentedControl<EBindingSourceTab>::Slot(EBindingSourceTab::Functions).Text(LOCTEXT("FunctionsTab", "Functions"))
							]
							+ SVerticalBox::Slot()
							.FillHeight(1.0f)
							[
								Switcher
							]
						];

						constexpr bool bShouldCloseWindowAfterMenuSelection = true;
						FMenuBuilder MenuBuilder(bShouldCloseWindowAfterMenuSelection, nullptr);

						if (HasBinding())
						{
							MenuBuilder.BeginSection("BindingActions", LOCTEXT("BindingActionsSection", "Binding"));
							{
								MenuBuilder.AddMenuEntry(
									LOCTEXT("GoToBinding", "Go to"),
									LOCTEXT("GoToBindingTooltip", "Open the bound function graph, or the bound variable's owning asset, in this editor"),
									FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"),
									FUIAction(FExecuteAction::CreateSP(this, &FBindableValueCustomization::HandleGoToBinding)));
								MenuBuilder.AddMenuEntry(
									LOCTEXT("RemoveBinding", "Remove Binding"),
									LOCTEXT("RemoveBindingTooltip", "Remove the binding from this property"),
									FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.X"),
									FUIAction(FExecuteAction::CreateSP(this, &FBindableValueCustomization::HandleRemoveBinding)));
							}
							MenuBuilder.EndSection();
						}

						MenuBuilder.BeginSection("BindingSource", LOCTEXT("BindingSourceSection", "Bind to"));
						{
							MenuBuilder.AddWidget(SourcePicker, FText::GetEmpty(), /*bNoIndent*/ true, /*bInSearchable*/ false);
						}
						MenuBuilder.EndSection();

						return MenuBuilder.MakeWidget();
					})
				]
			]
		]
	];

	// Right-click "Clear Binding" context menu action on the detail row.
	if (!bHasRequiredBindingMetadataTag)
	{
		InHeaderRow.AddCustomContextMenuAction(
			FUIAction(
				FExecuteAction::CreateSP(this, &FBindableValueCustomization::HandleRemoveBinding), 
				FCanExecuteAction::CreateSP(this, &FBindableValueCustomization::HasBinding)
			),
			LOCTEXT("ClearBindingAction", "Clear Binding"),
			LOCTEXT("ClearBindingActionTooltip", "Remove the variable binding from this property"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.X")
		);
	}
}

void FBindableValueCustomization::BuildFunctionArgumentRows(IDetailChildrenBuilder& ChildBuilder)
{
	const FUAFPropertyBinding* Binding = GetFirstBinding();
	if (bMultipleValues || !BindingHandle.IsValid() || Binding == nullptr || Binding->SourceType != EUAFBindingSourceType::Function || Binding->FunctionCall.GetArguments().IsEmpty())
	{
		return;
	}

	// The binding is held in an FInstancedStruct.
	const TSharedPtr<IPropertyHandle> FunctionCallHandle = FindMemberHandle(AddHeldStructChildren(BindingHandle.ToSharedRef()), GET_MEMBER_NAME_CHECKED(FUAFPropertyBinding, FunctionCall));
	if (!FunctionCallHandle.IsValid())
	{
		return;
	}

	// Editing an argument can change whether the binding is valid, for example by binding it to a function.
	FunctionCallHandle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FBindableValueCustomization::RecomputeBindingDisplay));
	const bool bArgumentsOutOfDate = CachedValidationResult == UncookedOnly::EBindingValidationResult::FunctionArgumentsInvalid;
	FUAFFunctionCallCustomization::AddArgumentRows(FunctionCallHandle.ToSharedRef(), Binding->FunctionCall, !bArgumentsOutOfDate, ChildBuilder);
}

void FBindableValueCustomization::HandleUpdateArguments()
{
	const FScopedTransaction Transaction(LOCTEXT("UpdateArgumentsTransaction", "Update Binding Arguments"));
	ApplyBindableViaFormattedString<FBindableValueBase>([](FBindableValueBase* Bindable) -> bool
	{
		const FUAFPropertyBinding* ExistingBinding = Bindable->GetBinding();
		if (ExistingBinding == nullptr)
		{
			return false;
		}

		FUAFPropertyBinding Binding = *ExistingBinding;
		if (!UncookedOnly::BindingPropertyUtils::RegenerateFunctionArguments(Binding.FunctionCall))
		{
			return false;
		}

		Bindable->SetBinding(MoveTemp(Binding));
		return true;
	});

	RecomputeBindingDisplay();
	RefreshDetailsView();
}

void FBindableValueCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	BuildFunctionArgumentRows(ChildBuilder);

	// When binding is mandatory (or there is no valid property handle), there are no constant-value children to expose.
	if (bHasRequiredBindingMetadataTag || !ConstantValueHandle.IsValid())
	{
		return;
	}

	// For FBindableStruct with a known StructClass, expose the constant's contents as children.
	if (IsBindableA<FBindableStruct>() && HasValidBindableStructType())
	{
		const TSharedRef<FInstancedStructProvider> StructProvider = MakeShared<FInstancedStructProvider>(ConstantValueHandle);
		const TAttribute<bool> IsConstantEnabled = TAttribute<bool>::CreateLambda([Handle = BindableHandle]()
			{
				return !Handle.FirstHasBinding();
			});

		
		bool bCustomizedProperty = false;
		if (const UStruct* BaseStruct = StructProvider->GetBaseStructure())
		{
			const FPropertyEditorModule* PropertyEditorModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor");
			bCustomizedProperty = PropertyEditorModule && PropertyEditorModule->IsCustomizedStruct(BaseStruct, FCustomPropertyTypeLayoutMap());
			
			if (bCustomizedProperty)
			{
				const FText Label = BaseStruct->GetDisplayNameText();
				const FName PropertyName = ConstantValueHandle->GetProperty()->GetFName();
		
				// A constant type with its own registered IPropertyTypeCustomization has to go through ChildBuilder.AddChildStructure to retain their own customizations.
				IDetailPropertyRow* StructRow = ChildBuilder.AddChildStructure(
					ConstantValueHandle.ToSharedRef(),
					StructProvider,
					PropertyName,
					Label);

				if (StructRow != nullptr)
				{
					StructRow->IsEnabled(IsConstantEnabled);
				}
			}
		}
		
		if (!bCustomizedProperty)
		{
			ConstantValueHandle->RemoveChildren();
			TArray<TSharedPtr<IPropertyHandle>> ChildProperties = ConstantValueHandle->AddChildStructure(StructProvider);
			for (const TSharedPtr<IPropertyHandle>& ChildHandle : ChildProperties)
			{
				if (ChildHandle.IsValid())
				{
					ChildBuilder.AddProperty(ChildHandle.ToSharedRef())
						.IsEnabled(IsConstantEnabled);
				}
			}
		}
	}
	// Explicitly expand FTransform sub-properties to ensure their customizations are picked up
	else if (IsBindableA<FBindableTransform>())
	{
		uint32 NumChildren = 0;
		ConstantValueHandle->GetNumChildren(NumChildren);
		for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
		{
			TSharedPtr<IPropertyHandle> ChildHandle = ConstantValueHandle->GetChildHandle(ChildIndex);
			if (ChildHandle.IsValid())
			{
				ChildBuilder.AddProperty(ChildHandle.ToSharedRef())
					.IsEnabled(TAttribute<bool>::CreateLambda([Handle = BindableHandle]() { return !Handle.FirstHasBinding(); }));
			}
		}
	}
	// FBindableContainer: the constant bag's single value property, edited with the element type's own editors
	// (array rows, struct members, class-restricted object pickers).
	else if (IsBindableA<FBindableContainer>())
	{
		FPropertyBagInstanceDataDetails::FConstructParams Params;
		Params.BagStructProperty = ConstantValueHandle;
		Params.PropUtils = PropertyUtilities;
		Params.ChildRowFeatures = EPropertyBagChildRowFeatures::Fixed;
		ChildBuilder.AddCustomBuilder(MakeShared<FBindableContainerValueDetails>(Params,
			TAttribute<bool>::CreateLambda([Handle = BindableHandle]()
			{
				return !Handle.FirstHasBinding();
			})));
	}

	// All other types: intentionally empty, which hides the ConstantValue child row.
}

FUAFFunctionArgumentCustomization::FUAFFunctionArgumentCustomization(TWeakPtr<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor)
	: WeakWorkspaceEditor(MoveTemp(InWorkspaceEditor))
{
}

void FUAFFunctionArgumentCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	ValueHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFFunctionArgument, Value));
	if (!ValueHandle.IsValid())
	{
		return;
	}

	PropertyUtilities = InCustomizationUtils.GetPropertyUtilities();
	DefaultValue = FindDefaultArgumentValue(InPropertyHandle);

	ValueCustomization = MakeShared<FBindableValueCustomization>(WeakWorkspaceEditor);
	ValueCustomization->CustomizeHeader(ValueHandle.ToSharedRef(), InHeaderRow, InCustomizationUtils);

	// The row's own reset would reset the whole argument, which clears its name.
	InHeaderRow.OverrideResetToDefault(FResetToDefaultOverride::Create(
		FIsResetToDefaultVisible::CreateSP(this, &FUAFFunctionArgumentCustomization::IsResetToDefaultVisible),
		FResetToDefaultHandler::CreateSP(this, &FUAFFunctionArgumentCustomization::ResetToDefault)));

	// The bindable would otherwise name the row after the FInstancedStruct it lives in.
	InHeaderRow.NameContent()
	[
		SNew(STextBlock)
		.Font(IDetailLayoutBuilder::GetDetailFont())
		.Text(InPropertyHandle->GetPropertyDisplayName())
	];

	// The details panel only indents the name column.
	// Indenting the value as well, with the name column's drop shadow, shows which binding the argument belongs to.
	// The indent fills the row's height so that it joins up with the rows above and below.
	if (InHeaderRow.HasValueContent())
	{
		const TSharedRef<SWidget> ValueWidget = InHeaderRow.ValueContent().Widget;
		InHeaderRow.ValueContent()
		.VAlign(VAlign_Fill)
		[
			SNew(SFunctionArgumentIndent, GetFunctionArgumentDepth(InPropertyHandle))
			[
				ValueWidget
			]
		];
	}
}

void FUAFFunctionArgumentCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	if (ValueCustomization.IsValid() && ValueHandle.IsValid())
	{
		ValueCustomization->CustomizeChildren(ValueHandle.ToSharedRef(), ChildBuilder, CustomizationUtils);
	}
}

bool FUAFFunctionArgumentCustomization::IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> /*InPropertyHandle*/) const
{
	bool bDiffersFromDefault = false;
	if (DefaultValue.IsValid() && ValueHandle.IsValid())
	{
		ValueHandle->EnumerateConstRawData([this, &bDiffersFromDefault](const void* InRawData, const int32, const int32)
		{
			const TInstancedStruct<FBindableValueBase>* Value = static_cast<const TInstancedStruct<FBindableValueBase>*>(InRawData);
			bDiffersFromDefault = Value != nullptr && *Value != DefaultValue;
			return !bDiffersFromDefault;
		});
	}
	return bDiffersFromDefault;
}

void FUAFFunctionArgumentCustomization::ResetToDefault(TSharedPtr<IPropertyHandle> /*InPropertyHandle*/)
{
	if (!DefaultValue.IsValid() || !ValueHandle.IsValid())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ResetArgumentTransaction", "Reset Argument to Default"));
	const FBindablePropertyHandle BindableHandle(ValueHandle);
	ValueHandle->SetValueFromFormattedString(BindableHandle.ExportText(DefaultValue.GetScriptStruct(), DefaultValue.GetMemory()));

	// The rows under the argument show its binding, which the reset may have removed.
	if (PropertyUtilities.IsValid())
	{
		PropertyUtilities->RequestForceRefresh();
	}
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
