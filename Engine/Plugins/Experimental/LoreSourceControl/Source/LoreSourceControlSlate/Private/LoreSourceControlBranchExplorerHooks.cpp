// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorerHooks.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "SWebBrowser.h"
#include "Async/Async.h"
#include "Internationalization/Culture.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreBranchExplorerHooks, Log, All);

void ULoreSourceControlBranchExplorerHooks::LoreInvoke(const FString& CorrelationId, const FString& CommandName, const FString& Args)
{
	// Check to see if the invoke command can be processed immediately.
	if (FilterImmediate(CorrelationId, CommandName, Args))
	{
		return;
	}

	if (TSharedPtr<ILoreSourceControlBranchExplorerController> ActiveController = Controller)
	{
		UE_LOGF(LogLoreBranchExplorerHooks, Verbose, "Invoke: CorrelationId = %ls, CommandName = %ls, Args = %ls", *CorrelationId, *CommandName, *Args);
		ActiveController->Invoke(CorrelationId, CommandName, Args,
			FOnEvent::CreateUObject(this, &ULoreSourceControlBranchExplorerHooks::SendEvent)
		);
	}
}

bool ULoreSourceControlBranchExplorerHooks::FilterImmediate(const FString& CorrelationId, const FString& CommandName, const FString& Args)
{
	if (CommandName == TEXT("init"))
	{
		if (FInternationalization::IsAvailable())
		{
			FBranchExplorerCultureEventData EventData = {
				FInternationalization::Get().GetCurrentLanguage()->GetName(),
				FInternationalization::Get().GetCurrentLocale()->GetName()
			};
			SendEvent(CorrelationId, TEXT("editor:event"), TEXT("culture"), EventData);
		}

		if (TSharedPtr<ILoreSourceControlBranchExplorerController> ActiveController = Controller)
		{
			const TSharedRef<FLoreBranchExplorerFilter> ViewFilter = ActiveController->GetViewFilter();
			TArray<FString> FilteredUserIds;
			FilteredUserIds.Reserve(ViewFilter->ShownPersonalBranchOwners.Num());

			Algo::Transform(ViewFilter->ShownPersonalBranchOwners, FilteredUserIds,
				[](const FLoreBranchExplorerUserData& User) { return User.Id; }
			);

			FBranchExplorerFilterEventData EventData = {
				ViewFilter->bShowAllPersonalBranches,
				FilteredUserIds
			};
			SendEvent(CorrelationId, TEXT("editor:event"), TEXT("filter"), EventData);

			// Send the visible archived branches so the Branch Graph can restore them after a
			// reset and stay in sync with the Branch List.
			FBranchExplorerVisibleArchivedBranchesEventData ArchivedEventData = {
				ActiveController->GetVisibleArchivedBranchIds()
			};
			SendEvent(CorrelationId, TEXT("editor:event"), TEXT("visibleArchivedBranches"), ArchivedEventData);

			// Rewound state only changes through events, so a reloading graph needs the current
			// value to start from.
			FBranchExplorerRewoundStateChangedEventData RewoundEventData = {
				ActiveController->IsRewound()
			};
			SendEvent(CorrelationId, TEXT("editor:event"), TEXT("rewoundStateChanged"), RewoundEventData);
		}

		return true;
	}

	return false;
}

void ULoreSourceControlBranchExplorerHooks::SendEvent(const FString& CorrelationId, const FString& CommandName, const FString& Args)
{
	if (!WebBrowser.IsValid())
	{
		return;
	}

	// The last reference to the SWebBrowser widget must be released on the main thread.
	// So we can't create a shared pointer on a another (tokio) thread.

	Async(EAsyncExecution::TaskGraphMainThread,
		[Destination = WebBrowser.ToWeakPtr(), CorrelationId, CommandName, Args]()
		{
			if (TSharedPtr<SWebBrowser> PinnedDestination = Destination.Pin())
			{
				FBranchExplorerEventCommand EventCommand = {
					CorrelationId,
					CommandName,
					Args
				};

				FString EventString;
				if (ensure(FJsonObjectConverter::UStructToJsonObjectString(EventCommand, EventString, 0, 0, 0, nullptr, false)))
				{
					FString CommandString = FString::Printf(TEXT("window.ue.ucs_commands.enqueueCommand(%s);"), *EventString);
					UE_LOGF(LogLoreBranchExplorerHooks, Verbose, "Send: %ls", *CommandString);
					PinnedDestination->ExecuteJavascript(CommandString);
				}
			}
		}
	);
}
