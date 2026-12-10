// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Export/Views/ExportProvenanceNotificationView.h"

#include "Export/ViewModels/ExportProvenanceViewModel.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "ExportProvenanceNotificationView"

namespace UE::AssetProvenanceEditorWorkflows::ExportNotificationViewDetail
{
static void ShowFailedNotification(const FText& InText)
{
	FNotificationInfo Info(InText);
	Info.SubText = LOCTEXT("SeeLog", "See the log for details.");
	Info.ExpireDuration = 8.f;

	const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
	if (Notification)
	{
		Notification->SetCompletionState(SNotificationItem::CS_Fail);
	}
}
}

namespace UE::AssetProvenanceEditorWorkflows
{
FExportProvenanceNotificationView::FExportProvenanceNotificationView(const TSharedRef<FExportProvenanceViewModel>& InViewModel)
	: ViewModel(InViewModel)
{
	ViewModel->OnRequestFailureNotification().AddRaw(this, &FExportProvenanceNotificationView::ShowFailureNotification);
	ViewModel->OnRequestNotSupportedNotification().AddRaw(this, &FExportProvenanceNotificationView::ShowNotSupportedNotification);
}

FExportProvenanceNotificationView::~FExportProvenanceNotificationView()
{
	ViewModel->OnRequestFailureNotification().RemoveAll(this);
	ViewModel->OnRequestNotSupportedNotification().RemoveAll(this);
}

void FExportProvenanceNotificationView::ShowFailureNotification(int32 InNumFiles)
{
	const FText Text = FText::Format(
		LOCTEXT("Failed", "Provenance was not exported for {0} {0}|plural(one=file,other=files)."), FText::AsNumber(InNumFiles)
		);
	ExportNotificationViewDetail::ShowFailedNotification(Text);
}

void FExportProvenanceNotificationView::ShowNotSupportedNotification(int32 InNumFiles)
{
	const FText Text = FText::Format(
		LOCTEXT("NotSupported", "Provenance is not exported yet for assets that export to several files ({0} {0}|plural(one=asset,other=assets))."),
		FText::AsNumber(InNumFiles)
		);
	ExportNotificationViewDetail::ShowFailedNotification(Text);
}
}

#undef LOCTEXT_NAMESPACE
