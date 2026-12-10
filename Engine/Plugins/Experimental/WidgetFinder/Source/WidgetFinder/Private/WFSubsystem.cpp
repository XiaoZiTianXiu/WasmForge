// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFSubsystem.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Internationalization.h"
#include "IWFCoreStore.h"
#include "Query/WFQuery.h"
#include "Service/WFQueryService.h"
#include "Templates/ValueOrError.h"
#include "Types/ISlateMetaData.h"
#include "UObject/NameTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "WFLog.h"
#include "WFTags.h"
#include "Widgets/Documentation/SWFDocumentation.h"
#include "Widgets/SWFPanel.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "WFSubsystem"

namespace UE::WidgetFinder::Private::Subsystem
{
	/**
	 * Returned by every store-reading entry point while the service is stopped.
	 * Names all three ways to start it, since the caller may be at the console, an agent, or the panel.
	 */
	static const FText& GetServiceStoppedError()
	{
		static const FText ServiceStoppedError = LOCTEXT("ServiceStopped",
			"The Widget Finder service is stopped, so nothing is stored. Start it with the WidgetFinder.Start console command, the StartService tool, or the panel's Start button.");
		return ServiceStoppedError;
	}

	/** So a console Start or Stop reports its outcome rather than going silent. */
	static void LogServiceStatus(const FWidgetFinderServiceResponse& Status)
	{
		if (!Status.bRunning)
		{
			UE_LOGF(LogWidgetFinder, Display, "Widget Finder service stopped, the store is empty.");
			return;
		}

		UE_LOGF(LogWidgetFinder, Display, "Widget Finder service running on backend '%ls' with %d widget(s).",
			*Status.Backend, Status.WidgetCount);
	}

	/** Console commands can run without the subsystem: before engine init, after teardown, or without Slate. */
	static UWidgetFinderSubsystem* GetForConsole()
	{
		UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get();
		if (Subsystem == nullptr)
		{
			UE_LOGF(LogWidgetFinder, Warning, "The Widget Finder subsystem is not available, it needs the engine and Slate to be running.");
		}
		return Subsystem;
	}

	static FAutoConsoleCommand OpenPanelCommand(
		TEXT("WidgetFinder.Open"),
		TEXT("Open the Widget Finder browser over the live Slate widget tree."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			if (UWidgetFinderSubsystem* Subsystem = GetForConsole())
			{
				Subsystem->OpenPanel();
			}
		}));

	static FAutoConsoleCommand StartServiceCommand(
		TEXT("WidgetFinder.Start"),
		TEXT("Start the Widget Finder service: mirror the live Slate widget tree into the store (off by default). Re-scans from scratch, then keeps up incrementally."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			if (UWidgetFinderSubsystem* Subsystem = GetForConsole())
			{
				LogServiceStatus(Subsystem->StartService());
			}
		}));

	static FAutoConsoleCommand StopServiceCommand(
		TEXT("WidgetFinder.Stop"),
		TEXT("Stop the Widget Finder service: stop mirroring and empty the store. Queries fail until it is started again."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			if (UWidgetFinderSubsystem* Subsystem = GetForConsole())
			{
				LogServiceStatus(Subsystem->StopService());
			}
		}));

	/**
	 * Runs a query on a running service. Returns false with the reason in OutError when the service is stopped,
	 * no store is open, or the query does not parse. A query never starts the service, it says how to.
	 */
	static bool RunServiceQuery(FQueryService* Service, const FString& QueryText, const FQueryExec& Exec, FQueryResult& OutResult, FText& OutError)
	{
		if (Service == nullptr || !Service->IsRunning())
		{
			OutError = GetServiceStoppedError();
			return false;
		}

		if (Service->GetStore() == nullptr)
		{
			OutError = LOCTEXT("QueryStoreUnavailable", "No store is open, so the query could not run.");
			return false;
		}

		if (!Service->RunQuery(QueryText, Exec, OutResult))
		{
			// Surface the reason, since a broken query and one that matched nothing both return no matches.
			OutError = OutResult.Error.IsEmpty()
				? LOCTEXT("QuerySyntaxError", "Query syntax error: the query could not be parsed.")
				: OutResult.Error;
			return false;
		}
		return true;
	}
}

UWidgetFinderSubsystem* UWidgetFinderSubsystem::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UWidgetFinderSubsystem>() : nullptr;
}

bool UWidgetFinderSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Nothing to mirror without Slate, as on a dedicated server.
	return FSlateApplication::IsInitialized() && Super::ShouldCreateSubsystem(Outer);
}

