// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFBindableOutputCustomization.h"

#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "BindableValue/UAFBindableCustomizationUtils.h"
#include "Common/Outliner/OutlinerDragDropOps.h"
#include "DetailWidgetRow.h"
#include "EdGraphSchema_K2.h"
#include "EditorUtils.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "IWorkspaceEditor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "PropertyHandle.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMNotifications.h"
#include "SDropTarget.h"
#include "Settings/UAFEditorUserSettings.h"
#include "Styling/AppStyle.h"
#include "StructUtils/InstancedStruct.h"
#include "Styling/StyleColors.h"
#include "UAFStyle.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/Outliner/VariablesOutlinerEntryItem.h"
#include "Variables/SVariablePicker.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFBindableOutput"

namespace UE::UAF::Editor
{

FBindableOutputCustomization::FBindableOutputCustomization(TWeakPtr<Workspace::IWorkspaceEditor> InWorkspaceEditor)
	: WeakWorkspaceEditor(MoveTemp(InWorkspaceEditor))
{
}

FBindableOutputCustomization::~FBindableOutputCustomization()
{
	if (IAssetRegistry* Registry = IAssetRegistry::Get())
	{
		Registry->OnAssetUpdated().Remove(OnAssetUpdatedHandle);
	}
}

const FBindableOutputBase* FBindableOutputCustomization::GetValue() const
{
	const FBindableOutputBase* Result = nullptr;
	Handle->EnumerateConstRawData([&Result](const void* InData, int32, int32)
	{
		Result = static_cast<const FBindableOutputBase*>(InData);
		return Result == nullptr;
	});
	return Result;
}

FAnimNextParamType FBindableOutputCustomization::GetValueType() const
{
	if (const UObject* Declared = DeclaredTypeObject.Get())
	{
		if (WrapperType == FBindableOutputStruct::StaticStruct())
		{
			return FAnimNextParamType(EPropertyBagPropertyType::Struct, EPropertyBagContainerType::None, Declared);
		}
		if (WrapperType == FBindableOutputObject::StaticStruct())
		{
			return FAnimNextParamType(EPropertyBagPropertyType::Object, EPropertyBagContainerType::None, Declared);
		}
		if (WrapperType == FBindableOutputEnum::StaticStruct())
		{
			return FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, Declared);
		}
	}
	return FBindableOutputBase::GetBindableOutputType(WrapperType, GetValue());
}

const UObject* FBindableOutputCustomization::ResolveDeclaredTypeObject() const
{
	if (WrapperType == FBindableOutputStruct::StaticStruct())
	{
		const FString DeclaredPath = Handle->GetMetaData("BindableStructType");
		if (!DeclaredPath.IsEmpty())
		{
			return LoadObject<UScriptStruct>(nullptr, *DeclaredPath);
		}
	}
	else if (WrapperType == FBindableOutputObject::StaticStruct())
	{
		const FString DeclaredPath = Handle->GetMetaData("BindableObjectType");
		if (!DeclaredPath.IsEmpty())
		{
			return LoadObject<UClass>(nullptr, *DeclaredPath);
		}
	}

	// The owning struct or class default carries any type fixed in C++.
	// Container elements are default-constructed and have no such default.
	const FProperty* Property = Handle->GetProperty();
	if (Property == nullptr || Property->GetOwner<FProperty>() != nullptr)
	{
		return nullptr;
	}
	const UStruct* Owner = Property->GetOwnerStruct();
	const FBindableOutputBase* Default = nullptr;
	FInstancedStruct OwnerDefaults;
	if (const UScriptStruct* OwnerStruct = Cast<UScriptStruct>(Owner))
	{
		OwnerDefaults.InitializeAs(OwnerStruct);
		Default = Property->ContainerPtrToValuePtr<FBindableOutputBase>(OwnerDefaults.GetMemory());
	}
	else if (const UClass* OwnerClass = Cast<UClass>(Owner))
	{
		Default = Property->ContainerPtrToValuePtr<FBindableOutputBase>(OwnerClass->GetDefaultObject());
	}
	if (Default == nullptr)
	{
		return nullptr;
	}
	if (WrapperType == FBindableOutputStruct::StaticStruct())
	{
		return static_cast<const FBindableOutputStruct*>(Default)->StructClass;
	}
	if (WrapperType == FBindableOutputObject::StaticStruct())
	{
		return static_cast<const FBindableOutputObject*>(Default)->ObjectClass;
	}
	if (WrapperType == FBindableOutputEnum::StaticStruct())
	{
		return static_cast<const FBindableOutputEnum*>(Default)->EnumClass;
	}
	return nullptr;
}

