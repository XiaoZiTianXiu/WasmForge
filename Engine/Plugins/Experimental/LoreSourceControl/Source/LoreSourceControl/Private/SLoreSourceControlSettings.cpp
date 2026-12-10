// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlSettings.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlCVars.h"
#include "Modules/ModuleManager.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "EngineAnalytics.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlSettings"

void SLoreSourceControlSettings::Construct(const FArguments& InArgs)
{
	FSlateFontInfo Font = FAppStyle::GetFontStyle(TEXT("SourceControl.LoginWindow.Font"));

	ChildSlot
	[
		SNew(SHorizontalBox)
		+SHorizontalBox::Slot()
		.FillWidth(2.0f)
		.Padding(FMargin(0.0f, 0.0f, 16.0f, 0.0f))
		[
			SNew(SVerticalBox)
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Visibility(this, &SLoreSourceControlSettings::GetAutoCheckOutVisibility)
				.Text(LOCTEXT("AutoCheckout", "Auto check out on edit"))
				.ToolTipText(GetAutoCheckOutDescription())
				.Font(Font)
			]
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AutoUndo", "Auto undo on failed check out"))
				.ToolTipText(GetAutoUndoDescription())
				.Font(Font)
			]
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AutoBackup", "Auto backup on save"))
				.ToolTipText(GetAutoBackupDescription())
				.Font(Font)
			]
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AutoBackupOnExternalSave", "Auto backup on external save"))
				.ToolTipText(GetAutoBackupOnExternalSaveDescription())
				.Font(Font)
			]
		#if !UE_BUILD_SHIPPING
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("BackendServerOverride", "Environment variable backend override"))
				.ToolTipText(GetBackendServerOverrideDescription())
				.Font(Font)
			]
		#endif
		]
		+SHorizontalBox::Slot()
		.FillWidth(3.0f)
		[
			SNew(SVerticalBox)
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			[
				SNew(SCheckBox)
				.Visibility(this, &SLoreSourceControlSettings::GetAutoCheckOutVisibility)
				.IsEnabled(this, &SLoreSourceControlSettings::IsAutoCheckOutTogglable)
				.IsChecked(this, &SLoreSourceControlSettings::IsAutoCheckOutChecked)
				.OnCheckStateChanged(this, &SLoreSourceControlSettings::OnAutoCheckOutChanged)
				.ToolTipText_Raw(this, &SLoreSourceControlSettings::GetAutoCheckOutCheckBoxToolTipText)
			]
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			[
				SNew(SCheckBox)
				.IsEnabled(this, &SLoreSourceControlSettings::IsAutoUndoTogglable)
				.IsChecked(this, &SLoreSourceControlSettings::IsAutoUndoChecked)
				.OnCheckStateChanged(this, &SLoreSourceControlSettings::OnAutoUndoChanged)
				.ToolTipText_Raw(this, &SLoreSourceControlSettings::GetAutoUndoCheckBoxToolTipText)
			]
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			[
				SNew(SCheckBox)
				.IsEnabled(this, &SLoreSourceControlSettings::IsAutoBackupTogglable)
				.IsChecked(this, &SLoreSourceControlSettings::IsAutoBackupChecked)
				.OnCheckStateChanged(this, &SLoreSourceControlSettings::OnAutoBackupChanged)
				.ToolTipText_Raw(this, &SLoreSourceControlSettings::GetAutoBackupCheckBoxToolTipText)
			]
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			[
				SNew(SCheckBox)
				.IsEnabled(this, &SLoreSourceControlSettings::IsAutoBackupOnExternalSaveTogglable)
				.IsChecked(this, &SLoreSourceControlSettings::IsAutoBackupOnExternalSaveChecked)
				.OnCheckStateChanged(this, &SLoreSourceControlSettings::OnAutoBackupOnExternalSaveChanged)
				.ToolTipText_Raw(this, &SLoreSourceControlSettings::GetAutoBackupOnExternalSaveCheckBoxToolTipText)
			]
		#if !UE_BUILD_SHIPPING
			+SVerticalBox::Slot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Fill)
			[
				SNew(SEditableTextBox)
				.Text(FText::FromString(FLoreSourceControlModule::Get().GetBackendServerOverride()))
				.IsReadOnly(true)
				.ToolTipText(GetBackendServerOverrideDescription())
				.Font(Font)
			]
		#endif
		]
	];
}

EVisibility SLoreSourceControlSettings::GetAutoCheckOutVisibility() const
{
	// Without a listener (eg, Valkyrie) that keeps its own auto check-out override, the editor's own setting in the Editor Preferences applies instead.
	return FLoreSourceControlModule::Get().OnConfigurationSettingChanged().IsBound() ? EVisibility::Visible : EVisibility::Collapsed;
}

bool SLoreSourceControlSettings::IsAutoCheckOutTogglable() const
{
	return !IsRewound();
}