void UWidgetFinderSubsystem::Deinitialize()
{
	// While Slate is still up, so the cache and highlighter unhook before teardown. Pending waits are cancelled.
	QueryService.Reset();

	// A host-owned panel is the host's to tear down, but this window is ours.
	if (const TSharedPtr<SWindow> Window = PanelWindow.Pin())
	{
		Window->RequestDestroyWindow();
	}
	PanelWindow.Reset();
	PanelSurfaceHandler.Unbind();

	// Ours too, and its content calls back into this subsystem.
	UE::WidgetFinder::Private::Widgets::SDocumentation::Close();

	Super::Deinitialize();
}

UObject* UWidgetFinderSubsystem::ResolveToolDispatchTarget() const
{
	// Called on the CDO, so look the live instance up rather than returning this.
	return Get();
}

FWidgetFinderQuerySyntaxResponse UWidgetFinderSubsystem::GetQuerySyntax() const
{
	FWidgetFinderQuerySyntaxResponse Response;
	UE::WidgetFinder::Private::Query::BuildQuerySyntax(Response);
	return Response;
}

FWidgetFinderServiceResponse UWidgetFinderSubsystem::StartService()
{
	// Nothing left to observe once shutdown began, and its subscriptions would only be unwound again.
	if (IsEngineExitRequested())
	{
		UE_LOGF(LogWidgetFinder, Warning, "Not starting the Widget Finder service: engine exit has been requested.");
	}
	else
	{
		EnsureQueryService().Start();
	}

	// After starting, so the caller sees the chosen backend and primed count, or that no backend opened.
	return GetServiceStatus();
}

FWidgetFinderServiceResponse UWidgetFinderSubsystem::StopService()
{
	// Creating a service here, only to stop it, would be pointless.
	if (QueryService.IsValid())
	{
		QueryService->Stop();
	}
	return GetServiceStatus();
}

FWidgetFinderServiceResponse UWidgetFinderSubsystem::GetServiceStatus() const
{
	FWidgetFinderServiceResponse Response;
	if (!IsServiceRunning())
	{
		return Response;
	}

	Response.bRunning = true;
	const FName BackendId = QueryService->GetActiveBackendId();
	Response.Backend = BackendId.IsNone() ? FString() : BackendId.ToString();
	if (const UE::WidgetFinder::IStore* Store = QueryService->GetStore())
	{
		Response.WidgetCount = Store->GetWidgetCount();
	}
	return Response;
}

FWidgetFinderQueryResponse UWidgetFinderSubsystem::Query(const FWidgetFinderQueryRequest& Request)
{
	using namespace UE::WidgetFinder::Private;

	FWidgetFinderQueryResponse Response;

	FQueryResult Result;
	if (!Subsystem::RunServiceQuery(QueryService.Get(), Request.Query, FQueryExec::FromRequest(Request), Result, Response.ErrorMessage))
	{
		Response.bSuccess = false;
		return Response;
	}

	QueryService->BuildQueryResponse(Result, Response);
	return Response;
}

FWidgetFinderHighlightResponse UWidgetFinderSubsystem::Highlight(const FWidgetFinderHighlightRequest& Request)
{
	using namespace UE::WidgetFinder::Private;

	FWidgetFinderHighlightResponse Response;

	// Clear rather than query, since an empty string parses to match-all and would outline the whole tree.
	// Legal while stopped, as ClearHighlight is.
	if (Request.Query.TrimStartAndEnd().IsEmpty())
	{
		ClearHighlight();
		return Response;
	}

	// Unpaged: every match is outlined, and TotalMatchCount reports the full total.
	FQueryResult Result;
	if (!Subsystem::RunServiceQuery(QueryService.Get(), Request.Query, FQueryExec(), Result, Response.ErrorMessage))
	{
		Response.bSuccess = false;
		return Response; // a failed query leaves the current highlight untouched
	}

	// Skips widgets that have since gone. SetHighlight replaces any prior highlight, including the panel's.
	TArray<TWeakPtr<const SWidget>> Widgets;
	Widgets.Reserve(Result.Matched.Num());
	for (const UE::WidgetFinder::FRecordPtr& Record : Result.Matched)
	{
		if (!Record.IsValid())
		{
			continue;
		}

		TWeakPtr<const SWidget> Widget = QueryService->ResolveWidget(Record->StableId);
		if (Widget.IsValid())
		{
			Widgets.Add(MoveTemp(Widget));
		}
	}

	QueryService->SetHighlight(Widgets);
	Response.TotalMatchCount = Result.TotalMatchCount;
	return Response;
}

void UWidgetFinderSubsystem::ClearHighlight()
{
	// A stopped or never-created service holds no highlighter, and clearing is a no-op, not an error.
	if (QueryService.IsValid())
	{
		QueryService->ClearHighlight();
	}
}

