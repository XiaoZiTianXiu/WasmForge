// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantWebBrowser.h"
#include "Misc/AutomationTest.h"

#include "AIAssistantConfig.h"
#include "AIAssistantCurrentConfig.h"
#include "AIAssistantTestFlags.h"
#include "AIAssistantWebApplication.h"
#include "AIAssistantWebConnectionWidget.h"
#include "Async/TaskGraphInterfaces.h"
#include "Async/UniqueLock.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "IWebBrowserWindow.h"
#include "Misc/EngineVersion.h"
#include "Tests/AIAssistantFakeWebApi.h"
#include "Tests/AIAssistantFakeWebJavaScriptDelegateBinder.h"
#include "Tests/AIAssistantFakeWebJavaScriptExecutor.h"
#include "WebBrowserModule.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SWidgetSwitcher.h"

#if WITH_DEV_AUTOMATION_TESTS

// Build a test application with a supplied web API factory and no agent process bridge.
TSharedPtr<UE::AIAssistant::FWebApplication> SAIAssistantWebBrowser::CreateWebApplicationForTesting(TFunction<TSharedPtr<UE::AIAssistant::FWebApi>()>&& WebApiFactory)
{
	const TSharedPtr<const UE::AIAssistant::FConfig> Config = CurrentConfig->GetOrLoad();
	return UE::AIAssistant::FWebApplication::Create(MoveTemp(WebApiFactory), Config.IsValid() ? Config->DevOptionsRawJson : FString(), HostServices);
}

namespace UE::AIAssistant
{
	class FWebBrowserSelectionTestAccessor
	{
	public:
		static void SetSelectionState(SAIAssistantWebBrowser& Browser, const FConversationId& ConversationId, uint64 Generation, int32 FailureCount)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			Browser.DesiredConversationId = ConversationId;
			Browser.DesiredConversationGeneration = Generation;
			Browser.DesiredConversationSelectionFailureCount = FailureCount;
			Browser.bDesiredConversationSelectionPending = true;
			Browser.bDesiredConversationRetryScheduled = false;
		}

		static bool HandleSelection(SAIAssistantWebBrowser& Browser, uint64 Generation, bool bSucceeded, const FString& ErrorMessage)
		{
			return Browser.HandleDesiredConversationSelection(Generation, bSucceeded, ErrorMessage);
		}