ECheckBoxState SLoreSourceControlSettings::IsAutoCheckOutChecked() const
{
	const UEditorLoadingSavingSettings* LoadingSavingSettings = GetDefault<UEditorLoadingSavingSettings>();
	const bool bAutoCheckoutEnabled = LoadingSavingSettings->GetAutomaticallyCheckoutOnAssetModification();

	return (bAutoCheckoutEnabled) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SLoreSourceControlSettings::OnAutoCheckOutChanged(ECheckBoxState InValue)
{
	// Valkyrie saves the overridden auto-checkout state itself through the setting changed event, as we can't add a
	// dependency on the ValkyrieEditor module. Without a listener, this setting is hidden.
	const bool bAutoCheckoutEnabled = InValue == ECheckBoxState::Checked;
	OnAutoCheckOutChanged(bAutoCheckoutEnabled);

	// If the user disables auto-checkout in the Lore preferences, automatically disable auto-undo
	// Otherwise, the value in the Valkyrie Editor Settings will still show up as checked.
	const bool bAutoUndoEnabled = FLoreSourceControlModule::Get().GetAutoUndoOnFailedCheckout();
	if (!bAutoCheckoutEnabled && bAutoUndoEnabled)
	{
		OnAutoUndoChanged(/*bEnabled=*/false);
	}

	// If the user enables auto-checkout in the Lore preferences, automatically enable auto-undo
	// The user can then disable it explicitly if desired.
	if (bAutoCheckoutEnabled && !bAutoUndoEnabled)
	{
		OnAutoUndoChanged(/*bEnabled=*/true);
	}
}

FText SLoreSourceControlSettings::GetAutoCheckOutCheckBoxToolTipText() const
{
	return IsRewound() ? LOCTEXT("AutoCheckOutDisabled_ToolTip", "This setting does not apply and cannot be changed while in a rewound state.") : GetAutoCheckOutDescription();
}

FText SLoreSourceControlSettings::GetAutoCheckOutDescription()
{
	return LOCTEXT("AutoCheckOut_Tooltip", "Automatically check out files on edit.");
}

void SLoreSourceControlSettings::OnAutoCheckOutChanged(bool bEnabled)
{
	FLoreSourceControlModule::Get().SaveSetting(FName(TEXT("bAutomaticallyCheckoutOnAssetModificationValkyrieOverride")), bEnabled);

	if (UEditorLoadingSavingSettings* EditorLoadingSavingSettings = GetMutableDefault<UEditorLoadingSavingSettings>())
	{
		EditorLoadingSavingSettings->SetAutomaticallyCheckoutOnAssetModificationOverride(bEnabled);
	}

	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.SourceControl.Settings"),
			TEXT("AutoCheckOut"),
			bEnabled ? TEXT("True") : TEXT("False")
		);
	}
}

bool SLoreSourceControlSettings::IsAutoUndoTogglable() const
{
	return !IsRewound() && (IsAutoCheckOutChecked() == ECheckBoxState::Checked);
}

ECheckBoxState SLoreSourceControlSettings::IsAutoUndoChecked() const
{
	const UEditorLoadingSavingSettings* LoadingSavingSettings = GetDefault<UEditorLoadingSavingSettings>();
	const bool bAutoCheckoutEnabled = LoadingSavingSettings->GetAutomaticallyCheckoutOnAssetModification();
	const bool bAutoUndoEnabled = FLoreSourceControlModule::Get().GetAutoUndoOnFailedCheckout();

	return (bAutoCheckoutEnabled && bAutoUndoEnabled) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SLoreSourceControlSettings::OnAutoUndoChanged(ECheckBoxState InValue)
{
	// We should only be able to toggle this if auto checkout is enabled.

	// Valkyrie saves the AutoUndo value itself through the setting changed event, as we can't add a dependency on the
	// ValkyrieEditor module. Without a listener, the value is saved to the per project user settings.
	const bool bAutoUndoEnabled = InValue == ECheckBoxState::Checked;
	OnAutoUndoChanged(bAutoUndoEnabled);
}

void SLoreSourceControlSettings::OnAutoUndoChanged(bool bEnabled)
{
	FLoreSourceControlModule::Get().SetAutoUndoOnFailedCheckout(bEnabled);
	FLoreSourceControlModule::Get().SaveSetting(FName(TEXT("bAutoUndoOnFailedCheckout")), bEnabled);

	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.SourceControl.Settings"),
			TEXT("AutoUndo"),
			bEnabled ? TEXT("True") : TEXT("False")
		);
	}
}

