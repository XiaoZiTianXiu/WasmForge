// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/MediaIOVideoTimecodeConfigurationCustomization.h"

#include "Algo/Transform.h"
#include "DetailWidgetRow.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Engine/TimecodeProvider.h"
#include "Framework/Application/SlateApplication.h"
#include "MediaIOPermutationsSelectorBuilder.h"
#include "IMediaIOCoreDeviceProvider.h"
#include "IMediaIOCoreModule.h"
#include "ObjectEditorUtils.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SMediaPermutationsSelector.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "MediaIOVideoTimecodeConfigurationCustomization"

namespace MediaIOVideoTimecodeConfigurationCustomization
{
	static const FName NAME_TimecodeFormat("TimecodeFormat");

	struct FMediaTimecodePermutationsSelectorBuilder
	{
		static bool IdenticalProperty(FName ColumnName, const FMediaIOVideoTimecodeConfiguration& Left, const FMediaIOVideoTimecodeConfiguration& Right)
		{
			if (ColumnName == NAME_TimecodeFormat) return Left.TimecodeFormat == Right.TimecodeFormat;
			return FMediaIOPermutationsSelectorBuilder::IdenticalProperty(ColumnName, Left.MediaConfiguration, Right.MediaConfiguration);
		}

		static bool Less(FName ColumnName, const FMediaIOVideoTimecodeConfiguration& Left, const FMediaIOVideoTimecodeConfiguration& Right)
		{
			if (ColumnName == NAME_TimecodeFormat) return (int32)Left.TimecodeFormat < (int32)Right.TimecodeFormat;
			return FMediaIOPermutationsSelectorBuilder::Less(ColumnName, Left.MediaConfiguration, Right.MediaConfiguration);
		}

		static FText GetLabel(FName ColumnName, const FMediaIOVideoTimecodeConfiguration& Item)
		{
			if (ColumnName == NAME_TimecodeFormat)
			{
				switch(Item.TimecodeFormat)
				{
				case EMediaIOAutoDetectableTimecodeFormat::LTC:
					return LOCTEXT("LtcLabel", "LTC");
				case EMediaIOAutoDetectableTimecodeFormat::VITC:
					return LOCTEXT("VITCLabel", "VITC");
				}
				return LOCTEXT("Invalid", "<Invalid>");
			}
			return FMediaIOPermutationsSelectorBuilder::GetLabel(ColumnName, Item.MediaConfiguration);
		}

		static FText GetTooltip(FName ColumnName, const FMediaIOVideoTimecodeConfiguration& Item)
		{
			if (ColumnName == NAME_TimecodeFormat) return LOCTEXT("ReferenceFrameRateTooltip", "Timecode format to read from a video signal.");
			return FMediaIOPermutationsSelectorBuilder::GetTooltip(ColumnName, Item.MediaConfiguration);
		}
	};
}

TAttribute<FText> FMediaIOVideoTimecodeConfigurationCustomization::GetContentText()
{
	FMediaIOVideoTimecodeConfiguration* Value = GetPropertyValueFromPropertyHandle<FMediaIOVideoTimecodeConfiguration>();
	return MakeAttributeLambda([this, Value]
	{
		const bool bIsAutoDetected = IsAutoDetected();
		return Value->ToText(bIsAutoDetected);
	});
}