		static bool HasDesiredConversation(const SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			return Browser.DesiredConversationId.IsSet();
		}
		static bool IsSelectionPending(const SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			return Browser.bDesiredConversationSelectionPending;
		}
		static bool IsRetryScheduled(const SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			return Browser.bDesiredConversationRetryScheduled;
		}
		static uint64 GetSelectionGeneration(const SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			return Browser.DesiredConversationGeneration;
		}
		static void ResetSelectionAttempt(SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			Browser.ResetDesiredConversationSelectionAttempt();
		}
		static void SetRetryScheduled(SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			Browser.bDesiredConversationRetryScheduled = true;
		}
		static float GetRetryDelay(int32 FailureCount) { return SAIAssistantWebBrowser::GetConversationSelectionRetryDelay(FailureCount); }
		static FString GetRouteSegment(const FConversationId& ConversationId) { return SAIAssistantWebBrowser::GetConversationRouteSegment(ConversationId); }
		static void SetCurrentConfig(SAIAssistantWebBrowser& Browser, const TSharedPtr<FCurrentConfig>& CurrentConfig) { Browser.CurrentConfig = CurrentConfig; }
		static void NavigateToSelectedConversation(SAIAssistantWebBrowser& Browser, uint64 Generation, const FConversationId& ConversationId) { Browser.NavigateToSelectedConversation(Generation, ConversationId); }
		static bool CallsWithWebApplication(const SAIAssistantWebBrowser& Browser)
		{
			bool bCalled = false;
			const bool bResult = Browser.WithWebApplication([&bCalled](TSharedRef<FWebApplication>) { bCalled = true; }, false);
			return bResult || bCalled;
		}
		static void SetWebApplication(SAIAssistantWebBrowser& Browser, const TSharedPtr<FWebApplication>& WebApplication)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			Browser.MaybeWebApplication = WebApplication;
		}
		/** Gives the browser a web application the way that Construct and a reconnect do. */
		static void InstallWebApplication(SAIAssistantWebBrowser& Browser, const TSharedPtr<FWebApplication>& WebApplication) { Browser.SetWebApplication(WebApplication); }
		static TSharedPtr<FWebApplication> GetWebApplication(const SAIAssistantWebBrowser& Browser)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			return Browser.MaybeWebApplication;
		}
		/**
		 * Gives the browser a real connection widget with the test seam's copy of Construct's connection state binding, not
		 * Construct's own widget. The handler from Construct reloads the embedded browser, so OnReconnect replaces it.
		 */
		static TSharedRef<SAIAssistantWebConnectionWidget> SetUpWebConnectionWidget(SAIAssistantWebBrowser& Browser, TFunction<void()>&& OnReconnect, bool bUseReconnectingTicker = false)
		{
			Browser.SetUpWebConnectionWidget(MoveTemp(OnReconnect), bUseReconnectingTicker);
			return Browser.WebConnectionWidget.ToSharedRef();
		}
		static FString DescribePageLoadState(const SAIAssistantWebBrowser& Browser)
		{
			switch (Browser.PageLoadState.load())
			{
			case SAIAssistantWebBrowser::EPageLoadState::NotLoaded:
				return TEXT("NotLoaded");
			case SAIAssistantWebBrowser::EPageLoadState::Loading:
				return TEXT("Loading");
			case SAIAssistantWebBrowser::EPageLoadState::Loaded:
				return TEXT("Loaded");
			case SAIAssistantWebBrowser::EPageLoadState::Error:
				return TEXT("Error");
			}
			return TEXT("Unknown");
		}
		/** The connection state that the browser reports to its connection widget. */
		static FString DescribeConnectionState(const SAIAssistantWebBrowser& Browser)
		{
			switch (Browser.GetConnectionState())
			{
			case SAIAssistantWebBrowser::EConnectionState::Connected:
				return TEXT("Connected");
			case SAIAssistantWebBrowser::EConnectionState::Disconnected:
				return TEXT("Disconnected");
			case SAIAssistantWebBrowser::EConnectionState::Reconnecting:
				return TEXT("Reconnecting");
			}
			return TEXT("Unknown");
		}
		/** Sets the page load state that the browser's load completion sets, directly, not through an embedded browser callback. */
		static void SetPageLoaded(SAIAssistantWebBrowser& Browser) { Browser.PageLoadState = SAIAssistantWebBrowser::EPageLoadState::Loaded; }
		static void SetPageLoading(SAIAssistantWebBrowser& Browser) { Browser.PageLoadState = SAIAssistantWebBrowser::EPageLoadState::Loading; }
		/** Reports load completion for PageUrl without an embedded browser. */
		static void HandlePageLoadCompleted(SAIAssistantWebBrowser& Browser, EWebBrowserDocumentState DocumentState, const FString& PageUrl) { Browser.HandlePageLoadCompleted(DocumentState, PageUrl); }
		/** Reports load completion for main_url from the configuration file. */
		static void HandlePageLoadCompleted(SAIAssistantWebBrowser& Browser, EWebBrowserDocumentState DocumentState)
		{
			HandlePageLoadCompleted(Browser, DocumentState, FConfig::Load().MainUrl);
		}
		/** Calls the browser's navigation handling directly, not through an embedded browser callback. */
		static bool HandleBeforeNavigation(SAIAssistantWebBrowser& Browser, const FString& Url, const FWebNavigationRequest& Request) { return Browser.HandleBeforeNavigation(Url, Request); }
		static void SetAgentProcessBridgeConfig(SAIAssistantWebBrowser& Browser, const TSharedPtr<const FConfig>& Config)
		{
			UE::TUniqueLock WebApplicationLock(Browser.WebApplicationMutex);
			Browser.AgentProcessBridgeConfig = Config;
		}
		/** Calls the browser's page load error handling directly, not through an embedded browser callback. */
		static void HandlePageLoadError(SAIAssistantWebBrowser& Browser) { Browser.OnPageLoadError(); }
		/** Handles a queued page load error for the browser window's current state. */
		static void HandlePageLoadError(SAIAssistantWebBrowser& Browser, EWebBrowserDocumentState DocumentState) { Browser.HandlePageLoadError(DocumentState); }
		/** Makes a web application as the browser does, on the web API that WebApiFactory makes (test-only bridge). */
		static TSharedPtr<FWebApplication> CreateWebApplication(SAIAssistantWebBrowser& Browser, TFunction<TSharedPtr<FWebApi>()>&& WebApiFactory)
		{
			return Browser.CreateWebApplicationForTesting(MoveTemp(WebApiFactory));
		}
		/** Starts the page load timer as a navigation does, without the embedded browser's callback. */
		static void StartPageLoadTimer(SAIAssistantWebBrowser& Browser) { Browser.StartPageLoadTimer(); }
		static bool IsPageLoadTimerRunning(const SAIAssistantWebBrowser& Browser) { return Browser.PageLoadTickerHandle.IsValid(); }
		static float GetPageLoadTimeoutSeconds(const SAIAssistantWebBrowser& Browser) { return Browser.PageLoadTimeoutSeconds; }
		/**
		 * Runs one tick of the page load timer with DeltaTime, as the core ticker does in a frame: only while the timer is
		 * registered. Returns whether it keeps ticking.
		 */
		static bool TickPageLoadTimer(SAIAssistantWebBrowser& Browser, float DeltaTime)
		{
			return Browser.PageLoadTickerHandle.IsValid() && Browser.TickPageLoadTimer(DeltaTime);
		}
		static float GetMaximumCreditedPageLoadTickSeconds() { return SAIAssistantWebBrowser::MaximumCreditedPageLoadTickSeconds; }
	};

	/** The switcher on the connection widget between its Reconnect button, at index 0, and its reconnecting throbber. */
	static TSharedPtr<SWidgetSwitcher> FindReconnectSwitcher(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("SWidgetSwitcher"))
		{
			return StaticCastSharedRef<SWidgetSwitcher>(Widget);
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (const TSharedPtr<SWidgetSwitcher> Switcher = FindReconnectSwitcher(Children->GetChildAt(Index)))
			{
				return Switcher;
			}
		}
		return nullptr;
	}

	/** A fake web API with its fake JavaScript environment, which a web application keeps through its web API factory. */
	struct FFakeWebApiEnvironment
	{
		FFakeWebJavaScriptExecutor JavaScriptExecutor;
		FFakeWebJavaScriptDelegateBinder JavaScriptDelegateBinder;
		FSimpleMulticastDelegate UnbindDelegate;
		// Made when the web application first uses its web API, which a load completion does.
		TSharedPtr<FFakeWebApi> WebApi;
	};

	/**
	 * Makes a web application with the browser's development options and host services, on the fake web API of
	 * Environment, so its load completion asks the web API whether the page is available.
	 */
	static TSharedPtr<FWebApplication> MakeFakeWebApiApplication(SAIAssistantWebBrowser& Browser, const TSharedRef<FFakeWebApiEnvironment>& Environment)
	{
		return FWebBrowserSelectionTestAccessor::CreateWebApplication(Browser, [Environment]() -> TSharedPtr<FWebApi>
		{
			Environment->WebApi = MakeShared<FFakeWebApi>(Environment->JavaScriptExecutor, Environment->JavaScriptDelegateBinder, Environment->UnbindDelegate);
			return Environment->WebApi;
		});
	}

	/**
	 * Answers, with success, the only pending call to FunctionName on the fake web API.
	 * @param Test Reports the failure when there is not exactly one pending call.
	 * @param WebApi Fake web API that recorded the call.
	 * @param Label Names the call in the failure.
	 * @param InstanceName Instance as FFakeWebApi::FindExecutedAsyncFunctions takes it; null is the eda object.
	 * @param FunctionName Function that was called.
	 * @param ResultJson Result that the page returns.
	 * @return Whether exactly one call was pending, and so was answered.
	 */
	static bool CompleteOnlyPendingCall(FAutomationTestBase& Test, FFakeWebApi& WebApi, const TCHAR* Label, const TCHAR* InstanceName, const FString& FunctionName, const FString& ResultJson)
	{
		const TArray<FFakeWebApi::FExecutedAsyncFunction> PendingCalls = WebApi.FindExecutedAsyncFunctions(InstanceName, FunctionName);
		if (!Test.TestEqual(*FString::Printf(TEXT("pending %s calls"), Label), PendingCalls.Num(), 1))
		{
			return false;
		}
		WebApi.CompleteAsyncFunction(PendingCalls[0], ResultJson, false);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		return true;
	}

	/** Answers a load completion's web API calls as a page with the eda API does, which completes the web application's load. */
	static bool CompleteAssistantHandshake(FAutomationTestBase& Test, FFakeWebApi& WebApi)
	{
		FWebApiAvailability Available;
		Available.bValue = true;
		FAgentEnvironmentHandle AgentEnvironmentHandle;
		AgentEnvironmentHandle.Hash.Hash = TEXT("fake_hash");
		AgentEnvironmentHandle.Id.Id = TEXT("fake_id");
		return CompleteOnlyPendingCall(Test, WebApi, TEXT("IsAvailable"), TEXT(""), FFakeWebApi::GetWebApiAvailableFunction(), Available.ToJson(false))
			&& CompleteOnlyPendingCall(Test, WebApi, TEXT("updateGlobalLocale"), nullptr, TEXT("updateGlobalLocale"), FString())
			&& CompleteOnlyPendingCall(Test, WebApi, TEXT("addAgentEnvironment"), nullptr, TEXT("addAgentEnvironment"), AgentEnvironmentHandle.ToJson(false))
			&& CompleteOnlyPendingCall(Test, WebApi, TEXT("setAgentEnvironment"), nullptr, TEXT("setAgentEnvironment"), FString());
	}

	/** What a browser's reconnect handler and OnWebApplicationReplaced listener saw. */
	struct FReplacementRecord
	{
		int32 ReconnectCount = 0;
		TArray<bool> ReplacedOnGameThread;
		TArray<bool> ReplacedWithNewWebApplicationCurrent;
		TArray<bool> ReplacedBeforeReconnectReturned;
		bool bReconnectReturned = false;
	};

	/**
	 * Gives the browser a real connection widget through the test seam (a copy of Construct's binding), with its
	 * reconnecting ticker when bUseReconnectingTicker is true.
	 * The reconnect handler that Construct binds installs a new web application, then reloads the page, which needs the
	 * embedded browser. This handler installs NewWebApplication through the same SetWebApplication, without the reload.
	 * Without NewWebApplication, the handler only counts. Also records each OnWebApplicationReplaced broadcast.
	 */
	static TSharedRef<SAIAssistantWebConnectionWidget> SetUpRecordedReconnect(const TSharedRef<SAIAssistantWebBrowser>& Browser, const TSharedRef<FReplacementRecord>& Record, const TSharedPtr<FWebApplication>& NewWebApplication, bool bUseReconnectingTicker)
	{
		const TWeakPtr<SAIAssistantWebBrowser> WeakBrowser = Browser;
		Browser->OnWebApplicationReplaced.AddLambda([WeakBrowser, Record, NewWebApplication]()
		{
			const TSharedPtr<SAIAssistantWebBrowser> PinnedBrowser = WeakBrowser.Pin();
			Record->ReplacedOnGameThread.Add(IsInGameThread());
			Record->ReplacedWithNewWebApplicationCurrent.Add(PinnedBrowser.IsValid() && NewWebApplication.IsValid() && FWebBrowserSelectionTestAccessor::GetWebApplication(*PinnedBrowser) == NewWebApplication);
			Record->ReplacedBeforeReconnectReturned.Add(!Record->bReconnectReturned);
		});
		return FWebBrowserSelectionTestAccessor::SetUpWebConnectionWidget(*Browser, [WeakBrowser, Record, NewWebApplication]()
		{
			++Record->ReconnectCount;
			const TSharedPtr<SAIAssistantWebBrowser> PinnedBrowser = WeakBrowser.Pin();
			if (PinnedBrowser.IsValid() && NewWebApplication.IsValid())
			{
				FWebBrowserSelectionTestAccessor::InstallWebApplication(*PinnedBrowser, NewWebApplication);
			}
		}, bUseReconnectingTicker);
	}

	/** A web application without a page. It runs the real load state, so a page load error puts it in its error state. */
	class FPagelessWebApplication : public FWebApplication
	{
	public:
		FPagelessWebApplication() = default;

		virtual ~FPagelessWebApplication() override
		{
			ResetState();
		}
	};

	class FConversationSelectionTestBrowser : public SAIAssistantWebBrowser
	{
	public:
		void ScheduleConversationSelectionRetryForTesting(FTickerDelegate Retry, float RetryDelay) override
		{
			PendingRetry = MoveTemp(Retry);
		}

		void RetrySelection()
		{
			FTickerDelegate Retry = MoveTemp(PendingRetry);
			if (Retry.IsBound())
			{
				Retry.Execute(0.0f);
			}
		}

		bool RequestConversationSelection(const FConversationId& ConversationId, TFunction<void(bool, FString)> OnComplete) override
		{
			RequestedConversationIds.Add(ConversationId);
			PendingCompletions.Add(MoveTemp(OnComplete));
			return true;
		}

		void NavigateToConversation(const FConversationId& ConversationId) override
		{
			NavigatedConversationIds.Add(ConversationId);
			if (OnNavigate)
			{
				OnNavigate();
			}
		}

		/** Completes the oldest pending request. Returns false when no request is pending. */
		bool CompleteNextRequest(bool bSucceeded, const FString& ErrorMessage = FString())
		{
			if (PendingCompletions.IsEmpty())
			{
				return false;
			}
			TFunction<void(bool, FString)> Completion = MoveTemp(PendingCompletions[0]);
			PendingCompletions.RemoveAt(0);
			Completion(bSucceeded, ErrorMessage);
			return true;
		}

		TArray<FConversationId> RequestedConversationIds;
		TArray<FConversationId> NavigatedConversationIds;
		/** Runs inside the route change, to replace the selection before the success event. */
		TFunction<void()> OnNavigate;

	private:
		FTickerDelegate PendingRetry;
		TArray<TFunction<void(bool, FString)>> PendingCompletions;
	};

	/** The error text of a selection that the page rejects while the user has to sign in. */
	const TCHAR* const SignInRequiredError = TEXT(R"({"code":"sign_in_required","message":"Sign-in is required to select conversation SavedConversation."})");
}

BEGIN_DEFINE_SPEC(FAIAssistantWebBrowserSelectionSpec, "AIAssistant.Assistant.WebBrowser.ConversationSelection", AIAssistantTest::Flags | EAutomationTestFlags::ProgramContext)
	FSimpleMulticastDelegate OnPreExit;
	TSharedPtr<UE::AIAssistant::FCurrentConfig> CurrentConfig;
	TSharedPtr<SAIAssistantWebBrowser> Browser;
END_DEFINE_SPEC(FAIAssistantWebBrowserSelectionSpec)