FText SLoreSourceControlSettings::GetAutoUndoCheckBoxToolTipText() const
{
	if (IsRewound())
	{
		return LOCTEXT("AutoUndoDisabled_ToolTip", "This setting does not apply and cannot be changed while in a rewound state.");
	}

	if (IsAutoCheckOutChecked() != ECheckBoxState::Checked)
	{
		// Without a listener (eg, Valkyrie), the auto check-out setting is hidden from this panel and lives in the Editor Preferences.
		return FLoreSourceControlModule::Get().OnConfigurationSettingChanged().IsBound()
			? LOCTEXT("AutoUndoRequiresAutoCheckOut_ToolTip", "Requires 'Auto check out on edit' to be enabled.")
			: LOCTEXT("AutoUndoRequiresEditorAutoCheckOut_ToolTip", "Requires 'Automatically Checkout on Asset Modification' to be enabled in Editor Preferences > Source Control.");
	}

	return GetAutoUndoDescription();
}

FText SLoreSourceControlSettings::GetAutoUndoDescription()
{
	return LOCTEXT("AutoUndo_Tooltip", "Automatically undo operations on assets that cannot be checked out.");
}

bool SLoreSourceControlSettings::IsAutoBackupTogglable() const
{
	return true;
}

ECheckBoxState SLoreSourceControlSettings::IsAutoBackupChecked() const
{
	const bool bAutoBackupEnabled = FLoreSourceControlModule::Get().GetAutoBackupOnSave();

	return bAutoBackupEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SLoreSourceControlSettings::OnAutoBackupChanged(ECheckBoxState InValue)
{
	const bool bAutoBackupEnabled = InValue == ECheckBoxState::Checked;
	OnAutoBackupChanged(bAutoBackupEnabled);
}

void SLoreSourceControlSettings::OnAutoBackupChanged(bool bEnabled)
{
	FLoreSourceControlModule::Get().SetAutoBackupOnSave(bEnabled);
	FLoreSourceControlModule::Get().SaveSetting(FName(TEXT("bAutoBackupOnSave")), bEnabled);

	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.SourceControl.Settings"),
			TEXT("AutoBackup"),
			bEnabled ? TEXT("True") : TEXT("False")
		);
	}
}

FText SLoreSourceControlSettings::GetAutoBackupCheckBoxToolTipText() const
{
	return GetAutoBackupDescription();
}

FText SLoreSourceControlSettings::GetAutoBackupDescription()
{
	return LOCTEXT("AutoBackup_Tooltip", "Automatically backup changes with each save. When disabled, backups will only made on certain source control interactions.");
}

bool SLoreSourceControlSettings::IsAutoBackupOnExternalSaveTogglable() const
{
	return IsAutoBackupChecked() == ECheckBoxState::Checked;
}

ECheckBoxState SLoreSourceControlSettings::IsAutoBackupOnExternalSaveChecked() const
{
	const bool bAutoBackupOnExternalSaveEnabled = FLoreSourceControlModule::Get().GetAutoBackupOnExternalSave();

	return bAutoBackupOnExternalSaveEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SLoreSourceControlSettings::OnAutoBackupOnExternalSaveChanged(ECheckBoxState InValue)
{
	const bool bAutoBackupOnExternalSaveEnabled = InValue == ECheckBoxState::Checked;
	OnAutoBackupOnExternalSaveChanged(bAutoBackupOnExternalSaveEnabled);
}

void SLoreSourceControlSettings::OnAutoBackupOnExternalSaveChanged(bool bEnabled)
{
	FLoreSourceControlModule::Get().SetAutoBackupOnExternalSave(bEnabled);
	FLoreSourceControlModule::Get().SaveSetting(FName(TEXT("bAutoBackupOnExternalSave")), bEnabled);

	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.SourceControl.Settings"),
			TEXT("AutoBackupOnExternalSave"),
			bEnabled ? TEXT("True") : TEXT("False")
		);
	}
}

FText SLoreSourceControlSettings::GetAutoBackupOnExternalSaveCheckBoxToolTipText() const
{
	return IsAutoBackupOnExternalSaveTogglable()
		? GetAutoBackupOnExternalSaveDescription()
		: LOCTEXT("AutoBackupOnExternalSaveDisabled_ToolTip", "This setting requires automatic backups to be enabled.");
}

FText SLoreSourceControlSettings::GetAutoBackupOnExternalSaveDescription()
{
	return LOCTEXT("AutoBackupOnExternalSave_Tooltip", "Automatically backup changes when a file is edited outside the editor, such as Verse or localization files. When disabled, those changes are backed up with the next editor save.");
}

#if !UE_BUILD_SHIPPING
FText SLoreSourceControlSettings::GetBackendServerOverrideDescription()
{
	return LOCTEXT("BackendServerOverride_Tooltip", "Set the LORE_UE_SERVER environment variable before launching the editor to direct it to a custom Lore server.");
}
#endif

bool SLoreSourceControlSettings::IsRewound() const
{
	return FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound();
}

#undef LOCTEXT_NAMESPACE
