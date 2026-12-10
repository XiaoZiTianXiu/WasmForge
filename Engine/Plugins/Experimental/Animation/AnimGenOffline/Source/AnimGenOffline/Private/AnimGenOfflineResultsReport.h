// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"

namespace UE::AnimGenOffline
{
	/**
	 * Inputs for the shared "Total / Success / Failed" results report that batch generation and batch
	 * import both show. The counts drive the message body, the log line, and the notification state.
	 */
	struct FAnimGenOfflineResultsReport
	{
		/** First line of the report, for example "Import results:". A blank line follows it. */
		FText Header;

		/** Optional line placed above the counts, for example the elapsed time of a batch. */
		FText DetailLine;

		/** Appended when something failed, pointing the user at the per-failure details. */
		FText SeeLogText;

		int32 NumTotal = 0;
		int32 NumSucceeded = 0;
		int32 NumFailed = 0;

		/** Seconds the notification stays up. Zero keeps it until the user dismisses it. */
		float NotificationDuration = 8.0f;

		/** Add a dismiss button. Required whenever the notification never expires on its own. */
		bool bShowDismissButton = false;
	};

	/**
	 * Compose the report, write it to the output log and the plugin message log, and show it as a
	 * notification. A report with failures also gets a Show Log hyperlink onto the message log.
	 */
	void ShowResultsReport(const FAnimGenOfflineResultsReport& Report);
}