TSharedRef<SWidget> FMediaIOVideoTimecodeConfigurationCustomization::HandleSourceComboButtonMenuContent()
{
	PermutationSelector.Reset();

	SelectedConfiguration = *GetPropertyValueFromPropertyHandle<FMediaIOVideoTimecodeConfiguration>();
	const bool bHasSavedConfiguration = SelectedConfiguration.IsValid();
	if (!SelectedConfiguration.IsValid())
	{
		TArray<FMediaIOVideoTimecodeConfiguration> MediaConfigurations;

		if (IMediaIOCoreDeviceProvider* DeviceProvider = IMediaIOCoreModule::Get().GetDeviceProvider(DeviceProviderName))
		{
			SelectedConfiguration = DeviceProvider->GetDefaultTimecodeConfiguration();
		}
	}

	bAutoDetectFormat = IsAutoDetected();

	IMediaIOCoreDeviceProvider* DeviceProvider = IMediaIOCoreModule::Get().GetDeviceProvider(DeviceProviderName);
	if (!DeviceProvider)
	{
		return SNew(STextBlock)
			.Text(LOCTEXT("NoConfigurationFound", "No configuration found"));
	}
	TArray<FMediaIOVideoTimecodeConfiguration> MediaConfigurations = DeviceProvider->GetTimecodeConfigurations();

	// The listed configurations have a fixed format, so the saved one is looked up with one. Apply saves Auto again if the
	// Auto box is checked.
	if (SelectedConfiguration.TimecodeFormat == EMediaIOAutoDetectableTimecodeFormat::Auto)
	{
		SelectedConfiguration.TimecodeFormat = EMediaIOAutoDetectableTimecodeFormat::LTC;
	}

	// The selector finds the saved configuration by device identifier, which some providers do not keep stable. A saved
	// device that isn't listed, such as one that is offline, gets an entry of its own, so it stays selected until another
	// is chosen. The selector tells devices apart by identifier, so the entry has one that no listed device has.
	TArray<FMediaIODevice> ListedDevices;
	Algo::Transform(MediaConfigurations, ListedDevices, [](const FMediaIOVideoTimecodeConfiguration& InConfiguration) { return InConfiguration.MediaConfiguration.MediaConnection.Device; });
	FMediaIODevice& SelectedDevice = SelectedConfiguration.MediaConfiguration.MediaConnection.Device;
	UnlistedDevice.Reset();
	if (const FMediaIODevice* ListedDevice = DeviceProvider->FindListedDevice(SelectedDevice, ListedDevices))
	{
		SelectedDevice = *ListedDevice;
	}
	else if (bHasSavedConfiguration)
	{
		UnlistedDevice = SelectedDevice;
		UnlistedDeviceIdentifier = IMediaIOCoreDeviceProvider::GetUnusedDeviceIdentifier(ListedDevices);
		SelectedDevice.DeviceIdentifier = UnlistedDeviceIdentifier;
		MediaConfigurations.Add(SelectedConfiguration);
	}

	if (MediaConfigurations.Num() == 0)
	{
		return SNew(STextBlock)
			.Text(LOCTEXT("NoConfigurationFound", "No configuration found"));
	}

	// A listed device that isn't listed with the saved settings, such as a mode it no longer has, selects one of its
	// listings: on the same connection (port, link) if there is one, and with the saved timecode format if there is one.
	if (!MediaConfigurations.Contains(SelectedConfiguration))
	{
		const FMediaIOVideoTimecodeConfiguration SavedConfiguration = SelectedConfiguration;
		auto FindListedConfiguration = [&MediaConfigurations, &SavedConfiguration](bool bSameConnection, bool bSameFormat)
		{
			return MediaConfigurations.FindByPredicate([&SavedConfiguration, bSameConnection, bSameFormat](const FMediaIOVideoTimecodeConfiguration& InConfiguration)
			{
				const FMediaIOConnection& Connection = InConfiguration.MediaConfiguration.MediaConnection;
				const FMediaIOConnection& SavedConnection = SavedConfiguration.MediaConfiguration.MediaConnection;
				return (bSameConnection ? Connection == SavedConnection : Connection.Device == SavedConnection.Device)
					&& (!bSameFormat || InConfiguration.TimecodeFormat == SavedConfiguration.TimecodeFormat);
			});
		};

		const FMediaIOVideoTimecodeConfiguration* ListedConfiguration = FindListedConfiguration(true, true);
		if (!ListedConfiguration)
		{
			ListedConfiguration = FindListedConfiguration(true, false);
		}
		if (!ListedConfiguration)
		{
			ListedConfiguration = FindListedConfiguration(false, true);
		}
		if (!ListedConfiguration)
		{
			ListedConfiguration = FindListedConfiguration(false, false);
		}
		if (ListedConfiguration)
		{
			SelectedConfiguration = *ListedConfiguration;
		}
	}

	auto QuadTypeVisible = [](FName ColumnName, const TArray<FMediaIOVideoTimecodeConfiguration>& UniquePermutationsForThisColumn)
	{
		if (UniquePermutationsForThisColumn.Num() > 0)
		{
			return UniquePermutationsForThisColumn[0].MediaConfiguration.MediaConnection.TransportType == EMediaIOTransportType::QuadLink;
		}
		return false;
	};

	TSharedRef<SWidget> AutoCheckbox = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.Padding(4.f)
		.AutoWidth()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("AutoLabel", "Auto"))
		]
	+ SHorizontalBox::Slot()
		.Padding(4.f)
		.AutoWidth()
		[
			SNew(SCheckBox)
			.ToolTipText(LOCTEXT("AutoTooltip", "Automatically detect the video format of the timecode signal coming through this input. When disabled, the format will be enforced and the source will error out if the format differs from the expected one."))
			.IsChecked(this, &FMediaIOVideoTimecodeConfigurationCustomization::GetAutoCheckboxState)
			.OnCheckStateChanged(this, &FMediaIOVideoTimecodeConfigurationCustomization::SetAutoCheckboxState)
		];

	auto GetExtensions = [AutoCheckbox](TArray<TSharedRef<SWidget>>& OutWidgets)
	{
		OutWidgets.Add(AutoCheckbox);
	};

	using TSelection = SMediaPermutationsSelector<FMediaIOVideoTimecodeConfiguration, MediaIOVideoTimecodeConfigurationCustomization::FMediaTimecodePermutationsSelectorBuilder>;
	TSelection::FArguments Arguments;
	Arguments
		.PermutationsSource(MoveTemp(MediaConfigurations))
		.SelectedPermutation(SelectedConfiguration)
		.OnGetExtensions_Lambda(GetExtensions)
		.OnGetItemTooltip_Lambda([ProviderName = DeviceProviderName, bHasUnlistedDevice = UnlistedDevice.IsSet(), UnlistedIdentifier = UnlistedDeviceIdentifier](FName InColumnName, const FMediaIOVideoTimecodeConfiguration& InItem)
		{
			if (InColumnName != FMediaIOPermutationsSelectorBuilder::NAME_DeviceIdentifier)
			{
				return FText::GetEmpty();
			}
			const FMediaIODevice& Device = InItem.MediaConfiguration.MediaConnection.Device;
			if (bHasUnlistedDevice && Device.DeviceIdentifier == UnlistedIdentifier)
			{
				return FText::Format(LOCTEXT("UnlistedDeviceTooltip", "{0} isn't available now. It stays selected until you choose another device."), FText::FromName(Device.DeviceName));
			}
			// Looked up again, since the provider can go away while the menu is open.
			const IMediaIOCoreDeviceProvider* Provider = IMediaIOCoreModule::Get().GetDeviceProvider(ProviderName);
			return Provider ? Provider->GetDeviceTooltip(Device) : FText::GetEmpty();
		})
		.IsItemDimmed_Lambda([bHasUnlistedDevice = UnlistedDevice.IsSet(), UnlistedIdentifier = UnlistedDeviceIdentifier](FName InColumnName, const FMediaIOVideoTimecodeConfiguration& InItem)
		{
			return bHasUnlistedDevice && InColumnName == FMediaIOPermutationsSelectorBuilder::NAME_DeviceIdentifier && InItem.MediaConfiguration.MediaConnection.Device.DeviceIdentifier == UnlistedIdentifier;
		})
		.OnSelectionChanged(this, &FMediaIOVideoTimecodeConfigurationCustomization::OnSelectionChanged)
		.OnButtonClicked(this, &FMediaIOVideoTimecodeConfigurationCustomization::OnButtonClicked)
		+ TSelection::Column(FMediaIOPermutationsSelectorBuilder::NAME_DeviceIdentifier)
		.Label(LOCTEXT("DeviceLabel", "Device"))
		+ TSelection::Column(FMediaIOPermutationsSelectorBuilder::NAME_TransportType)
		.Label(LOCTEXT("SourceTypeLabel", "Source"))
		+ TSelection::Column(FMediaIOPermutationsSelectorBuilder::NAME_QuadType)
		.Label(LOCTEXT("QuadTypeLabel", "Quad"))
		.IsColumnVisible_Lambda(QuadTypeVisible)
		+ TSelection::Column(FMediaIOPermutationsSelectorBuilder::NAME_Resolution)
		.Label(LOCTEXT("ResolutionLabel", "Resolution"))
		.IsColumnVisible_Raw(this, &FMediaIOVideoTimecodeConfigurationCustomization::ShowAdvancedColumns)
		+ TSelection::Column(FMediaIOPermutationsSelectorBuilder::NAME_Standard)
		.Label(LOCTEXT("StandardLabel", "Standard"))
		.IsColumnVisible_Raw(this, &FMediaIOVideoTimecodeConfigurationCustomization::ShowAdvancedColumns)
		+ TSelection::Column(FMediaIOPermutationsSelectorBuilder::NAME_FrameRate)
		.Label(LOCTEXT("FrameRateLabel", "Frame Rate"))
		.IsColumnVisible_Raw(this, &FMediaIOVideoTimecodeConfigurationCustomization::ShowAdvancedColumns)
		+ TSelection::Column(MediaIOVideoTimecodeConfigurationCustomization::NAME_TimecodeFormat)
		.Label(LOCTEXT("TimecodeFormatLabel", "Format"))
		.IsColumnVisible_Raw(this, &FMediaIOVideoTimecodeConfigurationCustomization::ShowAdvancedColumns);

	TSharedRef<TSelection> Selector = SNew(TSelection) = Arguments;
	PermutationSelector = Selector;
	SelectedConfiguration = Selector->GetSelectedItem();

	return Selector;
}

