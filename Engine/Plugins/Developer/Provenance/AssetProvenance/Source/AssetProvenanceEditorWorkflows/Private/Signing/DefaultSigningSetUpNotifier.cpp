// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Signing/DefaultSigningSetUpNotifier.h"

#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IAssetProvenanceModule.h"
#include "Misc/AssertionMacros.h"
#include "Provenance/Signing/DefaultSigningSetUpEvent.h"
#include "Provenance/Signing/ISigningSetupWorkflow.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "DefaultSigningSetUpNotifier"

namespace UE::AssetProvenanceEditorWorkflows::DefaultSigningSetUpNotifierDetail
{
static void Dismiss(const TWeakPtr<SNotificationItem>& InNotification)
{
	if (const TSharedPtr<SNotificationItem> Notification = InNotification.Pin())
	{
		Notification->ExpireAndFadeout();
	}
}

/** Stays until the user dismisses it. Not posted while automation tests run. */
static void PostNotification(const FText& InTitle, const FText& InBody, SNotificationItem::ECompletionState InCompletionState)
{
	if (!FSlateApplication::IsInitialized() || GIsAutomationTesting)
	{
		return;
	}

	// Filled in once the notification exists, so its own button can dismiss it.
	const TSharedRef<TWeakPtr<SNotificationItem>> Self = MakeShared<TWeakPtr<SNotificationItem>>();

	FNotificationInfo Info(InTitle);
	Info.SubText = InBody;
	Info.bFireAndForget = false;
	Info.bUseSuccessFailIcons = true;
	Info.ButtonDetails.Emplace(
		LOCTEXT("Dismiss", "Dismiss"),
		FText(),
		FSimpleDelegate::CreateLambda([Self]() { Dismiss(*Self); }),
		InCompletionState
		);

	const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
	if (Notification)
	{
		Notification->SetCompletionState(InCompletionState);
	}
	*Self = Notification;
}

static void PostSetUpNotification()
{
	PostNotification(
		LOCTEXT("SetUp.Title", "Signing set up"),
		LOCTEXT("SetUp.Body", "Provenance signed with the auto-generated certificate is only trusted on this machine. To use your own certificate, change the Provenance signing settings"),
		SNotificationItem::CS_Success
		);
}

static void PostFailedNotification()
{
	PostNotification(
		LOCTEXT("Failed.Title", "Signing could not be set up"),
		LOCTEXT("Failed.Body", "Content provenance cannot be signed. See the log for details."),
		SNotificationItem::CS_Fail
		);
}
}

namespace UE::AssetProvenanceEditorWorkflows
{
FDefaultSigningSetUpNotifier::FDefaultSigningSetUpNotifier()
{
	AssetProvenance::ISigningSetupWorkflow& Workflow = AssetProvenance::IAssetProvenanceModule::Get().GetSigningSetupWorkflow();
	Workflow.OnDefaultSigningSetUp().AddRaw(this, &FDefaultSigningSetUpNotifier::HandleDefaultSigningSetUp);
}

FDefaultSigningSetUpNotifier::~FDefaultSigningSetUpNotifier()
{
	if (AssetProvenance::IAssetProvenanceModule* const Module = AssetProvenance::IAssetProvenanceModule::GetPtr())
	{
		Module->GetSigningSetupWorkflow().OnDefaultSigningSetUp().RemoveAll(this);
	}
}

void FDefaultSigningSetUpNotifier::HandleDefaultSigningSetUp(const AssetProvenance::FDefaultSigningSetUpEvent& InEvent)
{
	using namespace DefaultSigningSetUpNotifierDetail;
	using AssetProvenance::ESetUpDefaultSigningResult;

	static_assert(static_cast<int32>(ESetUpDefaultSigningResult::Count) == 3, "ESetUpDefaultSigningResult gained a value; handle it below.");
	switch (InEvent.Result)
	{
	case ESetUpDefaultSigningResult::Success:
		PostSetUpNotification();
		break;
	case ESetUpDefaultSigningResult::Failed:
		PostFailedNotification();
		break;
	case ESetUpDefaultSigningResult::AlreadySetUp:
		break;
	default:
		checkNoEntry();
		break;
	}
}
}

#undef LOCTEXT_NAMESPACE
