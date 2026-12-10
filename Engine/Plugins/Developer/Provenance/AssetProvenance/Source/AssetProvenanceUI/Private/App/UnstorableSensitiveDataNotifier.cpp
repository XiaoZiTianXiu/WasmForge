// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "App/UnstorableSensitiveDataNotifier.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "ISettingsModule.h"
#include "Modules/ModuleManager.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenanceManager.h"
#include "Provenance/Settings/EUnstorableSensitiveDataHandling.h"
#include "Provenance/Settings/ProvenanceSettings.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "UnstorableSensitiveDataNotifier"

namespace UE::AssetProvenanceUI::UnstorableSensitiveDataNotifierDetail
{
static FText MakeTitleText(AssetProvenance::EUnstorableSensitiveDataOutcome InOutcome)
{
	using AssetProvenance::EUnstorableSensitiveDataOutcome;

	static_assert(static_cast<int32>(EUnstorableSensitiveDataOutcome::Count) == 3, "EUnstorableSensitiveDataOutcome gained a value.");
	switch (InOutcome)
	{
	case EUnstorableSensitiveDataOutcome::Dropped:
		return LOCTEXT("UnstorableSensitiveData.Dropped.Title", "Sensitive provenance data dropped");
	case EUnstorableSensitiveDataOutcome::NotSigned:
		[[fallthrough]];
	case EUnstorableSensitiveDataOutcome::ServiceNotRegistered:
		return LOCTEXT("UnstorableSensitiveData.NotSigned.Title", "Sensitive provenance data not signed");
	default:
		checkNoEntry();
		return FText();
	}
}

static FText MakeDroppedBodyText(int32 InNumAssets)
{
	if (InNumAssets == 1)
	{
		return LOCTEXT("UnstorableSensitiveData.Dropped.Body.One", "This asset's provenance holds sensitive data, and no storage service is set up for it, such as AI prompts, so it was signed without sensitive data. Choose a storage service in the Provenance settings to keep it.");
	}

	return FText::Format(
		LOCTEXT("UnstorableSensitiveData.Dropped.Body.Many", "{0} assets' provenance holds sensitive data, and no storage service is set up for it, such as AI prompts,, so it was signed without sensitive data. Choose a storage service in the Provenance settings to keep it."),
		FText::AsNumber(InNumAssets)
		);
}

static FText MakeNotSignedBodyText(int32 InNumAssets)
{
	if (InNumAssets == 1)
	{
		return LOCTEXT("UnstorableSensitiveData.NotSigned.Body.One", "This asset's provenance holds sensitive data, such as AI prompts, and no storage service is set up for it. Choose a storage service in the Provenance settings, or set them to drop sensitive data.");
	}

	return FText::Format(
		LOCTEXT("UnstorableSensitiveData.NotSigned.Body.Many", "{0} assets' provenance holds sensitive data, such as AI prompts, and no storage service is set up for it. Choose a storage service in the Provenance settings, or set them to drop sensitive data."),
		FText::AsNumber(InNumAssets)
		);
}

static FText MakeServiceNotRegisteredBodyText(int32 InNumAssets)
{
	if (InNumAssets == 1)
	{
		return LOCTEXT("UnstorableSensitiveData.ServiceNotRegistered.Body.One", "This asset's provenance holds sensitive data, such as AI prompts, and the storage service chosen for it in the Provenance settings is not loaded. Enable the plugin that provides it, or choose another storage service.");
	}

	return FText::Format(
		LOCTEXT("UnstorableSensitiveData.ServiceNotRegistered.Body.Many", "{0} assets' provenance holds sensitive data, such as AI prompts, and the storage service chosen for it in the Provenance settings is not loaded. Enable the plugin that provides it, or choose another storage service."),
		FText::AsNumber(InNumAssets)
		);
}

static FText MakeBodyText(AssetProvenance::EUnstorableSensitiveDataOutcome InOutcome, int32 InNumAssets)
{
	using AssetProvenance::EUnstorableSensitiveDataOutcome;

	static_assert(static_cast<int32>(EUnstorableSensitiveDataOutcome::Count) == 3, "EUnstorableSensitiveDataOutcome gained a value.");
	switch (InOutcome)
	{
	case EUnstorableSensitiveDataOutcome::Dropped:
		return MakeDroppedBodyText(InNumAssets);
	case EUnstorableSensitiveDataOutcome::NotSigned:
		return MakeNotSignedBodyText(InNumAssets);
	case EUnstorableSensitiveDataOutcome::ServiceNotRegistered:
		return MakeServiceNotRegisteredBodyText(InNumAssets);
	default:
		checkNoEntry();
		return FText();
	}
}

static void OpenProvenanceSettings()
{
	const UProvenanceSettings* const Settings = GetDefault<UProvenanceSettings>();
	ISettingsModule& SettingsModule = FModuleManager::LoadModuleChecked<ISettingsModule>("Settings");
	SettingsModule.ShowViewer(Settings->GetContainerName(), Settings->GetCategoryName(), Settings->GetSectionName());
}

static void Dismiss(const TWeakPtr<SNotificationItem>& InNotification)
{
	if (const TSharedPtr<SNotificationItem> Notification = InNotification.Pin())
	{
		Notification->ExpireAndFadeout();
	}
}

/**
 * @return The notification, which stays until the user dismisses it, because they have to act on it. Null without Slate,
 * e.g. in a commandlet.
 */
static TSharedPtr<SNotificationItem> PostNotification(AssetProvenance::EUnstorableSensitiveDataOutcome InOutcome, int32 InNumAssets)
{
	if (!FSlateApplication::IsInitialized())
	{
		return nullptr;
	}

	// Filled in once the notification exists, so its own buttons can dismiss it.
	const TSharedRef<TWeakPtr<SNotificationItem>> Self = MakeShared<TWeakPtr<SNotificationItem>>();

	FNotificationInfo Info(MakeTitleText(InOutcome));
	Info.SubText = MakeBodyText(InOutcome, InNumAssets);
	Info.bFireAndForget = false;
	Info.bUseSuccessFailIcons = true;
	Info.ButtonDetails.Emplace(
		LOCTEXT("UnstorableSensitiveData.OpenSettings", "Open Provenance Settings"),
		LOCTEXT("UnstorableSensitiveData.OpenSettings.ToolTip", "Choose where sensitive provenance data is stored."),
		FSimpleDelegate::CreateLambda([Self]()
		{
			OpenProvenanceSettings();
			Dismiss(*Self);
		}),
		SNotificationItem::CS_Fail
		);
	Info.ButtonDetails.Emplace(
		LOCTEXT("UnstorableSensitiveData.Dismiss", "Dismiss"),
		FText(),
		FSimpleDelegate::CreateLambda([Self]() { Dismiss(*Self); }),
		SNotificationItem::CS_Fail
		);

	const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
	if (Notification)
	{
		Notification->SetCompletionState(SNotificationItem::CS_Fail);
	}

	*Self = Notification;
	return Notification;
}

/** @return Whether the project settings ask for a notification about unstorable sensitive data. */
static bool ShouldNotify()
{
	using AssetProvenance::EUnstorableSensitiveDataHandling;

	static_assert(static_cast<int32>(EUnstorableSensitiveDataHandling::Count) == 4, "EUnstorableSensitiveDataHandling gained a value.");
	switch (GetDefault<UProvenanceSettings>()->SensitiveData.UnstorableSensitiveData)
	{
	case EUnstorableSensitiveDataHandling::DropWithNotification:
		[[fallthrough]];
	case EUnstorableSensitiveDataHandling::FailWithNotification:
		return true;
	case EUnstorableSensitiveDataHandling::Drop:
		[[fallthrough]];
	case EUnstorableSensitiveDataHandling::FailAndLog:
		return false;
	default:
		checkNoEntry();
		return false;
	}
}
}

