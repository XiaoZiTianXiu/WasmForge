// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeSettingsCustomization.h"

#include "Install/UnrealCanvasInstallState.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasSettingsVisibility.h"
#include "UnrealCanvasTargetDropdown.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "PropertyHandle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "UnrealCanvasVersionDropdown.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBridgeSettingsCustomization"

TSharedRef<IDetailCustomization> FUnrealCanvasBridgeSettingsCustomization::MakeInstance()
{
	return MakeShared<FUnrealCanvasBridgeSettingsCustomization>();
}

FUnrealCanvasBridgeSettingsCustomization::FUnrealCanvasBridgeSettingsCustomization() = default;

FUnrealCanvasBridgeSettingsCustomization::~FUnrealCanvasBridgeSettingsCustomization()
{
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (Module && OnRemoteVersionsChangedHandle.IsValid())
	{
		Module->OnRemoteVersionsChanged().Remove(OnRemoteVersionsChangedHandle);
	}
}

void FUnrealCanvasBridgeSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] FUnrealCanvasBridgeSettingsCustomization::CustomizeDetails firing.");

	PinHandle  = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, SelectedVersionFolder));
	ModeHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, VersionSelectionMode));

	DetailBuilder.HideProperty(PinHandle);

	// UUnrealCanvasBridgeSettings::PostEditChangeProperty rescans before this delegate
	// fires, so the rebuild picks up the newly included or excluded preview builds.
	ShowPreviewHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bShowPreviewBuilds));
	ShowPreviewHandle->SetOnPropertyValueChanged(
		FSimpleDelegate::CreateSP(this, &FUnrealCanvasBridgeSettingsCustomization::RebuildVersionOptions));

	if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge"))
	{
		FUnrealCanvasVersionDropdown::BuildOptions(Module->VersionManager.GetVersions(), VersionOptions, Module->VersionManager.GetRemoteVersions());
		if (!OnRemoteVersionsChangedHandle.IsValid())
		{
			OnRemoteVersionsChangedHandle = Module->OnRemoteVersionsChanged().AddSP(
				this, &FUnrealCanvasBridgeSettingsCustomization::RebuildVersionOptions);
		}
	}

	// Decided when the page opens, so a group never drops out from under an edit.
	const UE::UnrealCanvasBridge::FUnrealCanvasSettingsVisibility Visibility = UE::UnrealCanvasBridge::DecideSettingsVisibility(
		UE::UnrealCanvasBridge::ListsAllBuildSettings(),
		*GetDefault<UUnrealCanvasBridgeSettings>());

	if (Visibility.bVersionSelection)
	{
		AddVersionSelectionRows(DetailBuilder);
	}
	else
	{
		DetailBuilder.HideProperty(ModeHandle);
		DetailBuilder.HideProperty(ShowPreviewHandle);
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bShowVersionToolbar));
	}

	if (!Visibility.bBuildSource)
	{
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, BuildSource));
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, ArtifactoryServerUrl));
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, BuildsSearchPaths));
	}

	if (!Visibility.bDeveloperMode)
	{
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bUseDeveloperMode));
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, DeveloperModeURL));
	}

	// Project category: per-user target override
	IDetailCategoryBuilder& ProjectCat = DetailBuilder.EditCategory(
		TEXT("Project"), FText::GetEmpty(), ECategoryPriority::Important);

	OverrideHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, ProjectTargetOverride));
	DetailBuilder.HideProperty(OverrideHandle);

	const FString UseDefaultOption = TEXT("(use project default)");
	const TSharedPtr<FString> InitiallySelectedOverride = UnrealCanvasTargetDropdown::BuildOptions(
		UseDefaultOption, GetDefault<UUnrealCanvasBridgeSettings>()->ProjectTargetOverride, OverrideOptions);

	ProjectCat.AddCustomRow(LOCTEXT("ProjectTargetOverrideRow", "Project Target Override"))
	.NameContent()
	[
		OverrideHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(300.0f)
	[
		UnrealCanvasTargetDropdown::Make(
			&OverrideOptions, InitiallySelectedOverride, OverrideHandle, UseDefaultOption,
			[]() { return GetDefault<UUnrealCanvasBridgeSettings>()->ProjectTargetOverride; },
			&OverrideCombo)
	];
}