void FAIAssistantWebBrowserSelectionSpec::Define()
{
	using namespace UE::AIAssistant;
	const auto CanUseSlate = [this]()
	{
		if (FSlateApplication::IsInitialized())
		{
			return true;
		}
		AddInfo(TEXT("Skipped: Slate is not initialized."));
		return false;
	};

	BeforeEach([this]()
	{
		FCurrentConfig::FConstructorArgs ConstructorArgs;
		ConstructorArgs.OnPreExit = &OnPreExit;
		CurrentConfig = MakeShared<FCurrentConfig>(ConstructorArgs);
		Browser = MakeShared<SAIAssistantWebBrowser>();
		FWebBrowserSelectionTestAccessor::SetCurrentConfig(*Browser, CurrentConfig);
	});
	AfterEach([this]()
	{
		OnPreExit.Broadcast();
		Browser.Reset();
		CurrentConfig.Reset();
		OnPreExit.Clear();
	});

	It("ignores a stale successful selection", [this]()
	{
		FWebBrowserSelectionTestAccessor::SetSelectionState(*Browser, MakeConversationId(TEXT("NewConversation")), 2, 0);
		TestFalse(TEXT("stale selection must not navigate"), FWebBrowserSelectionTestAccessor::HandleSelection(*Browser, 1, true, FString()));
		TestTrue(TEXT("new selection remains desired"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestTrue(TEXT("new selection remains pending"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
	});

	It("accepts the current successful selection", [this]()
	{
		FWebBrowserSelectionTestAccessor::SetSelectionState(*Browser, MakeConversationId(TEXT("CurrentConversation")), 2, 0);
		TestTrue(TEXT("current selection can navigate"), FWebBrowserSelectionTestAccessor::HandleSelection(*Browser, 2, true, FString()));
		TestFalse(TEXT("desired selection is cleared"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestFalse(TEXT("selection is no longer pending"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
	});

	It("stops after the maximum failure count", [this]()
	{
		FConversationId FailedConversationId;
		FString FailureMessage;
		Browser->OnConversationSelectionFailed.AddLambda([&FailedConversationId, &FailureMessage](const FConversationId& ConversationId, const FString& ErrorMessage)
		{
			FailedConversationId = ConversationId;
			FailureMessage = ErrorMessage;
		});
		FWebBrowserSelectionTestAccessor::SetSelectionState(*Browser, MakeConversationId(TEXT("MissingConversation")), 2, 7);
		TestFalse(TEXT("failed selection cannot navigate"), FWebBrowserSelectionTestAccessor::HandleSelection(*Browser, 2, false, TEXT("not found")));
		TestFalse(TEXT("desired selection is cleared"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestFalse(TEXT("selection is no longer pending"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
		TestEqual(TEXT("failed conversation is reported"), FailedConversationId.Id, TEXT("MissingConversation"));
		TestEqual(TEXT("failure is reported"), FailureMessage, TEXT("not found"));
	});

	It("uses capped exponential backoff", [this]()
	{
		TestEqual(TEXT("first retry"), FWebBrowserSelectionTestAccessor::GetRetryDelay(1), 0.25f);
		TestEqual(TEXT("second retry"), FWebBrowserSelectionTestAccessor::GetRetryDelay(2), 0.5f);
		TestEqual(TEXT("fourth retry"), FWebBrowserSelectionTestAccessor::GetRetryDelay(4), 2.0f);
		TestEqual(TEXT("later retry"), FWebBrowserSelectionTestAccessor::GetRetryDelay(8), 2.0f);
	});

	It("ignores a load completion after the document starts another load", [this]()
	{
		FWebBrowserSelectionTestAccessor::SetPageLoading(*Browser);
		FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Loading);
		TestEqual(TEXT("the current load stays loading"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loading")));
	});

	It("releases its web application without reporting replacement during destruction", [this]()
	{
		int32 ReplacementCount = 0;
		const TSharedRef<FPagelessWebApplication> WebApplication = MakeShared<FPagelessWebApplication>();
		TSharedPtr<SAIAssistantWebBrowser> TestBrowser = MakeShared<SAIAssistantWebBrowser>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*TestBrowser, WebApplication);
		TestBrowser->OnWebApplicationReplaced.AddLambda([&ReplacementCount]() { ++ReplacementCount; });
		TestBrowser.Reset();
		TestEqual(TEXT("destruction does not report replacement"), ReplacementCount, 0);
		TestFalse(TEXT("destruction removes the update binding"), WebApplication->OnConversationUpdated.IsBound());
	});

	It("requests, retries, completes, and navigates a conversation selection", [this]()
	{
		TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		const FConversationId ConversationId = MakeConversationId(TEXT("RestoredConversation"));
		TestBrowser->SelectConversation(ConversationId);
		if (!TestEqual(TEXT("initial request count"), TestBrowser->RequestedConversationIds.Num(), 1))
		{
			return;
		}
		TestBrowser->CompleteNextRequest(false, TEXT("not ready"));
		TestEqual(TEXT("navigation count after failure"), TestBrowser->NavigatedConversationIds.Num(), 0);
		TestBrowser->RetrySelection();
		if (!TestEqual(TEXT("retry request count"), TestBrowser->RequestedConversationIds.Num(), 2))
		{
			return;
		}
		TestBrowser->CompleteNextRequest(true);
		if (TestEqual(TEXT("navigation count after completion"), TestBrowser->NavigatedConversationIds.Num(), 1))
		{
			TestEqual(TEXT("navigated conversation"), TestBrowser->NavigatedConversationIds[0].Id, ConversationId.Id);
		}
	});

	It("preserves case and escapes the route segment", [this]()
	{
		TestEqual(TEXT("route segment"), FWebBrowserSelectionTestAccessor::GetRouteSegment(MakeConversationId(TEXT("AbC/\" "))), TEXT("AbC%2F%22%20"));
	});

	It("resets the pending attempt when the web application is replaced", [this]()
	{
		FWebBrowserSelectionTestAccessor::SetSelectionState(*Browser, MakeConversationId(TEXT("RestoredConversation")), 2, 4);
		FWebBrowserSelectionTestAccessor::SetRetryScheduled(*Browser);
		FWebBrowserSelectionTestAccessor::ResetSelectionAttempt(*Browser);
		TestTrue(TEXT("desired selection remains available"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestFalse(TEXT("selection is no longer pending"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
		TestFalse(TEXT("retry is no longer scheduled"), FWebBrowserSelectionTestAccessor::IsRetryScheduled(*Browser));
		TestEqual(TEXT("selection generation advances"), FWebBrowserSelectionTestAccessor::GetSelectionGeneration(*Browser), uint64(3));
	});

	It("reports success once, after the route change is sent", [this]()
	{
		TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		const FConversationId ConversationId = MakeConversationId(TEXT("RestoredConversation"));
		TArray<FString> SucceededConversationIds;
		int32 NavigationsBeforeSuccess = INDEX_NONE;
		bool bFailed = false;
		TestBrowser->OnConversationSelectionSucceeded.AddLambda([&SucceededConversationIds, &NavigationsBeforeSuccess, TestBrowserPtr = &TestBrowser.Get()](const FConversationId& SucceededConversationId)
		{
			SucceededConversationIds.Add(SucceededConversationId.Id);
			NavigationsBeforeSuccess = TestBrowserPtr->NavigatedConversationIds.Num();
		});
		TestBrowser->OnConversationSelectionFailed.AddLambda([&bFailed](const FConversationId&, const FString&) { bFailed = true; });
		TestBrowser->SelectConversation(ConversationId);
		TestEqual(TEXT("no success before the web API answers"), SucceededConversationIds.Num(), 0);
		if (!TestTrue(TEXT("the selection is requested"), TestBrowser->CompleteNextRequest(true)))
		{
			return;
		}
		if (TestEqual(TEXT("success is reported once"), SucceededConversationIds.Num(), 1))
		{
			TestEqual(TEXT("the selected conversation is reported"), SucceededConversationIds[0], ConversationId.Id);
		}
		TestEqual(TEXT("the route change is sent before the success event"), NavigationsBeforeSuccess, 1);
		TestFalse(TEXT("no failure is reported"), bFailed);
	});

	It("does not report success for a failed attempt that is retried", [this]()
	{
		TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		int32 SuccessCount = 0;
		TestBrowser->OnConversationSelectionSucceeded.AddLambda([&SuccessCount](const FConversationId&) { ++SuccessCount; });
		TestBrowser->SelectConversation(MakeConversationId(TEXT("RestoredConversation")));
		if (!TestTrue(TEXT("the selection is requested"), TestBrowser->CompleteNextRequest(false, TEXT("not ready"))))
		{
			return;
		}
		TestEqual(TEXT("a failed attempt does not report success"), SuccessCount, 0);
		TestBrowser->RetrySelection();
		if (!TestEqual(TEXT("the retry is requested"), TestBrowser->RequestedConversationIds.Num(), 2))
		{
			return;
		}
		TestBrowser->CompleteNextRequest(true);
		TestEqual(TEXT("the successful retry reports success"), SuccessCount, 1);
	});

	It("does not report success for a replaced selection", [this]()
	{
		TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		TArray<FString> SucceededConversationIds;
		TestBrowser->OnConversationSelectionSucceeded.AddLambda([&SucceededConversationIds](const FConversationId& ConversationId) { SucceededConversationIds.Add(ConversationId.Id); });
		TestBrowser->SelectConversation(MakeConversationId(TEXT("ReplacedConversation")));
		TestBrowser->SelectConversation(MakeConversationId(TEXT("CurrentConversation")));
		if (!TestEqual(TEXT("both selections are requested"), TestBrowser->RequestedConversationIds.Num(), 2))
		{
			return;
		}
		TestBrowser->CompleteNextRequest(true);
		TestEqual(TEXT("the replaced selection does not report success"), SucceededConversationIds.Num(), 0);
		TestEqual(TEXT("the replaced selection does not navigate"), TestBrowser->NavigatedConversationIds.Num(), 0);
		TestBrowser->CompleteNextRequest(true);
		if (TestEqual(TEXT("the current selection reports success"), SucceededConversationIds.Num(), 1))
		{
			TestEqual(TEXT("the current conversation is reported"), SucceededConversationIds[0], FString(TEXT("CurrentConversation")));
		}
	});

	It("does not report success when the selection is replaced during the route change", [this]()
	{
		TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		int32 SuccessCount = 0;
		TestBrowser->OnConversationSelectionSucceeded.AddLambda([&SuccessCount](const FConversationId&) { ++SuccessCount; });
		// The newer request is never completed, so this runs only for the first route change.
		TestBrowser->OnNavigate = [TestBrowserPtr = &TestBrowser.Get()]()
		{
			TestBrowserPtr->SelectConversation(MakeConversationId(TEXT("NewerConversation")));
		};
		TestBrowser->SelectConversation(MakeConversationId(TEXT("FirstConversation")));
		if (!TestTrue(TEXT("the first selection is requested"), TestBrowser->CompleteNextRequest(true)))
		{
			return;
		}
		TestEqual(TEXT("the replaced selection does not report success"), SuccessCount, 0);
		TestEqual(TEXT("the newer selection is requested"), TestBrowser->RequestedConversationIds.Num(), 2);
	});

	It("does not report success for a stale generation", [this]()
	{
		TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		int32 SuccessCount = 0;
		TestBrowser->OnConversationSelectionSucceeded.AddLambda([&SuccessCount](const FConversationId&) { ++SuccessCount; });
		const FConversationId ConversationId = MakeConversationId(TEXT("RestoredConversation"));
		FWebBrowserSelectionTestAccessor::SetSelectionState(*TestBrowser, ConversationId, 2, 0);
		FWebBrowserSelectionTestAccessor::NavigateToSelectedConversation(*TestBrowser, 1, ConversationId);
		TestEqual(TEXT("a stale generation does not report success"), SuccessCount, 0);
		TestEqual(TEXT("a stale generation does not navigate"), TestBrowser->NavigatedConversationIds.Num(), 0);
		FWebBrowserSelectionTestAccessor::NavigateToSelectedConversation(*TestBrowser, 2, ConversationId);
		TestEqual(TEXT("the current generation reports success"), SuccessCount, 1);
	});

	It("does not report success after the maximum failure count", [this]()
	{
		int32 SuccessCount = 0;
		Browser->OnConversationSelectionSucceeded.AddLambda([&SuccessCount](const FConversationId&) { ++SuccessCount; });
		FWebBrowserSelectionTestAccessor::SetSelectionState(*Browser, MakeConversationId(TEXT("MissingConversation")), 2, 7);
		FWebBrowserSelectionTestAccessor::HandleSelection(*Browser, 2, false, TEXT("not found"));
		TestEqual(TEXT("a terminal failure does not report success"), SuccessCount, 0);
	});

	It(TEXT("waits for a sign-in without retrying, and requests the conversation again when another page has replaced the one that asked"), [this]()
	{
		const TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		// AfterEach reports the exit before it releases this browser, as it does for the browser from BeforeEach.
		Browser = TestBrowser;
		FWebBrowserSelectionTestAccessor::SetCurrentConfig(*TestBrowser, CurrentConfig);
		// The load completion below needs a web application.
		const TSharedPtr<FWebApplication> WebApplication = MakeFakeWebApiApplication(*TestBrowser, MakeShared<FFakeWebApiEnvironment>());
		if (!TestTrue(TEXT("the browser makes a web application"), WebApplication.IsValid()))
		{
			return;
		}
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*TestBrowser, WebApplication);
		TArray<FString> NeedsSignInConversationIds;
		int32 FailureCount = 0;
		int32 SuccessCount = 0;
		TestBrowser->OnConversationSelectionNeedsSignIn.AddLambda([&NeedsSignInConversationIds](const FConversationId& ConversationId) { NeedsSignInConversationIds.Add(ConversationId.Id); });
		TestBrowser->OnConversationSelectionFailed.AddLambda([&FailureCount](const FConversationId&, const FString&) { ++FailureCount; });
		TestBrowser->OnConversationSelectionSucceeded.AddLambda([&SuccessCount](const FConversationId&) { ++SuccessCount; });
		const FConversationId ConversationId = MakeConversationId(TEXT("SavedConversation"));
		TestBrowser->SelectConversation(ConversationId);
		// After seven failures, one more failure would be the last attempt.
		for (int32 Attempt = 0; Attempt < 7; ++Attempt)
		{
			TestBrowser->CompleteNextRequest(false, TEXT("not ready"));
			TestBrowser->RetrySelection();
		}
		if (!TestEqual(TEXT("the eighth attempt is requested"), TestBrowser->RequestedConversationIds.Num(), 8))
		{
			return;
		}
		// The page that answers has reported its load.
		FWebBrowserSelectionTestAccessor::SetPageLoaded(*TestBrowser);
		TestBrowser->CompleteNextRequest(false, SignInRequiredError);
		if (TestEqual(TEXT("the sign-in is reported once"), NeedsSignInConversationIds.Num(), 1))
		{
			TestEqual(TEXT("the sign-in is reported for the conversation"), NeedsSignInConversationIds[0], ConversationId.Id);
		}
		TestEqual(TEXT("the sign-in is not reported as a failure"), FailureCount, 0);
		TestBrowser->RetrySelection();
		TestEqual(TEXT("no retry is requested"), TestBrowser->RequestedConversationIds.Num(), 8);
		FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*TestBrowser, EWebBrowserDocumentState::Completed);
		TestEqual(TEXT("a later load report of the page that asked requests nothing"), TestBrowser->RequestedConversationIds.Num(), 8);
		// A main-frame navigation replaces the page, and the new page reports its load.
		FWebBrowserSelectionTestAccessor::SetPageLoading(*TestBrowser);
		FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*TestBrowser, EWebBrowserDocumentState::Completed);
		if (!TestEqual(TEXT("the first load report of the next page requests the conversation again"), TestBrowser->RequestedConversationIds.Num(), 9))
		{
			return;
		}
		TestEqual(TEXT("the same conversation is requested"), TestBrowser->RequestedConversationIds[8].Id, ConversationId.Id);
		// The failures before the sign-in no longer count, so this failure is retried.
		TestBrowser->CompleteNextRequest(false, TEXT("not ready"));
		TestEqual(TEXT("a failure after the sign-in is not the last attempt"), FailureCount, 0);
		TestBrowser->RetrySelection();
		if (!TestEqual(TEXT("the failure after the sign-in is retried"), TestBrowser->RequestedConversationIds.Num(), 10))
		{
			return;
		}
		TestBrowser->CompleteNextRequest(true);
		TestEqual(TEXT("the retry reports success"), SuccessCount, 1);
		if (TestEqual(TEXT("the retry navigates"), TestBrowser->NavigatedConversationIds.Num(), 1))
		{
			TestEqual(TEXT("the saved conversation is navigated to"), TestBrowser->NavigatedConversationIds[0].Id, ConversationId.Id);
		}
	});

	It(TEXT("requests a conversation that is selected while another one waits for a sign-in"), [this]()
	{
		const TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		TestBrowser->SelectConversation(MakeConversationId(TEXT("SavedConversation")));
		TestBrowser->CompleteNextRequest(false, SignInRequiredError);
		TestBrowser->SelectConversation(MakeConversationId(TEXT("OtherConversation")));
		if (TestEqual(TEXT("the new selection is requested without a page load"), TestBrowser->RequestedConversationIds.Num(), 2))
		{
			TestEqual(TEXT("the new conversation is requested"), TestBrowser->RequestedConversationIds[1].Id, FString(TEXT("OtherConversation")));
		}
	});

	It(TEXT("reads a sign-in only from a JSON object whose code is sign_in_required"), [this]()
	{
		// This browser records a scheduled retry, and does not start a ticker for it.
		const TSharedRef<FConversationSelectionTestBrowser> TestBrowser = MakeShared<FConversationSelectionTestBrowser>();
		int32 NeedsSignInCount = 0;
		TestBrowser->OnConversationSelectionNeedsSignIn.AddLambda([&NeedsSignInCount](const FConversationId&) { ++NeedsSignInCount; });
		// Returns true when the error is reported as a sign-in. Any other error schedules a retry.
		const auto NeedsSignIn = [this, &TestBrowser, &NeedsSignInCount](const FString& ErrorMessage)
		{
			const int32 CountBefore = NeedsSignInCount;
			FWebBrowserSelectionTestAccessor::SetSelectionState(*TestBrowser, MakeConversationId(TEXT("SavedConversation")), 2, 0);
			FWebBrowserSelectionTestAccessor::HandleSelection(*TestBrowser, 2, false, ErrorMessage);
			const bool bReported = NeedsSignInCount > CountBefore;
			TestEqual(*FString::Printf(TEXT("a retry is scheduled only for another error: %s"), *ErrorMessage), FWebBrowserSelectionTestAccessor::IsRetryScheduled(*TestBrowser), !bReported);
			return bReported;
		};
		TestTrue(TEXT("the page's rejection"), NeedsSignIn(SignInRequiredError));
		TestTrue(TEXT("the code alone"), NeedsSignIn(TEXT(R"({"code":"sign_in_required"})")));
		TestFalse(TEXT("another code"), NeedsSignIn(TEXT(R"({"code":"not_found","message":"sign_in_required"})")));
		TestFalse(TEXT("a code that is a number"), NeedsSignIn(TEXT(R"({"code":401})")));
		TestFalse(TEXT("an HTTP error whose body has the code"), NeedsSignIn(TEXT(R"({"status":404,"error":{"code":"sign_in_required"}})")));
		TestFalse(TEXT("the text of an Error"), NeedsSignIn(TEXT(R"("Error: sign_in_required")")));
		TestFalse(TEXT("text that is not JSON"), NeedsSignIn(TEXT("Web application unavailable")));
		TestFalse(TEXT("no text"), NeedsSignIn(FString()));
	});

	It("reconnects through the connection widget only when the web application failed", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		const TSharedRef<FPagelessWebApplication> WebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::SetWebApplication(*Browser, WebApplication);
		int32 ReconnectCount = 0;
		// As the handler from Construct, this one installs a new web application.
		const TSharedRef<SAIAssistantWebConnectionWidget> WebConnectionWidget = FWebBrowserSelectionTestAccessor::SetUpWebConnectionWidget(*Browser, [this, &ReconnectCount]()
		{
			++ReconnectCount;
			FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, MakeShared<FPagelessWebApplication>());
		});
		Browser->ReconnectIfWebApplicationFailed();
		TestEqual(TEXT("the reconnect handler does not run for a web application that has not failed"), ReconnectCount, 0);
		TestTrue(TEXT("a web application that has not failed stays current"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == WebApplication);
		TestFalse(TEXT("the page is shown while connected"), Browser->IsShowingConnectionState());
		WebApplication->OnPageLoadError();
		if (!TestEqual(TEXT("a page load error puts the web application in its error state"), WebApplication->GetLoadState(), FWebApplication::ELoadState::Error))
		{
			return;
		}
		Browser->ReconnectIfWebApplicationFailed();
		TestEqual(TEXT("the connection widget runs its reconnect handler once, before the reconnect returns"), ReconnectCount, 1);
		const TSharedPtr<FWebApplication> NewWebApplication = FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser);
		TestTrue(TEXT("the reconnect handler replaces the failed web application"), NewWebApplication.IsValid() && NewWebApplication != WebApplication);
		TestEqual(TEXT("the connection widget is reconnecting"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Reconnecting);
		TestTrue(TEXT("the connection widget is shown while reconnecting"), Browser->IsShowingConnectionState());
	});

	It("reconnects from the Reconnect button when the web application fails a web API call after its page loaded", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		AddExpectedError(TEXT("JavaScript Execution Failed IsAvailable"), EAutomationExpectedErrorFlags::Contains, 1);
		const TSharedRef<FFakeWebApiEnvironment> Environment = MakeShared<FFakeWebApiEnvironment>();
		const TSharedPtr<FWebApplication> LoadedWebApplication = MakeFakeWebApiApplication(*Browser, Environment);
		if (!TestTrue(TEXT("the browser makes a web application"), LoadedWebApplication.IsValid()))
		{
			return;
		}
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, LoadedWebApplication);
		const TSharedRef<FPagelessWebApplication> NewWebApplication = MakeShared<FPagelessWebApplication>();
		const TSharedRef<FReplacementRecord> Record = MakeShared<FReplacementRecord>();
		const TSharedRef<SAIAssistantWebConnectionWidget> WebConnectionWidget = SetUpRecordedReconnect(Browser.ToSharedRef(), Record, NewWebApplication, true);
		// A loaded page, set up directly: the page load state that a load completion sets, and the web application's own
		// load completion. This does not go through the embedded browser's callbacks.
		FWebBrowserSelectionTestAccessor::SetPageLoaded(*Browser);
		LoadedWebApplication->OnPageLoadComplete();
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		if (!TestEqual(TEXT("the page is loaded"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded"))))
		{
			return;
		}
		if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
		{
			return;
		}
		const TArray<FFakeWebApi::FExecutedAsyncFunction> AvailabilityCalls = Environment->WebApi->FindExecutedAsyncFunctions(TEXT(""), FFakeWebApi::GetWebApiAvailableFunction());
		if (!TestEqual(TEXT("the load completion asks whether the page is available"), AvailabilityCalls.Num(), 1))
		{
			return;
		}
		// The web API call fails after the page loaded, so the web application enters its error state. Nothing reports
		// a page load error, so the page stays loaded and the connection widget stays Connected.
		Environment->WebApi->CompleteAsyncFunction(AvailabilityCalls[0], TEXT("\"unavailable\""), true);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		TestEqual(TEXT("the page stays loaded"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded")));
		if (!TestEqual(TEXT("the failed web API call puts the web application in its error state"), LoadedWebApplication->GetLoadState(), FWebApplication::ELoadState::Error))
		{
			return;
		}
		TestEqual(TEXT("the connection widget was not told"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Connected);
		TestEqual(TEXT("the browser reports the failed web application as a lost connection over the loaded page"), FWebBrowserSelectionTestAccessor::DescribeConnectionState(*Browser), FString(TEXT("Disconnected")));
		TestTrue(TEXT("the browser shows the connection widget"), Browser->IsShowingConnectionState());
		const TSharedPtr<SWidgetSwitcher> ReconnectSwitcher = FindReconnectSwitcher(WebConnectionWidget);
		if (!TestTrue(TEXT("the connection widget has a Reconnect button"), ReconnectSwitcher.IsValid() && ReconnectSwitcher->GetNumWidgets() == 2 && ReconnectSwitcher->GetWidget(0).IsValid() && ReconnectSwitcher->GetWidget(0)->GetType() == TEXT("SButton")))
		{
			return;
		}
		// The switcher index is a bound attribute, so the prepass applies it, as in a frame.
		WebConnectionWidget->SlatePrepass(1.0f);
		TestEqual(TEXT("the connection widget shows the Reconnect button"), ReconnectSwitcher->GetActiveWidgetIndex(), 0);
		const TSharedRef<SButton> ReconnectButton = StaticCastSharedRef<SButton>(ReconnectSwitcher->GetWidget(0).ToSharedRef());
		TestTrue(TEXT("Reconnect is enabled"), ReconnectButton->IsEnabled());
		ReconnectButton->SimulateClick();
		TestEqual(TEXT("Reconnect runs the reconnect handler once"), Record->ReconnectCount, 1);
		TestTrue(TEXT("Reconnect installs the new web application"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == NewWebApplication);
		TestEqual(TEXT("the connection widget is reconnecting"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Reconnecting);
	});

	It("shows a working Reconnect button for a web application error that the connection widget did not see", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		const TSharedRef<FPagelessWebApplication> WebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::SetWebApplication(*Browser, WebApplication);
		int32 ReconnectCount = 0;
		const TSharedRef<SAIAssistantWebConnectionWidget> WebConnectionWidget = FWebBrowserSelectionTestAccessor::SetUpWebConnectionWidget(*Browser, [&ReconnectCount]() { ++ReconnectCount; });
		const TSharedPtr<SWidgetSwitcher> ReconnectSwitcher = FindReconnectSwitcher(WebConnectionWidget);
		if (!TestTrue(TEXT("the connection widget has a Reconnect button and a throbber"), ReconnectSwitcher.IsValid() && ReconnectSwitcher->GetNumWidgets() == 2 && ReconnectSwitcher->GetWidget(0).IsValid() && ReconnectSwitcher->GetWidget(0)->GetType() == TEXT("SButton")))
		{
			return;
		}
		const auto DisplaysReconnectButton = [&WebConnectionWidget, &ReconnectSwitcher]()
		{
			// The switcher index is a bound attribute, so the prepass applies it, as in a frame.
			WebConnectionWidget->SlatePrepass(1.0f);
			return ReconnectSwitcher->GetActiveWidgetIndex() == 0;
		};
		// FWebApplication::HandleErrorResult enters this error state after a failed web API call, while the page stays
		// loaded. Nothing calls the browser's OnPageLoadError, so the connection widget keeps its Connected state.
		WebApplication->OnPageLoadError();
		if (!TestEqual(TEXT("the connection widget did not see the error"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Connected))
		{
			return;
		}
		TestTrue(TEXT("the browser shows the connection widget for a failed web application"), Browser->IsShowingConnectionState());
		TestTrue(TEXT("the connection widget shows the Reconnect button, not the throbber"), DisplaysReconnectButton());
		const TSharedRef<SButton> ReconnectButton = StaticCastSharedRef<SButton>(ReconnectSwitcher->GetWidget(0).ToSharedRef());
		TestTrue(TEXT("Reconnect is enabled"), ReconnectButton->IsEnabled());
		ReconnectButton->SimulateClick();
		TestEqual(TEXT("Reconnect runs the reconnect handler once"), ReconnectCount, 1);
		TestEqual(TEXT("the connection widget is reconnecting"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Reconnecting);
		TestFalse(TEXT("the connection widget shows the throbber while it reconnects"), DisplaysReconnectButton());
		TestTrue(TEXT("the browser still shows the connection widget"), Browser->IsShowingConnectionState());
	});

	It("does not reconnect without a connection widget", [this]()
	{
		const TSharedRef<FPagelessWebApplication> WebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::SetWebApplication(*Browser, WebApplication);
		WebApplication->OnPageLoadError();
		Browser->ReconnectIfWebApplicationFailed();
		TestTrue(TEXT("a browser that was not constructed keeps its failed web application"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == WebApplication);
		TestEqual(TEXT("the failed web application stays in its error state"), WebApplication->GetLoadState(), FWebApplication::ELoadState::Error);
		TestFalse(TEXT("a browser that was not constructed shows no connection state"), Browser->IsShowingConnectionState());
	});

	It("treats a browser without configuration as having no web application", [this]()
	{
		const TSharedRef<SAIAssistantWebBrowser> UnconfiguredBrowser = MakeShared<SAIAssistantWebBrowser>();
		TestFalse(TEXT("no web application is used"), FWebBrowserSelectionTestAccessor::CallsWithWebApplication(*UnconfiguredBrowser));
	});

	It("reports a web application that replaces another one, once", [this]()
	{
		int32 ReplacedCount = 0;
		Browser->OnWebApplicationReplaced.AddLambda([&ReplacedCount]() { ++ReplacedCount; });
		const TSharedRef<FPagelessWebApplication> FirstWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FirstWebApplication);
		TestEqual(TEXT("the first web application replaces none"), ReplacedCount, 0);
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FirstWebApplication);
		TestEqual(TEXT("the same web application replaces none"), ReplacedCount, 0);
		const TSharedRef<FPagelessWebApplication> SecondWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, SecondWebApplication);
		TestEqual(TEXT("a new web application is reported once"), ReplacedCount, 1);
		TestTrue(TEXT("the browser uses the new web application"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == SecondWebApplication);
	});

	It("reports a main-frame navigation that it allows as a replaced page", [this]()
	{
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, MakeShared<FPagelessWebApplication>());
		int32 ReplacedCount = 0;
		Browser->OnPageReplaced.AddLambda([&ReplacedCount]() { ++ReplacedCount; });
		FWebBrowserSelectionTestAccessor::SetPageLoaded(*Browser);
		const bool bWasPageLoadTimerRunning = FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser);
		FWebNavigationRequest SubFrameRequest{};
		TestFalse(TEXT("a sub-frame navigation is allowed"), FWebBrowserSelectionTestAccessor::HandleBeforeNavigation(*Browser, TEXT("https://assistant.example/frame"), SubFrameRequest));
		TestEqual(TEXT("a sub-frame navigation keeps the page"), ReplacedCount, 0);
		TestEqual(TEXT("a sub-frame navigation keeps the page loaded"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded")));
		TestEqual(TEXT("a sub-frame navigation leaves the page load timer as it was"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser), bWasPageLoadTimerRunning);
		FConfig BridgeConfig;
		BridgeConfig.MainUrl = TEXT("https://assistant.example/embed");
		BridgeConfig.Agent.Emplace().Command = TEXT("run-agent");
		FWebBrowserSelectionTestAccessor::SetAgentProcessBridgeConfig(*Browser, MakeShared<const FConfig>(BridgeConfig));
		FWebNavigationRequest MainFrameRequest{};
		MainFrameRequest.bIsMainFrame = true;
		AddExpectedMessage(TEXT("Refused to load"), ELogVerbosity::Warning);
		TestTrue(TEXT("a main-frame navigation outside main_url is blocked"), FWebBrowserSelectionTestAccessor::HandleBeforeNavigation(*Browser, TEXT("custom-scheme:elsewhere"), MainFrameRequest));
		TestEqual(TEXT("a blocked navigation keeps the page"), ReplacedCount, 0);
		TestFalse(TEXT("a main-frame navigation inside main_url is allowed"), FWebBrowserSelectionTestAccessor::HandleBeforeNavigation(*Browser, TEXT("https://assistant.example/embed"), MainFrameRequest));
		TestEqual(TEXT("an allowed main-frame navigation replaces the page once"), ReplacedCount, 1);
	});

	It("keeps a selection that has not finished when a new web application replaces the previous one", [this]()
	{
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, MakeShared<FPagelessWebApplication>());
		FWebBrowserSelectionTestAccessor::SetSelectionState(*Browser, MakeConversationId(TEXT("RestoredConversation")), 2, 3);
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, MakeShared<FPagelessWebApplication>());
		TestTrue(TEXT("the desired selection is kept"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestFalse(TEXT("the request to the replaced web application is no longer pending"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
		TestEqual(TEXT("the selection generation advances, so the replaced request cannot complete it"), FWebBrowserSelectionTestAccessor::GetSelectionGeneration(*Browser), uint64(3));
	});

	It("forwards conversation updates only from its current web application", [this]()
	{
		TArray<FString> UpdatedConversationIds;
		Browser->OnConversationUpdated.AddLambda([&UpdatedConversationIds](const FConversationUpdateEvent& Event) { UpdatedConversationIds.Add(Event.ConversationId.Id); });
		const TSharedRef<FPagelessWebApplication> ReplacedWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, ReplacedWebApplication);
		FConversationUpdateEvent Event;
		Event.UpdateType = EAIAssistantConversationUpdateType::MessagesUpdated;
		Event.ConversationId = MakeConversationId(TEXT("FirstPageConversation"));
		ReplacedWebApplication->OnConversationUpdated.Broadcast(*ReplacedWebApplication, Event);
		TestEqual(TEXT("an update from the current web application is forwarded"), UpdatedConversationIds.Num(), 1);
		const TSharedRef<FPagelessWebApplication> CurrentWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, CurrentWebApplication);
		// Something can still hold the replaced web application after its binding is removed.
		Event.ConversationId = MakeConversationId(TEXT("StalePageConversation"));
		ReplacedWebApplication->OnConversationUpdated.Broadcast(*ReplacedWebApplication, Event);
		TestEqual(TEXT("an update from the replaced web application is not forwarded"), UpdatedConversationIds.Num(), 1);
		Event.ConversationId = MakeConversationId(TEXT("CurrentPageConversation"));
		CurrentWebApplication->OnConversationUpdated.Broadcast(*CurrentWebApplication, Event);
		if (TestEqual(TEXT("an update from the new web application is forwarded"), UpdatedConversationIds.Num(), 2))
		{
			TestEqual(TEXT("the forwarded update is the new web application's"), UpdatedConversationIds[1], FString(TEXT("CurrentPageConversation")));
		}
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, ReplacedWebApplication);
		ReplacedWebApplication->OnConversationUpdated.Broadcast(*ReplacedWebApplication, Event);
		TestEqual(TEXT("an update from a reinstalled web application is forwarded once"), UpdatedConversationIds.Num(), 3);
	});

	It("replaces the web application inside the reconnect of a real connection widget that uses its reconnecting ticker", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		const TSharedRef<FPagelessWebApplication> FailedWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FailedWebApplication);
		const TSharedRef<FPagelessWebApplication> NewWebApplication = MakeShared<FPagelessWebApplication>();
		const TSharedRef<FReplacementRecord> Record = MakeShared<FReplacementRecord>();
		const TSharedRef<SAIAssistantWebConnectionWidget> WebConnectionWidget = SetUpRecordedReconnect(Browser.ToSharedRef(), Record, NewWebApplication, true);
		FailedWebApplication->OnPageLoadError();
		Browser->ReconnectIfWebApplicationFailed();
		Record->bReconnectReturned = true;
		TestTrue(TEXT("the reconnect installs the new web application"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == NewWebApplication);
		TestEqual(TEXT("the reconnect handler runs once"), Record->ReconnectCount, 1);
		if (TestEqual(TEXT("the replacement is broadcast once"), Record->ReplacedOnGameThread.Num(), 1))
		{
			TestTrue(TEXT("the replacement is broadcast before ReconnectIfWebApplicationFailed returns"), Record->ReplacedBeforeReconnectReturned[0]);
			TestTrue(TEXT("the replacement is broadcast on the game thread"), Record->ReplacedOnGameThread[0]);
			TestTrue(TEXT("the replacement is broadcast when the new web application is current"), Record->ReplacedWithNewWebApplicationCurrent[0]);
		}
		TestEqual(TEXT("the connection widget is reconnecting"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Reconnecting);
		// The browser has no page, so the reconnect update reports Disconnected without advancing other tickers.
		WebConnectionWidget->UpdateReconnecting();
		TestEqual(TEXT("the reconnect update ends the reconnect"), WebConnectionWidget->GetConnectionState(), SAIAssistantWebConnectionWidget::EConnectionState::Disconnected);
		TestEqual(TEXT("the reconnect update does not run the reconnect handler again"), Record->ReconnectCount, 1);
	});

	It("fails the web application of the failed page before the reconnect installs a new one, which keeps the selection it was given until the reload's navigation cancels its request into a retry", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		AddExpectedError(TEXT("Load failed"), EAutomationExpectedErrorFlags::Contains, 1);
		const TSharedRef<FPagelessWebApplication> FailedWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FailedWebApplication);
		const TSharedRef<FPagelessWebApplication> NewWebApplication = MakeShared<FPagelessWebApplication>();
		const TSharedRef<FReplacementRecord> Record = MakeShared<FReplacementRecord>();
		SetUpRecordedReconnect(Browser.ToSharedRef(), Record, NewWebApplication, true);
		// As the chat sidebar does, a listener selects the saved conversation on the new web application.
		const TWeakPtr<SAIAssistantWebBrowser> WeakBrowser = Browser;
		Browser->OnWebApplicationReplaced.AddLambda([WeakBrowser]()
		{
			if (const TSharedPtr<SAIAssistantWebBrowser> PinnedBrowser = WeakBrowser.Pin())
			{
				PinnedBrowser->SelectConversation(MakeConversationId(TEXT("SavedConversation")));
			}
		});
		// The browser's page load error handling, called directly, not through the embedded browser's callback.
		FWebBrowserSelectionTestAccessor::HandlePageLoadError(*Browser);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		TestEqual(TEXT("the reconnect handler runs once"), Record->ReconnectCount, 1);
		TestTrue(TEXT("the new web application is current"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == NewWebApplication);
		TestEqual(TEXT("the web application of the failed page is in its error state"), FailedWebApplication->GetLoadState(), FWebApplication::ELoadState::Error);
		TestEqual(TEXT("the new web application waits for its page instead of failing"), NewWebApplication->GetLoadState(), FWebApplication::ELoadState::NotLoaded);
		TestTrue(TEXT("the saved conversation stays desired"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestTrue(TEXT("the selection on the new web application stays pending"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
		TestFalse(TEXT("the selection on the new web application is not cancelled into a retry"), FWebBrowserSelectionTestAccessor::IsRetryScheduled(*Browser));
		// The reload's navigation, given to the new web application directly, not through the embedded browser's callback.
		// It resets the new web application, which cancels the request that waits for its page.
		int32 FailureBroadcastCount = 0;
		Browser->OnConversationSelectionFailed.AddLambda([&FailureBroadcastCount](const FConversationId&, const FString&)
		{
			++FailureBroadcastCount;
		});
		FWebNavigationRequest ReloadRequest;
		ReloadRequest.bIsMainFrame = true;
		ReloadRequest.bIsRedirect = false;
		NewWebApplication->OnBeforeNavigation(TEXT("about:blank"), ReloadRequest);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		TestEqual(TEXT("the reload's navigation resets the new web application"), NewWebApplication->GetLoadState(), FWebApplication::ELoadState::NotLoaded);
		TestTrue(TEXT("the reload's navigation keeps the saved conversation desired"), FWebBrowserSelectionTestAccessor::HasDesiredConversation(*Browser));
		TestFalse(TEXT("the reload's navigation cancels the request that waited for the page"), FWebBrowserSelectionTestAccessor::IsSelectionPending(*Browser));
		TestTrue(TEXT("the cancelled request is retried after the retry delay"), FWebBrowserSelectionTestAccessor::IsRetryScheduled(*Browser));
		TestEqual(TEXT("the cancelled request is not reported as a failed selection"), FailureBroadcastCount, 0);
		Browser->OnConversationSelectionFailed.Clear();
	});

	It("discards repeated page load error work after reconnect replaces its web application", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		AddExpectedError(TEXT("Load failed"), EAutomationExpectedErrorFlags::Contains, 1);
		const TSharedRef<FPagelessWebApplication> FailedWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FailedWebApplication);
		const TSharedRef<FPagelessWebApplication> NewWebApplication = MakeShared<FPagelessWebApplication>();
		const TSharedRef<FReplacementRecord> Record = MakeShared<FReplacementRecord>();
		SetUpRecordedReconnect(Browser.ToSharedRef(), Record, NewWebApplication, true);
		FWebBrowserSelectionTestAccessor::HandlePageLoadError(*Browser);
		FWebBrowserSelectionTestAccessor::SetPageLoading(*Browser);
		FWebBrowserSelectionTestAccessor::HandlePageLoadError(*Browser, EWebBrowserDocumentState::Loading);
		TestEqual(TEXT("the reconnect handler runs once"), Record->ReconnectCount, 1);
		TestTrue(TEXT("the new web application remains current"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == NewWebApplication);
		TestEqual(TEXT("the new web application remains ready for its page"), NewWebApplication->GetLoadState(), FWebApplication::ELoadState::NotLoaded);
	});

	It("handles an error from the replacement reload", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		AddExpectedError(TEXT("Load failed"), EAutomationExpectedErrorFlags::Contains, 2);
		const TSharedRef<FPagelessWebApplication> FailedWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FailedWebApplication);
		const TSharedRef<FPagelessWebApplication> NewWebApplication = MakeShared<FPagelessWebApplication>();
		const TSharedRef<FReplacementRecord> Record = MakeShared<FReplacementRecord>();
		SetUpRecordedReconnect(Browser.ToSharedRef(), Record, NewWebApplication, true);
		FWebBrowserSelectionTestAccessor::HandlePageLoadError(*Browser);
		FWebBrowserSelectionTestAccessor::SetPageLoading(*Browser);
		FWebBrowserSelectionTestAccessor::HandlePageLoadError(*Browser, EWebBrowserDocumentState::Error);
		TestEqual(TEXT("the reload error starts another reconnect"), Record->ReconnectCount, 2);
		TestEqual(TEXT("the replacement web application enters its error state"), NewWebApplication->GetLoadState(), FWebApplication::ELoadState::Error);
	});

	It("keeps the failed web application and reports no replacement when the reconnect handler installs nothing", [this, CanUseSlate]()
	{
		if (!CanUseSlate())
		{
			return;
		}
		const TSharedRef<FPagelessWebApplication> FailedWebApplication = MakeShared<FPagelessWebApplication>();
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, FailedWebApplication);
		const TSharedRef<FReplacementRecord> Record = MakeShared<FReplacementRecord>();
		// As the handler from Construct while the application exits: it installs nothing.
		SetUpRecordedReconnect(Browser.ToSharedRef(), Record, nullptr, true);
		FailedWebApplication->OnPageLoadError();
		Browser->ReconnectIfWebApplicationFailed();
		TestEqual(TEXT("the reconnect handler ran"), Record->ReconnectCount, 1);
		TestTrue(TEXT("the failed web application is still current"), FWebBrowserSelectionTestAccessor::GetWebApplication(*Browser) == FailedWebApplication);
		TestEqual(TEXT("nothing reports a replacement"), Record->ReplacedOnGameThread.Num(), 0);
	});
}

BEGIN_DEFINE_SPEC(FAIAssistantWebBrowserPageLoadTimerSpec, "AIAssistant.Assistant.WebBrowser.PageLoadTimer", AIAssistantTest::Flags | EAutomationTestFlags::ProgramContext)
	FSimpleMulticastDelegate OnPreExit;
	TSharedPtr<UE::AIAssistant::FCurrentConfig> CurrentConfig;
	TSharedPtr<SAIAssistantWebBrowser> Browser;
	TSharedPtr<UE::AIAssistant::FFakeWebApiEnvironment> Environment;
	TSharedPtr<UE::AIAssistant::FWebApplication> WebApplication;
	float LoadTimeoutInSeconds = 0.0f;

	/** Starts a page load as a navigation does: starts the page load timer, and records its timeout. */
	void StartPageLoad()
	{
		UE::AIAssistant::FWebBrowserSelectionTestAccessor::StartPageLoadTimer(*Browser);
		UE::AIAssistant::FWebBrowserSelectionTestAccessor::SetPageLoading(*Browser);
		LoadTimeoutInSeconds = UE::AIAssistant::FWebBrowserSelectionTestAccessor::GetPageLoadTimeoutSeconds(*Browser);
	}

	/** Expects the message that a page load timeout logs. */
	void ExpectTimeoutMessage()
	{
		AddExpectedMessage(
			TEXT("Load timed out"),
			EAutomationExpectedMessageFlags::MatchType::Contains,
			1,
			false);
	}

	/** Ticks the page load timer in frames of FrameSeconds until it stops or Seconds have passed. Returns whether it is still ticking. */
	bool TickPageLoadTimerFor(float Seconds, float FrameSeconds)
	{
		for (float ElapsedSeconds = 0.0f; ElapsedSeconds < Seconds; ElapsedSeconds += FrameSeconds)
		{
			if (!UE::AIAssistant::FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, FrameSeconds))
			{
				return false;
			}
		}
		return true;
	}
END_DEFINE_SPEC(FAIAssistantWebBrowserPageLoadTimerSpec)

void FAIAssistantWebBrowserPageLoadTimerSpec::Define()
{
	using namespace UE::AIAssistant;

	BeforeEach([this]()
	{
		FCurrentConfig::FConstructorArgs ConstructorArgs;
		ConstructorArgs.OnPreExit = &OnPreExit;
		CurrentConfig = MakeShared<FCurrentConfig>(ConstructorArgs);
		Browser = MakeShared<SAIAssistantWebBrowser>();
		FWebBrowserSelectionTestAccessor::SetCurrentConfig(*Browser, CurrentConfig);
		Environment = MakeShared<FFakeWebApiEnvironment>();
		WebApplication = MakeFakeWebApiApplication(*Browser, Environment.ToSharedRef());
		FWebBrowserSelectionTestAccessor::InstallWebApplication(*Browser, WebApplication);
	});
	AfterEach([this]()
	{
		OnPreExit.Broadcast();
		Browser.Reset();
		WebApplication.Reset();
		Environment.Reset();
		CurrentConfig.Reset();
		OnPreExit.Clear();
	});

	Describe(TEXT("The page load timer"), [this]()
	{
		It(TEXT("does not count a game thread stall longer than the timeout as load time"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			StartPageLoad();
			TestTrue(TEXT("the first frame after the stall keeps the timer ticking"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, LoadTimeoutInSeconds * 2.0f));
			TestEqual(TEXT("the page is still loading"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loading")));
			TestTrue(TEXT("the timer is still running"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser));
		});

		It(TEXT("fails the load when the page does not finish loading within the timeout"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			ExpectTimeoutMessage();
			StartPageLoad();
			TestFalse(TEXT("the timer stops at the timeout"), TickPageLoadTimerFor(LoadTimeoutInSeconds + 1.0f, 0.1f));
			TestEqual(TEXT("the load failed"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Error")));
			TestFalse(TEXT("the timer is not running"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser));
		});

		It(TEXT("does not log an error when a page load times out"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			// No message is expected here, so an error logged by the timeout fails this spec.
			StartPageLoad();
			TickPageLoadTimerFor(LoadTimeoutInSeconds + 1.0f, 0.1f);
			TestEqual(
				TEXT("the page load failed"),
				FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser),
				FString(TEXT("Error")));
		});

		It(TEXT("keeps running after the page loads until the assistant reports ready"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			TestEqual(TEXT("the page is loaded"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded")));
			TestTrue(TEXT("the timer is still running"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser));
			TestTrue(TEXT("a frame keeps the timer ticking"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, 0.1f));
		});

		It(TEXT("makes no web API call to a page outside main_url, and fails its load at the timeout"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			AddExpectedMessage(TEXT("so the editor does not connect it to the assistant"), EAutomationExpectedMessageFlags::MatchType::Contains, 1, false);
			ExpectTimeoutMessage();
			AddExpectedMessage(TEXT("did not report ready"), EAutomationExpectedMessageFlags::MatchType::Contains, 1, false);
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed, TEXT("https://elsewhere.example/page"));
			TestFalse(TEXT("the editor creates no web API for the page"), Environment->WebApi.IsValid());
			TestFalse(TEXT("the timer stops at the timeout"), TickPageLoadTimerFor(LoadTimeoutInSeconds + 1.0f, 0.1f));
			TestEqual(TEXT("the load failed"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Error")));
		});

		It(TEXT("restarts for a page outside main_url that replaced the ready assistant without a navigation, and fails its load at the timeout"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
			{
				return;
			}
			if (!CompleteAssistantHandshake(*this, *Environment->WebApi))
			{
				return;
			}
			FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, 0.1f);
			if (!TestFalse(TEXT("the ready assistant stopped the timer"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser)))
			{
				return;
			}

			AddExpectedMessage(TEXT("so the editor does not connect it to the assistant"), EAutomationExpectedMessageFlags::MatchType::Contains, 1, false);
			ExpectTimeoutMessage();
			AddExpectedMessage(TEXT("did not report ready"), EAutomationExpectedMessageFlags::MatchType::Contains, 1, false);
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed, TEXT("https://elsewhere.example/page"));
			TestTrue(TEXT("the timer runs again"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser));
			TestFalse(TEXT("the timer stops at the timeout"), TickPageLoadTimerFor(LoadTimeoutInSeconds + 1.0f, 0.1f));
			TestEqual(TEXT("the load failed"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Error")));
		});

		It(TEXT("checks a page against the agent bridge's main_url, which the panel loads while the bridge is on"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			FConfig BridgeConfig;
			BridgeConfig.MainUrl = TEXT("https://assistant.example/embed");
			FWebBrowserSelectionTestAccessor::SetAgentProcessBridgeConfig(*Browser, MakeShared<const FConfig>(BridgeConfig));
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed, BridgeConfig.MainUrl);
			if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
			{
				return;
			}
			TestEqual(TEXT("the editor asks the page whether it is available"), Environment->WebApi->FindExecutedAsyncFunctions(TEXT(""), FFakeWebApi::GetWebApiAvailableFunction()).Num(), 1);
		});

		// Public builds load FConfig::DefaultMainUrl. It ends in a slash, so IsMainPageUrl accepts only paths below it.
		// The bridge configuration supplies main_url, because FCurrentConfig reads the machine's AIAssistant.json.
		const auto ConnectsDefaultMainUrlPage = [this](const TCHAR* PageName, const FString& PageUrl)
		{
			It(FString::Printf(TEXT("connects the default main_url's page at %s"), PageName), [this, PageUrl]()
			{
				if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
				{
					return;
				}
				FConfig BridgeConfig;
				BridgeConfig.MainUrl = FConfig::DefaultMainUrl;
				FWebBrowserSelectionTestAccessor::SetAgentProcessBridgeConfig(*Browser, MakeShared<const FConfig>(BridgeConfig));
				StartPageLoad();
				FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed, PageUrl);
				if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
				{
					return;
				}
				TestEqual(TEXT("the editor asks the page whether it is available"), Environment->WebApi->FindExecutedAsyncFunctions(TEXT(""), FFakeWebApi::GetWebApiAvailableFunction()).Num(), 1);
			});
		};
		ConnectsDefaultMainUrlPage(TEXT("main_url"), FConfig::DefaultMainUrl);
		ConnectsDefaultMainUrlPage(TEXT("main_url without its trailing slash"), FConfig::DefaultMainUrl.LeftChop(1));
		ConnectsDefaultMainUrlPage(TEXT("a route"), FConfig::DefaultMainUrl + TEXT("unreal-engine"));
		ConnectsDefaultMainUrlPage(TEXT("a conversation with a query and a fragment"), FConfig::DefaultMainUrl + TEXT("fortnite/conversations/01m76698ntm542j2rrs8ty6vk7?x=1#frag"));
		ConnectsDefaultMainUrlPage(TEXT("the sign-in route with an encoded destination"), FConfig::DefaultMainUrl + TEXT("signin?destination=%2Fassistant%2Funreal-engine"));

		It(TEXT("fails the load of a page whose assistant does not report ready within the timeout"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			ExpectTimeoutMessage();
			AddExpectedMessage(TEXT("did not report ready"), EAutomationExpectedMessageFlags::MatchType::Contains, 1, false);
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			TestFalse(TEXT("the timer stops at the timeout"), TickPageLoadTimerFor(LoadTimeoutInSeconds + 1.0f, 0.1f));
			TestEqual(TEXT("the load failed"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Error")));
			TestEqual(TEXT("the web application is in its error state"), WebApplication->GetLoadState(), FWebApplication::ELoadState::Error);
		});

		It(TEXT("stops once the assistant reports ready"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
			{
				return;
			}
			if (!CompleteAssistantHandshake(*this, *Environment->WebApi))
			{
				return;
			}
			if (!TestEqual(TEXT("the web application completed its load"), WebApplication->GetLoadState(), FWebApplication::ELoadState::Complete))
			{
				return;
			}
			TestFalse(TEXT("the next frame stops the timer"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, 0.1f));
			TestFalse(TEXT("the timer is not running"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser));
			TestEqual(TEXT("the page stays loaded"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded")));
		});

		It(TEXT("stops without failing the load when the web application fails after the page loads"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			AddExpectedError(TEXT("JavaScript Execution Failed IsAvailable"), EAutomationExpectedErrorFlags::Contains, 1);
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
			{
				return;
			}
			const TArray<FFakeWebApi::FExecutedAsyncFunction> AvailabilityCalls = Environment->WebApi->FindExecutedAsyncFunctions(TEXT(""), FFakeWebApi::GetWebApiAvailableFunction());
			if (!TestEqual(TEXT("the load completion asks whether the page is available"), AvailabilityCalls.Num(), 1))
			{
				return;
			}
			Environment->WebApi->CompleteAsyncFunction(AvailabilityCalls[0], TEXT("\"unavailable\""), true);
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			if (!TestEqual(TEXT("the web application is in its error state"), WebApplication->GetLoadState(), FWebApplication::ELoadState::Error))
			{
				return;
			}
			TestFalse(TEXT("the next frame stops the timer"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, 0.1f));
			TestEqual(TEXT("the page stays loaded, for the Reconnect button to recover"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded")));
		});

		It(TEXT("stops without failing or reloading a bot check page, which waits for the user"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			StartPageLoad();
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
			{
				return;
			}
			const TArray<FFakeWebApi::FExecutedAsyncFunction> AvailabilityCalls = Environment->WebApi->FindExecutedAsyncFunctions(TEXT(""), FFakeWebApi::GetWebApiAvailableFunction());
			if (!TestEqual(TEXT("the load completion asks whether the page is available"), AvailabilityCalls.Num(), 1))
			{
				return;
			}
			FWebApiAvailability Challenge;
			Challenge.bIsChallenge = true;
			Environment->WebApi->CompleteAsyncFunction(AvailabilityCalls[0], Challenge.ToJson(false), false);
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			if (!TestEqual(TEXT("the web application waits for the check"), WebApplication->GetLoadState(), FWebApplication::ELoadState::AwaitingChallenge))
			{
				return;
			}
			TestFalse(TEXT("the next frame stops the timer"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, 0.1f));
			TestFalse(TEXT("the timer is not running"), FWebBrowserSelectionTestAccessor::IsPageLoadTimerRunning(*Browser));
			TestEqual(TEXT("the check stays loaded"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loaded")));
			TestEqual(TEXT("the check shows instead of the Reconnect view"), FWebBrowserSelectionTestAccessor::DescribeConnectionState(*Browser), FString(TEXT("Connected")));
		});

		It(TEXT("credits a frame with no more than its per-frame limit"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			ExpectTimeoutMessage();
			StartPageLoad();
			const float MaximumCreditedSeconds = FWebBrowserSelectionTestAccessor::GetMaximumCreditedPageLoadTickSeconds();
			const int32 FramesToTimeout = FMath::CeilToInt32(LoadTimeoutInSeconds / MaximumCreditedSeconds);
			for (int32 Frame = 0; Frame < FramesToTimeout - 1; ++Frame)
			{
				if (!TestTrue(TEXT("a stalled frame before the timeout keeps the timer ticking"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, LoadTimeoutInSeconds)))
				{
					return;
				}
			}
			TestFalse(TEXT("the stalled frame that reaches the timeout stops the timer"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, LoadTimeoutInSeconds));
		});

		It(TEXT("gives the reload after a timeout its whole timeout"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			ExpectTimeoutMessage();
			StartPageLoad();
			const float FirstLoadTimeoutInSeconds = LoadTimeoutInSeconds;
			if (!TestFalse(TEXT("the first load times out"), TickPageLoadTimerFor(FirstLoadTimeoutInSeconds + 1.0f, 0.1f)))
			{
				return;
			}
			// The reload's navigation starts the timer again.
			StartPageLoad();
			TestTrue(TEXT("the reload backs off to a longer timeout"), LoadTimeoutInSeconds > FirstLoadTimeoutInSeconds);
			TestTrue(TEXT("the reload's timer runs until just before its own timeout"), TickPageLoadTimerFor(LoadTimeoutInSeconds - 1.0f, 0.1f));
			TestEqual(TEXT("the reload is still loading"), FWebBrowserSelectionTestAccessor::DescribePageLoadState(*Browser), FString(TEXT("Loading")));
		});

		It(TEXT("gives the next navigation the initial timeout after the assistant reports ready"), [this]()
		{
			if (!TestTrue(TEXT("the browser has a web application"), WebApplication.IsValid()))
			{
				return;
			}
			StartPageLoad();
			const float InitialLoadTimeoutInSeconds = LoadTimeoutInSeconds;
			FWebBrowserSelectionTestAccessor::HandlePageLoadCompleted(*Browser, EWebBrowserDocumentState::Completed);
			if (!TestTrue(TEXT("the load completion reached the web API"), Environment->WebApi.IsValid()))
			{
				return;
			}
			if (!CompleteAssistantHandshake(*this, *Environment->WebApi))
			{
				return;
			}
			if (!TestFalse(TEXT("the next frame stops the timer"), FWebBrowserSelectionTestAccessor::TickPageLoadTimer(*Browser, 0.1f)))
			{
				return;
			}
			StartPageLoad();
			TestEqual(TEXT("the next navigation's timeout"), LoadTimeoutInSeconds, InitialLoadTimeoutInSeconds);
		});
	});
}

BEGIN_DEFINE_SPEC(FAIAssistantWebBrowserUserAgentSpec, "AIAssistant.Assistant.WebBrowser.UserAgent", AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantWebBrowserUserAgentSpec)

void FAIAssistantWebBrowserUserAgentSpec::Define()
{
	It(TEXT("names only UnrealEngine and the engine version in the editor's browsers, without the project or branch tags"), [this]()
	{
		const FEngineVersion& Engine = FEngineVersion::Current();
		TestEqual(
			TEXT("application"), FWebBrowserInitSettings().ProductVersion,
			FString::Printf(TEXT("UnrealEngine/%d.%d.%d"), Engine.GetMajor(), Engine.GetMinor(), Engine.GetPatch()));
	});
}

#endif