namespace UE::AssetProvenanceUI
{
FUnstorableSensitiveDataNotifier::FUnstorableSensitiveDataNotifier(AssetProvenance::IUnrealAssetProvenanceManager& InManager)
	: Manager(InManager)
{
	Manager.OnSensitiveDataUnstorable().AddRaw(this, &FUnstorableSensitiveDataNotifier::HandleSensitiveDataUnstorable);
}

FUnstorableSensitiveDataNotifier::~FUnstorableSensitiveDataNotifier()
{
	Manager.OnSensitiveDataUnstorable().RemoveAll(this);
}

void FUnstorableSensitiveDataNotifier::HandleSensitiveDataUnstorable(const AssetProvenance::FUnstorableSensitiveData& InUnstorable)
{
	using namespace UnstorableSensitiveDataNotifierDetail;

	if (!ShouldNotify())
	{
		return;
	}

	const TSharedPtr<SNotificationItem> Existing = Notification.Pin();
	if (Existing && NotifiedOutcome == InUnstorable.Outcome)
	{
		ReportedAssets.Add(InUnstorable.Asset);
		Existing->SetSubText(MakeBodyText(NotifiedOutcome, ReportedAssets.Num()));
		return;
	}

	// A notification with another outcome stays on screen: it still describes what happened to its assets.
	NotifiedOutcome = InUnstorable.Outcome;
	ReportedAssets.Reset();
	ReportedAssets.Add(InUnstorable.Asset);
	Notification = PostNotification(NotifiedOutcome, ReportedAssets.Num());
}
}

#undef LOCTEXT_NAMESPACE