bool FBindableOutputCustomization::CanTarget(const FAnimNextVariableReference& Reference) const
{
	if (!Reference.IsValid())
	{
		return false;
	}
	const FAnimNextParamType Type = UncookedOnly::FUtils::FindVariableType(Reference);
	if (!Type.IsValid() || Type.GetContainerType() != EPropertyBagContainerType::None)
	{
		return false;
	}
	if (const UUAFRigVMAsset* Provider = Cast<UUAFRigVMAsset>(Reference.GetObject()))
	{
		const UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(Provider);
		if (EditorData != nullptr)
		{
			const IUAFRigVMVariableInterface* Entry = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(Reference.GetName()));
			if (Entry == nullptr || !IsAnimationWritable(Entry->GetVariableScope()))
			{
				return false;
			}
			if (Entry->GetVariableScope() == EUAFVariableScope::Local && Provider != UsingAsset.Get())
			{
				return false;
			}
		}
	}
	return true;
}

bool FBindableOutputCustomization::CanBind(const FUAFOutputPropertyBinding& InBinding) const
{
	if (!CanTarget(InBinding.TargetVariable))
	{
		return false;
	}
	const FAnimNextParamType TargetType = UncookedOnly::BindingPropertyUtils::Validation::GetBindingValueType(InBinding);
	if (WrapperType == FBindableOutputEnum::StaticStruct() && TargetType.GetValueType() != EPropertyBagPropertyType::Enum)
	{
		return false;
	}
	if (WrapperType == FBindableOutputStruct::StaticStruct() && TargetType.GetValueType() != EPropertyBagPropertyType::Struct)
	{
		return false;
	}
	// Picker selection can author a provider entry; all other validation must already pass.
	const UncookedOnly::EBindingValidationResult Result = UncookedOnly::BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(
		InBinding, GetValueType(), InBinding.TargetVariable.GetObject());
	if (Result != UncookedOnly::EBindingValidationResult::Valid)
	{
		return false;
	}
	// Accept a missing entry only if the pick can add it: a native struct, or a Shared Variables provider that isn't circular.
	UUAFRigVMAsset* Asset = UsingAsset.Get();
	const UObject* Provider = InBinding.TargetVariable.GetObject();
	if (Asset == nullptr || Cast<UScriptStruct>(Provider) != nullptr || UncookedOnly::FUtils::HasSharedVariableDependency(Asset, Provider))
	{
		return true;
	}
	const UUAFSharedVariables* SharedVariables = Cast<UUAFSharedVariables>(Provider);
	return SharedVariables != nullptr && UncookedOnly::FUtils::CanAddSharedVariablesReference(UncookedOnly::FUtils::GetEditorData(Asset), SharedVariables);
}

void FBindableOutputCustomization::UpdateType(FBindableOutputBase& Value)
{
	const FUAFOutputPropertyBinding* Binding = Value.GetBinding();
	const FAnimNextParamType Type = Binding ? UncookedOnly::BindingPropertyUtils::Validation::GetBindingValueType(*Binding) : FAnimNextParamType();
	// A declared type is fixed; otherwise the wrapper follows its current destination.
	const UObject* TypeObject = DeclaredTypeObject.IsValid() ? DeclaredTypeObject.Get() : Type.GetValueTypeObject();
	FBindableOutputBase::SetBindableOutputTypeObject(WrapperType, Value, TypeObject);
}

void FBindableOutputCustomization::Apply(TFunctionRef<void(FBindableOutputBase&)> InMutation, TFunctionRef<void()> InPrepare)
{
	FBindableCustomizationUtils::ApplyBindingEdit(Handle, LOCTEXT("EditOutputBinding", "Edit UAF Output Binding"), InPrepare, [&InMutation](void* InData)
	{
		InMutation(*static_cast<FBindableOutputBase*>(InData));
	});
	RefreshBindingState();
	if (PropertyUtilities.IsValid())
	{
		PropertyUtilities->RequestForceRefresh();
	}
}

