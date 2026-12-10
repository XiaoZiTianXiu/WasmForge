// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineResultsReport.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineLog.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineResultsReport"

namespace UE::AnimGenOffline
{
	void ShowResultsReport(const FAnimGenOfflineResultsReport& Report)
	{
		const bool bShowLogLink = Report.NumFailed > 0;

		FText Body = FText::Format(LOCTEXT("ResultsTotalMessage", "Total: {0}"), Report.NumTotal);
		if (!Report.DetailLine.IsEmpty())
		{
			Body = FText::Format(LOCTEXT("ResultsLineFmt", "{0}\n{1}"), Report.DetailLine, Body);
		}
		if (Report.NumSucceeded > 0)
		{
			Body = FText::Format(LOCTEXT("ResultsLineFmt", "{0}\n{1}"), Body,
				FText::Format(LOCTEXT("ResultsSuccessMessage", "Success: {0}"), Report.NumSucceeded));
		}
		if (bShowLogLink)
		{
			Body = FText::Format(LOCTEXT("ResultsLineFmt", "{0}\n{1}"), Body,
				FText::Format(LOCTEXT("ResultsFailedMessage", "Failed: {0}"), Report.NumFailed));
			Body = FText::Format(LOCTEXT("ResultsBlockFmt", "{0}\n\n{1}"), Body, Report.SeeLogText);
		}

		const FText Message = FText::Format(LOCTEXT("ResultsBlockFmt", "{0}\n\n{1}"), Report.Header, Body);

		// Both sinks matter: the output log for diagnostics, and the plugin message log because the
		// Show Log hyperlink below opens that listing.
		const FString PlainMessage = Message.ToString();
		UE_LOGFMT(LogAnimGenOffline, Display, "{ResultsReport}", PlainMessage);
		AnimGenOfflineLog(ELogVerbosity::Display, PlainMessage);

		SNotificationItem::ECompletionState CompletionState;
		if (Report.NumFailed == 0)
		{
			CompletionState = SNotificationItem::CS_Success;
		}
		else
		{
			CompletionState = Report.NumSucceeded == 0
				? SNotificationItem::CS_Fail
				: SNotificationItem::CS_None;
		}

		const FSimpleDelegate ShowLogDelegate = bShowLogLink
			? FSimpleDelegate::CreateLambda([]()
				{
					FMessageLog("AnimGenOffline").Open();
				})
			: FSimpleDelegate();
		const FText LogLinkTitle = bShowLogLink
			? LOCTEXT("ResultsShowLogText", "Show Log")
			: FText();

		FAnimGenOfflineEditorHelpers::ShowNotification(Message, FText(), CompletionState,
			Report.NotificationDuration, ShowLogDelegate, LogLinkTitle, Report.bShowDismissButton);
	}
}

#undef LOCTEXT_NAMESPACE