void FUnrealCanvasBridgeSettingsCustomization::AddVersionSelectionRows(IDetailLayoutBuilder& DetailBuilder)
{
	// Mode, Pinned Version and Refresh Versions share one category so they sit together on the page.
	IDetailCategoryBuilder& VersionCat = DetailBuilder.EditCategory(
		TEXT("Version Selection"), FText::GetEmpty(), ECategoryPriority::Important);

	VersionCat.AddCustomRow(LOCTEXT("PinnedVersionRow", "Pinned Version"))
	.NameContent()
	[
		PinHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(300.0f)
	[
		// Disable in developer mode: the embedded browser then points at DeveloperModeURL
		// and no versioned local server is launched, so picking a build would either
		// silently do nothing or fight the dev URL. Matches SUnrealCanvasPanel::BuildToolbar,
		// which hides its dropdown under the same condition.
		FUnrealCanvasVersionDropdown::Make(
			&VersionOptions,
			FOnUnrealCanvasVersionPicked::CreateSP(this, &FUnrealCanvasBridgeSettingsCustomization::OnVersionPickedFromSettings),
			LOCTEXT("PinPickerLabel", "Select pinned version..."),
			GetDefault<UUnrealCanvasBridgeSettings>()->SelectedVersionFolder,
			&VersionCombo,
			TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([]()
			{
				return !GetDefault<UUnrealCanvasBridgeSettings>()->bUseDeveloperMode;
			})))
	];

	VersionCat.AddCustomRow(LOCTEXT("BuildServerRow", "Build Server"))
	.Visibility(TAttribute<EVisibility>::Create(TAttribute<EVisibility>::FGetter::CreateLambda([]()
	{
		return GetDefault<UUnrealCanvasBridgeSettings>()->UsesRemoteBuilds() ? EVisibility::Visible : EVisibility::Collapsed;
	})))
	.NameContent()
	[
		SNew(STextBlock).Text(LOCTEXT("BuildServer", "Build Server"))
	]
	.ValueContent()
	.MinDesiredWidth(300.0f)
	[
		SNew(STextBlock)
		.AutoWrapText(true)
		.Text_Lambda([]()
		{
			const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
			return Module ? Module->GetRemoteCatalog().GetStatusText() : FText::GetEmpty();
		})
	];

	VersionCat.AddCustomRow(LOCTEXT("RefreshVersionsRow", "Refresh Versions"))
	.NameContent()
	[
		SNew(STextBlock).Text(LOCTEXT("RefreshVersions", "Refresh Versions"))
	]
	.ValueContent()
	[
		SNew(SButton)
		.HAlign(HAlign_Left)
		.ToolTipText(LOCTEXT("RefreshTip",
			"Re-read the build server's list (Artifactory) or re-scan the builds folders (Local paths). In Latest mode this may also download a newer build (Artifactory), offer one (Unreal Canvas releases), or restart the server if the resolved version changes."))
		.OnClicked(this, &FUnrealCanvasBridgeSettingsCustomization::HandleRefreshVersionsClicked)
		.Text(LOCTEXT("Refresh", "Refresh"))
	];
}

void FUnrealCanvasBridgeSettingsCustomization::OnVersionPickedFromSettings(TSharedPtr<FUnrealCanvasVersionInfo> NewVersion)
{
	if (!NewVersion.IsValid() || NewVersion->bIsGroupHeader || !PinHandle.IsValid() || !ModeHandle.IsValid())
	{
		return;
	}

	if (NewVersion->bIsRemote)
	{
		// Not pinned yet: the module pins it once the download installs, so a failed
		// download leaves the user on the build they had.
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		if (Module && FUnrealCanvasVersionDropdown::ConfirmRemoteDownload(*NewVersion)
			&& !Module->InstallRemoteVersion(NewVersion->FolderName, /*bPinWhenInstalled=*/true))
		{
			FNotificationInfo Info(LOCTEXT("RemoteInstallNotStarted",
				"The download could not start: another install is running, or the build is no longer listed. Refresh and try again."));
			Info.ExpireDuration = 5.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
		return;
	}

	// Picking from the dropdown is an explicit override — switch to Pinned mode so
	// the resolution actually honors the selection (otherwise Latest would
	// keep auto-resolving and the pick would be silently ignored).
	//
	// Order matters: write the pin first, *then* flip the mode. IPropertyHandle::SetValue
	// triggers UUnrealCanvasBridgeSettings::PostEditChangeProperty synchronously, and changing
	// VersionSelectionMode there calls Module->RefreshAndResolve(), which reads the pin
	// and restarts the server if the resolved version changed. Writing the pin first
	// means RefreshAndResolve sees (Pinned, NewPin) and lands on the right target.
	//
	// No explicit RestartServer call afterward: RefreshAndResolve already restarts on
	// actual version changes, and re-picking the currently-active version should be a
	// no-op (the user just reconfirmed their selection).
	PinHandle->SetValue(NewVersion->FolderName);
	ModeHandle->SetValue(static_cast<uint8>(EUnrealCanvasVersionSelectionMode::Pinned));
}

FReply FUnrealCanvasBridgeSettingsCustomization::HandleRefreshVersionsClicked()
{
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module)
	{
		return FReply::Handled();
	}

	Module->RefreshRemoteCatalog(/*bUserInitiated=*/true);
	Module->RefreshAndResolve();
	RebuildVersionOptions();
	return FReply::Handled();
}

void FUnrealCanvasBridgeSettingsCustomization::RebuildVersionOptions()
{
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module)
	{
		return;
	}

	FUnrealCanvasVersionDropdown::BuildOptions(Module->VersionManager.GetVersions(), VersionOptions, Module->VersionManager.GetRemoteVersions());
	if (VersionCombo.IsValid())
	{
		VersionCombo->RefreshOptions();
	}
}

#undef LOCTEXT_NAMESPACE
