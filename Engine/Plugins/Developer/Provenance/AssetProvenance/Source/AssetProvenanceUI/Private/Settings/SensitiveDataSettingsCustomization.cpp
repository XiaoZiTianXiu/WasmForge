// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/SensitiveDataSettingsCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IAssetProvenanceModule.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "Misc/Optional.h"
#include "PropertyHandle.h"
#include "Provenance/Settings/SensitiveDataSettings.h"
#include "Sensitivity/ISensitiveDataServiceRegistry.h"
#include "Sensitivity/Interface/ISensitiveDataStorageService.h"
#include "Styling/StyleColors.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SensitiveDataSettingsCustomization"

namespace UE::AssetProvenanceUI::SensitiveDataSettingsCustomizationDetail
{
/** @return Unset when the edited objects disagree. */
static TOptional<FName> GetValue(const IPropertyHandle& InHandle)
{
	FName Value;
	return InHandle.GetValue(Value) == FPropertyAccess::Success ? TOptional<FName>(Value) : TOptional<FName>();
}

static bool IsRegistered(FName InService)
{
	using namespace AssetProvenance;

	const Sensitivity::ISensitiveDataServiceRegistry& Registry = IAssetProvenanceModule::Get().GetSensitiveDataServiceRegistry();
	return Registry.Find(InService).IsValid();
}

static bool IsAnyServiceRegistered()
{
	using namespace AssetProvenance;

	const Sensitivity::ISensitiveDataServiceRegistry& Registry = IAssetProvenanceModule::Get().GetSensitiveDataServiceRegistry();
	return !Registry.GetNames().IsEmpty();
}

static FText MakeOptionText(FName InOption)
{
	return InOption.IsNone() ? LOCTEXT("None", "None") : FText::FromName(InOption);
}

static FText MakeValueText(const IPropertyHandle& InHandle)
{
	const TOptional<FName> Value = GetValue(InHandle);
	if (!Value)
	{
		return LOCTEXT("MultipleValues", "Multiple Values");
	}

	if (Value->IsNone())
	{
		return IsAnyServiceRegistered() ? LOCTEXT("None", "None") : LOCTEXT("NoneAvailable", "None available");
	}

	// Kept rather than reset to None, so the setting survives while the plugin registering the service is disabled.
	if (!IsRegistered(*Value))
	{
		return FText::Format(LOCTEXT("NotRegistered", "{0} (not registered)"), FText::FromName(*Value));
	}

	return FText::FromName(*Value);
}

static FSlateColor MakeValueColor(const IPropertyHandle& InHandle)
{
	const TOptional<FName> Value = GetValue(InHandle);
	const bool bIsUnregistered = Value && !Value->IsNone() && !IsRegistered(*Value);
	return bIsUnregistered ? FStyleColors::Warning : FSlateColor::UseForeground();
}

static FText MakeToolTipText(const IPropertyHandle& InHandle)
{
	if (IsAnyServiceRegistered())
	{
		return InHandle.GetToolTipText();
	}

	return LOCTEXT("NoneRegistered.ToolTip", "No storage service is registered. A plugin has to register one with IAssetProvenanceModule::GetSensitiveDataServiceRegistry.");
}
}

namespace UE::AssetProvenanceUI
{
TSharedRef<IPropertyTypeCustomization> FSensitiveDataSettingsCustomization::MakeInstance()
{
	return MakeShared<FSensitiveDataSettingsCustomization>();
}

void FSensitiveDataSettingsCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InUtils
	)
{
	InHeaderRow.NameContent()
	[
		InPropertyHandle->CreatePropertyNameWidget()
	];
}

void FSensitiveDataSettingsCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InUtils
	)
{
	const FName StorageServiceName = GET_MEMBER_NAME_CHECKED(FAssetProvenance_SensitiveDataSettings, StorageService);

	uint32 NumChildren = 0;
	InPropertyHandle->GetNumChildren(NumChildren);
	for (uint32 Index = 0; Index < NumChildren; ++Index)
	{
		const TSharedPtr<IPropertyHandle> Child = InPropertyHandle->GetChildHandle(Index);
		if (!Child)
		{
			continue;
		}

		const FProperty* const Property = Child->GetProperty();
		if (Property && Property->GetFName() == StorageServiceName)
		{
			AddStorageServiceRow(InChildBuilder, Child.ToSharedRef());
			continue;
		}

		InChildBuilder.AddProperty(Child.ToSharedRef());
	}
}

void FSensitiveDataSettingsCustomization::AddStorageServiceRow(
	IDetailChildrenBuilder& InChildBuilder, const TSharedRef<IPropertyHandle>& InStorageServiceHandle
	)
{
	using namespace SensitiveDataSettingsCustomizationDetail;

	InChildBuilder.AddProperty(InStorageServiceHandle).CustomWidget()
	.NameContent()
	[
		InStorageServiceHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		SAssignNew(ComboBox, SComboBox<FName>)
		.OptionsSource(&Options)
		.OnComboBoxOpening_Lambda([this]()
		{
			using namespace AssetProvenance;

			Options = { NAME_None };
			const Sensitivity::ISensitiveDataServiceRegistry& Registry = IAssetProvenanceModule::Get().GetSensitiveDataServiceRegistry();
			Options.Append(Registry.GetNames());
			ComboBox->RefreshOptions();
		})
		.OnGenerateWidget_Lambda([](FName InOption)
		{
			return SNew(STextBlock)
				.Text(MakeOptionText(InOption))
				.Font(IDetailLayoutBuilder::GetDetailFont());
		})
		.OnSelectionChanged_Lambda([InStorageServiceHandle](FName InSelected, ESelectInfo::Type InSelectInfo)
		{
			// Direct selections come from RefreshOptions, not from the user.
			if (InSelectInfo != ESelectInfo::Direct)
			{
				InStorageServiceHandle->SetValue(InSelected);
			}
		})
		.IsEnabled_Lambda([InStorageServiceHandle]()
		{
			return IsAnyServiceRegistered() && InStorageServiceHandle->IsEditable();
		})
		.ToolTipText_Lambda([InStorageServiceHandle]()
		{
			return MakeToolTipText(*InStorageServiceHandle);
		})
		.Content()
		[
			SNew(STextBlock)
			.Text_Lambda([InStorageServiceHandle]()
			{
				return MakeValueText(*InStorageServiceHandle);
			})
			.ColorAndOpacity_Lambda([InStorageServiceHandle]()
			{
				return MakeValueColor(*InStorageServiceHandle);
			})
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
	];
}
}

#undef LOCTEXT_NAMESPACE