void FBindableOutputCustomization::Pick(const FUAFOutputPropertyBinding& InBinding)
{
	if (!CanBind(InBinding))
	{
		return;
	}
	Apply([this, &InBinding](FBindableOutputBase& Value)
	{
		Value.SetBinding(InBinding);
		UpdateType(Value);
	}, [this, &InBinding]()
	{
		if (UsingAsset.IsValid())
		{
			if (const UUAFSharedVariables* Provider = Cast<UUAFSharedVariables>(InBinding.TargetVariable.GetObject()))
			{
				if (Provider != UsingAsset.Get())
				{
					UncookedOnly::FUtils::EnsureSharedVariableDependency(UncookedOnly::FUtils::GetEditorData(UsingAsset.Get()), Provider, true);
				}
			}
			else if (const UScriptStruct* ProviderStruct = Cast<UScriptStruct>(InBinding.TargetVariable.GetObject()))
			{
				UncookedOnly::FUtils::EnsureSharedVariableStructDependency(UncookedOnly::FUtils::GetEditorData(UsingAsset.Get()), ProviderStruct);
			}
		}
	});
	FSlateApplication::Get().DismissAllMenus();
}

void FBindableOutputCustomization::ClearBinding()
{
	Apply([this](FBindableOutputBase& Value)
	{
		Value.ClearBinding();
		UpdateType(Value);
	}, []()
	{
	});
}

void FBindableOutputCustomization::GoToBinding() const
{
	if (bMultipleValues)
	{
		return;
	}
	const FBindableOutputBase* Value = GetValue();
	const FUAFOutputPropertyBinding* Binding = Value ? Value->GetBinding() : nullptr;
	const UObject* Asset = Binding ? Binding->TargetVariable.GetObject().Get() : nullptr;
	if (Asset != nullptr)
	{
		if (TSharedPtr<Workspace::IWorkspaceEditor> Editor = FBindableCustomizationUtils::GetWorkspaceEditor(Asset, WeakWorkspaceEditor))
		{
			FUtils::OpenAssetInWorkspace(Editor.ToSharedRef(), const_cast<UObject*>(Asset));
		}
	}
}

TOptional<FAnimNextVariableReference> FBindableOutputCustomization::ResolveDrop(const TSharedPtr<FDragDropOperation>& Operation) const
{
	if (!Operation || !Operation->IsOfType<FVariableDragDropOp>())
	{
		return {};
	}
	const TSharedPtr<FVariableDragDropOp> DragDropOperation = StaticCastSharedPtr<FVariableDragDropOp>(Operation);
	const TSharedPtr<FVariablesOutlinerEntryItem> Item = DragDropOperation->WeakItem.Pin();
	if (!Item)
	{
		return {};
	}
	FAnimNextVariableReference Reference;
	if (UAnimNextVariableEntry* Entry = Item->WeakEntry.Get())
	{
		if (const UUAFRigVMAsset* Provider = Entry->GetTypedOuter<UUAFRigVMAsset>())
		{
			const IUAFRigVMVariableInterface* Variable = Entry;
			Reference = FAnimNextVariableReference::FromNameAndGuid(Variable->GetVariableName(), Variable->GetGuid(), Provider);
		}
	}
	else if (const FProperty* Property = Item->PropertyPath.Get())
	{
		if (const UScriptStruct* Struct = Cast<UScriptStruct>(Property->GetOwnerStruct()))
		{
			Reference = FAnimNextVariableReference::FromProperty(Property, Struct);
		}
	}
	FUAFOutputPropertyBinding Binding;
	Binding.TargetVariable = Reference;
	return CanBind(Binding) ? TOptional<FAnimNextVariableReference>(Reference) : TOptional<FAnimNextVariableReference>();
}