void FMediaIOVideoTimecodeConfigurationCustomization::OnSelectionChanged(FMediaIOVideoTimecodeConfiguration SelectedItem)
{
	// Keeps the selected format; Apply sets Auto if the Auto box is checked then.
	SelectedConfiguration = SelectedItem;
}

FReply FMediaIOVideoTimecodeConfigurationCustomization::OnButtonClicked()
{
	if (UnlistedDevice.IsSet() && SelectedConfiguration.MediaConfiguration.MediaConnection.Device.DeviceIdentifier == UnlistedDeviceIdentifier)
	{
		SelectedConfiguration.MediaConfiguration.MediaConnection.Device = UnlistedDevice.GetValue();
	}

	if (bAutoDetectFormat)
	{
		SelectedConfiguration.TimecodeFormat = EMediaIOAutoDetectableTimecodeFormat::Auto;
	}
	else if (SelectedConfiguration.TimecodeFormat == EMediaIOAutoDetectableTimecodeFormat::Auto)
	{
		SelectedConfiguration.TimecodeFormat = EMediaIOAutoDetectableTimecodeFormat::LTC;
	}

	AssignValue(SelectedConfiguration);
	// Make sure to overwrite what was in the config since the auto value is determined by the timecode provider and not the generated configs.
	SetIsAutoDetected(bAutoDetectFormat);

	TSharedPtr<SWidget> SharedPermutationSelector = PermutationSelector.Pin();
	if (SharedPermutationSelector.IsValid())
	{
		TSharedRef<SWindow> ParentContextMenuWindow = FSlateApplication::Get().FindWidgetWindow(SharedPermutationSelector.ToSharedRef()).ToSharedRef();
		FSlateApplication::Get().RequestDestroyWindow(ParentContextMenuWindow);
	}

	return FReply::Handled();
}