UWidgetFinderWaitAsyncResult* UWidgetFinderSubsystem::WaitForQuery(const FWidgetFinderWaitRequest& Request)
{
	using namespace UE::WidgetFinder::Private;

	UWidgetFinderWaitAsyncResult* Result = NewObject<UWidgetFinderWaitAsyncResult>();

	// Keeps the result alive across a long wait, since the observer holds this delegate until it resolves.
	TStrongObjectPtr<UWidgetFinderWaitAsyncResult> StrongResult(Result);
	const FOnQueryObserverResolved OnResolved = FOnQueryObserverResolved::CreateLambda(
		[StrongResult](const FWidgetFinderWaitResponse& Response) mutable
		{
			checkf(StrongResult.IsValid(), TEXT("Expected UWidgetFinderWaitAsyncResult to be alive"));

			// A failed registration (bad query, no store) or a cancellation carries an error rather than a result.
			if (!Response.bSuccess)
			{
				StrongResult->SetError(Response.ErrorMessage.ToString());
			}
			else
			{
				StrongResult->Complete(Response);
			}
			StrongResult.Reset();
		});

	// A registration that cannot proceed resolves at once with an error, so the result learns why.
	const auto ResolveWithError = [&OnResolved](const FText& ErrorText)
	{
		FWidgetFinderWaitResponse Response;
		Response.bSuccess = false;
		Response.ErrorMessage = ErrorText;
		OnResolved.ExecuteIfBound(Response);
	};

	int32 ObserverId = INDEX_NONE;
	if (!IsServiceRunning())
	{
		// As in Query, a wait never starts the service.
		ResolveWithError(Subsystem::GetServiceStoppedError());
	}
	else if (QueryService->GetStore() == nullptr)
	{
		ResolveWithError(LOCTEXT("ObserverStoreUnavailable", "No store is open, so the observer could not be registered."));
	}
	else
	{
		TValueOrError<FQueryNodePtr, FText> Parsed = Query::Parse(Request.Query);
		if (Parsed.HasError())
		{
			ResolveWithError(Parsed.StealError());
		}
		else
		{
			// May complete the result before returning, when the condition is already met or the deadline past.
			ObserverId = QueryService->RegisterObserver(Parsed.StealValue(), Request, OnResolved);
		}
	}

	// Unregisters the observer if the tool call is cancelled, otherwise it could stay registered forever.
	Result->WatchForCancellation(ObserverId);
	return Result;
}

bool UWidgetFinderSubsystem::IsServiceRunning() const
{
	return QueryService.IsValid() && QueryService->IsRunning();
}

void UWidgetFinderSubsystem::UnregisterQueryObserver(int32 ObserverId)
{
	if (QueryService.IsValid())
	{
		QueryService->UnregisterObserver(ObserverId);
	}
}

TSharedRef<SWidget> UWidgetFinderSubsystem::CreatePanel()
{
	// The panel is a view over the subsystem-owned service.
	EnsureQueryService();
	return SNew(UE::WidgetFinder::Private::Widgets::SBrowserPanel, QueryService.ToSharedRef());
}

void UWidgetFinderSubsystem::SetPanelSurfaceHandler(FOnSurfaceWidgetFinderPanel Handler)
{
	PanelSurfaceHandler = MoveTemp(Handler);
}

void UWidgetFinderSubsystem::OpenPanel()
{
	if (!FSlateApplication::IsInitialized())
	{
		UE_LOGF(LogWidgetFinder, Warning, "Cannot open the browser: Slate is not initialized.");
		return;
	}

	// A host already presenting the panel, such as the editor's dock tab, surfaces its own instead of a rival.
	if (PanelSurfaceHandler.IsBound())
	{
		PanelSurfaceHandler.Execute();
		return;
	}

	// A standalone window under -game, reusing any already open rather than stacking duplicates.
	if (const TSharedPtr<SWindow> ExistingWindow = PanelWindow.Pin())
	{
		ExistingWindow->BringToFront();
		FSlateApplication::Get().SetKeyboardFocus(ExistingWindow);
		return;
	}

	const TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("WindowTitle", "Widget Finder"))
		.ClientSize(FVector2f(1100.0f, 700.0f))
		[
			CreatePanel()
		];

	// The panel tags its own subtree. This also covers the window chrome around it.
	Window->AddMetadata(MakeShared<FTagMetaData>(UE::WidgetFinder::IgnoreWidgetTreeTag));

	PanelWindow = Window;
	FSlateApplication::Get().AddWindow(Window);
}

UE::WidgetFinder::Private::FQueryService& UWidgetFinderSubsystem::EnsureQueryService()
{
	if (!QueryService.IsValid())
	{
		// Costs nothing until StartService, which is what scans the tree and opens a backend.
		QueryService = MakeShared<UE::WidgetFinder::Private::FQueryService>();
	}
	return *QueryService;
}

#undef LOCTEXT_NAMESPACE