FVariablePickerArgs FBindableOutputCustomization::MakePickerArgs()
{
	FVariablePickerArgs Args;
	Args.bIsOutputBinding = true;
	Args.bAllowStructExpansion = true;
	const FAnimNextParamType Type = GetValueType();
	if (Type.IsValid())
	{
		Args.CompatibleTypes = { Type };
	}
	Args.OnFilterVariableType = FOnFilterVariableType::CreateSPLambda(this, [this](const FAnimNextParamType& InType)
	{
		if (InType.GetContainerType() != EPropertyBagContainerType::None)
		{
			return EFilterVariableResult::Exclude;
		}
		if (WrapperType == FBindableOutputEnum::StaticStruct() && InType.GetValueType() != EPropertyBagPropertyType::Enum
			&& InType.GetValueType() != EPropertyBagPropertyType::Struct)
		{
			return EFilterVariableResult::Exclude;
		}
		return EFilterVariableResult::Include;
	});
	Args.OnVariablePicked = FOnVariablePicked::CreateSPLambda(this, [this](const FAnimNextSoftVariableReference& InReference, const FAnimNextParamType&)
	{
		Pick(FUAFOutputPropertyBinding::Make(FAnimNextVariableReference(InReference)));
	});
	Args.OnSubPropertyVariablePicked = FOnSubPropertyVariablePicked::CreateSPLambda(this, [this](const FAnimNextSoftVariableReference& InReference, const TArray<FName>& InPath, const FAnimNextParamType&)
	{
		Pick(FUAFOutputPropertyBinding::Make(FAnimNextVariableReference(InReference), InPath));
	});
	// Registry flags keep Input declarations out of the list without loading a provider; the pick still validates.
	FBindableCustomizationUtils::ConfigureContextFilter(Args, AsShared(), ContextFilterAssets, bIsContextSensitive, EAnimNextExportedVariableFlags::Input);
	return Args;
}

void FBindableOutputCustomization::RecomputeBindingDisplay()
{
	CachedValidationResult = UncookedOnly::EBindingValidationResult::Valid;
	CachedTargetType = FAnimNextParamType();
	CachedSubPropertyDisplayPath.Reset();
	const FBindableOutputBase* FirstValue = GetValue();
	const FUAFOutputPropertyBinding* FirstBinding = FirstValue ? FirstValue->GetBinding() : nullptr;
	if (FirstBinding != nullptr)
	{
		CachedValidationResult = UncookedOnly::BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(*FirstBinding, GetValueType(), UsingAsset.Get());
		CachedTargetType = UncookedOnly::BindingPropertyUtils::Validation::GetBindingValueType(*FirstBinding);
		CachedSubPropertyDisplayPath = FBindableCustomizationUtils::GetSubPropertyDisplayPath(FirstBinding->TargetVariable, FirstBinding->SubPropertyPath);
	}
	bMultipleValues = false;
	Handle->EnumerateConstRawData([this, FirstBinding](const void* InData, int32, int32)
	{
		if (InData != nullptr)
		{
			const FBindableOutputBase& Value = *static_cast<const FBindableOutputBase*>(InData);
			const FUAFOutputPropertyBinding* Binding = Value.GetBinding();
			bMultipleValues = (Binding == nullptr) != (FirstBinding == nullptr);
			if (Binding != nullptr && FirstBinding != nullptr)
			{
				bMultipleValues = !FUAFOutputPropertyBinding::StaticStruct()->CompareScriptStruct(Binding, FirstBinding, 0);
			}
		}
		return !bMultipleValues;
	});
}

void FBindableOutputCustomization::RefreshBindingState()
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	FBindableCustomizationUtils::GatherContextObjects(Handle, PropertyUtilities, Objects);
	if (!UsingAsset.IsValid())
	{
		UsingAsset = FBindableCustomizationUtils::ResolveCurrentAsset(Objects);
	}
	FBindableCustomizationUtils::CollectContextFilterAssets(Objects, ContextFilterAssets);
	TSet<const UUAFRigVMAsset*> Providers;
	Providers.Add(UsingAsset.Get());
	Handle->EnumerateConstRawData([&Providers](const void* InData, int32, int32)
	{
		if (const FBindableOutputBase* Value = static_cast<const FBindableOutputBase*>(InData))
		{
			if (const FUAFOutputPropertyBinding* Binding = Value->GetBinding())
			{
				Providers.Add(Cast<UUAFRigVMAsset>(Binding->TargetVariable.GetObject()));
			}
		}
		return true;
	});
	for (const UUAFRigVMAsset* Provider : Providers)
	{
		if (Provider != nullptr)
		{
			if (IRigVMClientHost* Host = Cast<IRigVMClientHost>(UncookedOnly::FUtils::GetEditorData(const_cast<UUAFRigVMAsset*>(Provider))))
			{
				Host->OnModified().RemoveAll(this);
				Host->OnModified().AddSP(this, &FBindableOutputCustomization::HandleGraphModified);
			}
		}
	}
	RecomputeBindingDisplay();
}