ECheckBoxState FMediaIOVideoTimecodeConfigurationCustomization::GetAutoCheckboxState() const
{
	return bAutoDetectFormat ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void FMediaIOVideoTimecodeConfigurationCustomization::SetAutoCheckboxState(ECheckBoxState CheckboxState)
{
	bAutoDetectFormat = CheckboxState == ECheckBoxState::Checked;
}

bool FMediaIOVideoTimecodeConfigurationCustomization::ShowAdvancedColumns(FName ColumnName, const TArray<FMediaIOVideoTimecodeConfiguration>& UniquePermutationsForThisColumn) const
{
	return !bAutoDetectFormat;
}

bool FMediaIOVideoTimecodeConfigurationCustomization::IsAutoDetected() const
{
	bool bAutoDetectTimecode = true;

	for (UObject* CustomizedObject : GetCustomizedObjects())
	{
		if (UTimecodeProvider* Provider = Cast<UTimecodeProvider>(CustomizedObject))
		{
			if (!Provider->IsAutoDetected())
			{
				bAutoDetectTimecode = false;
				break;
			}
		}
	}

	return bAutoDetectTimecode;
}

void FMediaIOVideoTimecodeConfigurationCustomization::SetIsAutoDetected(bool Value)
{
	FScopedTransaction Transaction{ LOCTEXT("MediaIOAutoDetectTimecode", "Auto Detect Timecode") };

	for (UObject* CustomizedObject : GetCustomizedObjects())
	{
		if (UTimecodeProvider* Provider = Cast<UTimecodeProvider>(CustomizedObject))
		{
			Provider->Modify();
			Provider->SetIsAutoDetected(Value);
		}
	}
}

#undef LOCTEXT_NAMESPACE