void FBindableOutputCustomization::HandleAssetRegistryUpdated(const FAssetData& InAssetData)
{
	const UUAFRigVMAsset* Asset = UsingAsset.Get();
	bool bRelevant = Asset != nullptr && Asset->GetOutermost()->GetFName() == InAssetData.PackageName;
	Handle->EnumerateConstRawData([&bRelevant, &InAssetData](const void* InData, int32, int32)
	{
		if (const FBindableOutputBase* Value = static_cast<const FBindableOutputBase*>(InData))
		{
			if (const FUAFOutputPropertyBinding* Binding = Value->GetBinding())
			{
				if (const UObject* Provider = Binding->TargetVariable.GetObject())
				{
					bRelevant |= Provider->GetOutermost()->GetFName() == InAssetData.PackageName;
				}
			}
		}
		return !bRelevant;
	});
	if (bRelevant)
	{
		RecomputeBindingDisplay();
	}
}

void FBindableOutputCustomization::HandleGraphModified(ERigVMGraphNotifType InType, URigVMGraph* InGraph, UObject* InSubject)
{
	switch (InType)
	{
	case ERigVMGraphNotifType::NodeRemoved:
	case ERigVMGraphNotifType::NodeAdded:
	case ERigVMGraphNotifType::NodeRenamed:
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

bool FBindableOutputCustomization::IsBindingCoerced() const
{
	return CachedValidationResult == UncookedOnly::EBindingValidationResult::Valid
		&& FBindableCustomizationUtils::IsCoercionWarning(GetValueType(), CachedTargetType);
}

FText FBindableOutputCustomization::GetBindingDisplayName() const
{
	if (bMultipleValues)
	{
		return LOCTEXT("MultipleValues", "Multiple Values");
	}
	const FBindableOutputBase* Value = GetValue();
	if (const FUAFOutputPropertyBinding* Binding = Value ? Value->GetBinding() : nullptr)
	{
		FString Name = Binding->TargetVariable.GetName().ToString();
		if (!CachedSubPropertyDisplayPath.IsEmpty())
		{
			Name += TEXT(".") + CachedSubPropertyDisplayPath;
		}
		return FText::FromString(Name);
	}
	return LOCTEXT("UnboundOutput", "Unbound output");
}

FText FBindableOutputCustomization::GetBindingTooltip() const
{
	if (bMultipleValues)
	{
		return LOCTEXT("MultipleValues", "Multiple Values");
	}
	FString Text = GetBindingDisplayName().ToString();
	const FBindableOutputBase* Value = GetValue();
	if (const FUAFOutputPropertyBinding* Binding = Value ? Value->GetBinding() : nullptr)
	{
		Text += TEXT("\n") + GetPathNameSafe(Binding->TargetVariable.GetObject());
	}
	if (CachedValidationResult != UncookedOnly::EBindingValidationResult::Valid)
	{
		Text += TEXT("\n\n") + UncookedOnly::BindingPropertyUtils::Validation::ResultToText(CachedValidationResult).ToString();
	}
	else if (IsBindingCoerced())
	{
		Text += TEXT("\n\n") + FText::Format(LOCTEXT("OutputConversion", "Converts the output value from {0} to {1} (possible data loss)"),
			FUtils::GetFriendlyTypeName(GetValueType()), FUtils::GetFriendlyTypeName(CachedTargetType)).ToString();
	}
	return FText::FromString(Text);
}

void FBindableOutputCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InHandle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils)
{
	Handle = InHandle;
	PropertyUtilities = Utils.GetPropertyUtilities();
	WrapperType = CastFieldChecked<FStructProperty>(Handle->GetProperty())->Struct;
	DeclaredTypeObject = ResolveDeclaredTypeObject();
	RefreshBindingState();
	Handle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FBindableOutputCustomization::RefreshBindingState));
	Handle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FBindableOutputCustomization::RefreshBindingState));
	if (IAssetRegistry* Registry = IAssetRegistry::Get())
	{
		OnAssetUpdatedHandle = Registry->OnAssetUpdated().AddSP(this, &FBindableOutputCustomization::HandleAssetRegistryUpdated);
	}

	Row.NameContent()[Handle->CreatePropertyNameWidget()]
	.ValueContent().MinDesiredWidth(260.f)
	[
		SNew(SDropTarget)
		.OnAllowDrop_Lambda([this](TSharedPtr<FDragDropOperation> Operation)
		{
			return ResolveDrop(Operation).IsSet();
		})
		.OnDropped_Lambda([this](const FGeometry&, const FDragDropEvent& Event)
		{
			const TOptional<FAnimNextVariableReference> Reference = ResolveDrop(Event.GetOperation());
			if (Reference.IsSet())
			{
				FUAFOutputPropertyBinding Binding;
				Binding.TargetVariable = Reference.GetValue();
				Pick(Binding);
				return FReply::Handled();
			}
			return FReply::Unhandled();
		})
		[
			SNew(SComboButton)
			.ToolTipText_Lambda([this]()
			{
				return GetBindingTooltip();
			})
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.f)
				[
					SNew(SImage)
					.Image_Lambda([this]()
					{
						return FBlueprintEditorUtils::GetIconFromPin(UncookedOnly::FUtils::GetPinTypeFromParamType(GetValueType()), true);
					})
					.ColorAndOpacity_Lambda([this]()
					{
						return GetDefault<UEdGraphSchema_K2>()->GetPinTypeColor(UncookedOnly::FUtils::GetPinTypeFromParamType(GetValueType()));
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.f)
				[
					SNew(SImage)
					.Image_Lambda([]()
					{
						return GetDefault<UUAFEditorUserSettings>()->bMarkLocalBindings
							? FAppStyle::GetBrush("Icons.BulletPoint") : FUAFStyle::Get().GetBrush("BindableValue.ExternalLink");
					})
					.Visibility_Lambda([this]()
					{
						const FBindableOutputBase* Value = GetValue();
						const FUAFOutputPropertyBinding* Binding = Value ? Value->GetBinding() : nullptr;
						if (bMultipleValues || Binding == nullptr)
						{
							return EVisibility::Collapsed;
						}
						const bool bExternal = Binding->TargetVariable.GetObject() != UsingAsset.Get();
						return bExternal != GetDefault<UUAFEditorUserSettings>()->bMarkLocalBindings ? EVisibility::Visible : EVisibility::Collapsed;
					})
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(2.f)
				[
					SNew(STextBlock).Text_Lambda([this]()
					{
						return GetBindingDisplayName();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.f)
				[
					SNew(SImage)
					.Image_Lambda([this]() -> const FSlateBrush*
					{
						if (bMultipleValues)
						{
							return nullptr;
						}
						if (CachedValidationResult != UncookedOnly::EBindingValidationResult::Valid)
						{
							return FAppStyle::GetBrush("Icons.Warning");
						}
						return IsBindingCoerced() ? FAppStyle::GetBrush("Icons.Convert") : nullptr;
					})
					.ColorAndOpacity_Lambda([this]()
					{
						return IsBindingCoerced() ? GetDefault<UUAFEditorUserSettings>()->GetCoercionGlyphColor(GetValueType()) : FSlateColor(FStyleColors::Warning);
					})
				]
			]
			.OnGetMenuContent_Lambda([this]()
			{
				FMenuBuilder Menu(true, nullptr);
				Menu.BeginSection("BindingActions", LOCTEXT("BindingActions", "Binding"));
				Menu.AddMenuEntry(LOCTEXT("GoToBinding", "Go to"), LOCTEXT("GoToBindingTooltip", "Open the destination variable's owning asset"),
					FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"),
					FUIAction(FExecuteAction::CreateSP(this, &FBindableOutputCustomization::GoToBinding)));
				Menu.AddMenuEntry(LOCTEXT("RemoveBinding", "Remove Binding"), LOCTEXT("RemoveBindingTooltip", "Remove the output destination"),
					FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.X"),
					FUIAction(FExecuteAction::CreateSP(this, &FBindableOutputCustomization::ClearBinding)));
				Menu.EndSection();
				Menu.AddWidget(SNew(SVariablePicker).Args(MakePickerArgs()), FText::GetEmpty(), true, false);
				return Menu.MakeWidget();
			})
		]
	];
}

void FBindableOutputCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InHandle, IDetailChildrenBuilder& Children, IPropertyTypeCustomizationUtils&)
{
	// A class fixed by metadata or a C++ default comes from the declaration, so its row is hidden.
	if (DeclaredTypeObject.IsValid() || !InHandle->GetMetaData("BindableStructType").IsEmpty() || !InHandle->GetMetaData("BindableObjectType").IsEmpty())
	{
		return;
	}
	for (FName Name : { FName("StructClass"), FName("EnumClass"), FName("ObjectClass") })
	{
		if (TSharedPtr<IPropertyHandle> Child = InHandle->GetChildHandle(Name))
		{
			if (Child->IsValidHandle())
			{
				Children.AddProperty(Child.ToSharedRef());
			}
		}
	}
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
