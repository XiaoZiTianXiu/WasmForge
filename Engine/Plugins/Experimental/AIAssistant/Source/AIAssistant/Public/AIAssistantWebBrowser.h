// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>

#include "Async/RecursiveMutex.h"
#include "Async/Future.h"
#include "Containers/UnrealString.h"
#include "Containers/Ticker.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "SWebBrowser.h"
#include "Widgets/Layout/SWidgetSwitcher.h"

#include "AIAssistantConversationTypes.h"
#include "AIAssistantWebHostServices.h"

//
// SAIAssistantWebBrowser
//
// See all NOTE_JAVASCRIPT_CPP_FUNCTIONS.
// A UObject can be bound to SWebBrowser.
// That will make that Object's UFUNCTIONs available for calling in JavaScript.
// They will be available as "window.ue.namespace.functionname".
// In our case, we may choose to bind the UAIAssistantSubsystem to this web browser, as 'aiassistantsubsystem'.
// So, for example, JavaScript would then be able to call - "window.ue.aiassistantsubsystem.executepythonscriptviajavascript(code)".
// IMPORTANT - Yes, it must be all lowercase, or the call will fail.
//


namespace UE::AIAssistant
{
	class FConversationNotifications;
	class FCurrentConfig;
	struct FConfig;
#if WITH_DEV_AUTOMATION_TESTS
	class FWebApi;
#endif
	class FAgentProcessHost;
	class FWebApplication;
	class FWebBrowserSelectionTestAccessor;

	// Where to load a URL.
	enum class EOpenBrowserMode
	{
		Embedded,  // Open in the Unreal embedded browser.
		System,    // Open in the system web browser.
	};
}


class SAIAssistantWebBrowser : public SCompoundWidget
{
private:
	class FJavaScriptBridge;

	enum class EConnectionState : uint8
	{
		Connected,
		Disconnected,
		Reconnecting,
	};

	friend class UE::AIAssistant::FWebBrowserSelectionTestAccessor;

	// Page load state.
	enum EPageLoadState
	{
		NotLoaded, // Browser is initialized but no pages have started loading.
		Loading,   // A page has started loading.
		Loaded,    // A page finished loading.
		Error,     // A page finished loading with a failure.
	};

	// Manages load timeout state.
	class FLoadTimeout
	{
	public:
		FLoadTimeout(
			float InitialLoadTimeoutInSeconds,
			int InMaximumAttempts = 5) :
			LoadTimeoutInSeconds(InitialLoadTimeoutInSeconds),
			MaximumAttempts(InMaximumAttempts)
		{
		}

		// Get the next timeout or the maximum value if all attempts have been used.
		float NextLoadTimeoutInSeconds()
		{
			float CurrentLoadTimeoutInSeconds = LoadTimeoutInSeconds;
			if (!HasUsedAllAttempts())
			{
				LoadTimeoutInSeconds =
					(LoadTimeoutInSeconds * 2) +
					// Jitter to avoid synchronized retries.
					FMath::RandRange(0.0f, 0.1f);
				Attempt++;
			}
			return CurrentLoadTimeoutInSeconds;
		}

		// Whether all attempts have been used.
		bool HasUsedAllAttempts() const { return Attempt >= MaximumAttempts; }

	private:
		// Initial load timeout in seconds.
		float LoadTimeoutInSeconds;
		// Sets the limit for the backoff timeout at which point the page will try to
		// reconnect at a fixed period.
		int MaximumAttempts;
		int Attempt = 0;
	};

public:
	using FOnConversationUpdated = TMulticastDelegate<void(const UE::AIAssistant::FConversationUpdateEvent&)>;
	using FOnConversationSelectionFailed = TMulticastDelegate<void(const UE::AIAssistant::FConversationId&, const FString&)>;
	using FOnConversationSelectionNeedsSignIn = TMulticastDelegate<void(const UE::AIAssistant::FConversationId&)>;
	using FOnConversationSelectionSucceeded = TMulticastDelegate<void(const UE::AIAssistant::FConversationId&)>;

	SLATE_BEGIN_ARGS(SAIAssistantWebBrowser) {}
		// This *must* be set to construct this widget.
		SLATE_ARGUMENT(TSharedPtr<UE::AIAssistant::FCurrentConfig>, CurrentConfig);
		SLATE_ARGUMENT(UE::AIAssistant::FWebHostServices, HostServices);
		// Optional. Receives the notification counts the frontend reports, and is reset when the
		// page or web application is replaced. While set, the widget tells the frontend whether
		// the editor is the active application.
		SLATE_ARGUMENT(
			TSharedPtr<UE::AIAssistant::FConversationNotifications>, ConversationNotifications);
	SLATE_END_ARGS()

	AIASSISTANT_API void Construct(const FArguments& InArgs);

	AIASSISTANT_API virtual ~SAIAssistantWebBrowser();

	/** Loads a URL.
	 * @param Url Url to load.
	 * @param Mode Where to open the URL.
	 */
	AIASSISTANT_API void LoadUrl(const FString& Url, UE::AIAssistant::EOpenBrowserMode Mode) const;

	// Treat all keys as handled by this widget when it has focus. This prevents hotkeys from firing when users chat with the assistant.
	AIASSISTANT_API virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	AIASSISTANT_API virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	// Accept asset drops so the user can drag assets into the chat panel. CEF does not
	// consume Slate-level drag-drop, so this widget sees the operation.
	AIASSISTANT_API virtual FReply OnDragOver(
		const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	AIASSISTANT_API virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;


	// High level conversation API.

	// Asynchronously create a new conversation.
	AIASSISTANT_API void CreateConversation();

	// Asynchronously select an existing conversation.
	AIASSISTANT_API void SelectConversation(const UE::AIAssistant::FConversationId& ConversationId);

	AIASSISTANT_API TFuture<TValueOrError<UE::AIAssistant::FConversation, FString>> GetConversation(const UE::AIAssistant::FConversationId& ConversationId) const;

	// Game thread only. When the web application is in its error state and a connection widget exists, reconnects as a
	// page load error does; the reconnect handler runs before this returns. Otherwise does nothing. A reconnect does not
	// always replace the web application (not while the application exits): OnWebApplicationReplaced reports one.
	AIASSISTANT_API void ReconnectIfWebApplicationFailed();

	// True when the connection state, not the page, is shown: the browser is reconnecting or disconnected, or its web
	// application failed. The widget shows a throbber while it reconnects, and a Reconnect button otherwise.
	AIASSISTANT_API bool IsShowingConnectionState() const;

	FOnConversationUpdated OnConversationUpdated;
	FOnConversationSelectionFailed OnConversationSelectionFailed;
	// Broadcast when the page rejects SelectConversation because the user has to sign in first. The browser then stops
	// retrying, keeps the conversation desired, and requests it again when a page that replaces this one has loaded.
	FOnConversationSelectionNeedsSignIn OnConversationSelectionNeedsSignIn;
	// Broadcast once when the latest SelectConversation succeeds: the web API selected the conversation and the route
	// change was sent to the page. It does not mean that the page has rendered it. A replaced (stale) selection is not
	// reported.
	FOnConversationSelectionSucceeded OnConversationSelectionSucceeded;
	// Broadcast on the game thread, after the lock is released, when a new web application instance replaces the
	// previous one. Not for the first instance. An unfinished SelectConversation stays desired and is retried on the new
	// instance; a finished one is not repeated.
	FSimpleMulticastDelegate OnWebApplicationReplaced;
	// Broadcast on the game thread when a main-frame navigation that the browser allows starts. The web application is
	// kept, but any previous page's agent channels close and its state is reset, so none of its turns still replies.
	FSimpleMulticastDelegate OnPageReplaced;

	// Add a message to the existing conversation.
	// If a new conversation is being currently being created, clear enqueued messages and
	// enqueue the specified message.
	AIASSISTANT_API void AddUserMessageToConversation(
		const FString& VisiblePrompt, const FString& HiddenContext = FString());

	// Get a reference to the current web application, if it's valid.
	// If the reference is not valid and the editor is not shutting down,
	// assert / check on if bCheckUsingWebApplicationIsCalled is true.
	// When the editor is shutting down UsingWebApplication will not be called.
	// Returns true iff UsingWebApplication was invoked.
	AIASSISTANT_API bool WithWebApplication(
		TFunction<void(TSharedRef<UE::AIAssistant::FWebApplication>)>&& UsingWebApplication,
		bool bCheckUsingWebApplicationIsCalled = true) const;

	// Game thread only. When the loaded page has an agent selector, switches it to the agent of the configuration
	// that was loaded last, or to the assistant service when that names none, without a reload, then tells the page.
	// Returns false, changing nothing, for a page without a selector, or a page outside the new main_url when it runs an
	// agent, which need a new browser instead.
	AIASSISTANT_API bool SwitchExternalAgentInPlace();

	// Game thread only. Sends a page with an agent selector the agents it can switch between.
	AIASSISTANT_API void UpdateAvailableAgents();

protected:
	// Makes WebApplication the one that this browser uses, and forwards its conversation updates. Resets the selection
	// attempt in flight. Broadcasts OnWebApplicationReplaced when it replaces another web application.
	AIASSISTANT_API void SetWebApplication(const TSharedPtr<UE::AIAssistant::FWebApplication>& WebApplication);
#if WITH_DEV_AUTOMATION_TESTS
	AIASSISTANT_API virtual void ScheduleConversationSelectionRetryForTesting(FTickerDelegate Retry, float RetryDelay);
	// Tests only, before Construct and once: makes a connection widget with a copy of Construct's connection state
	// binding and OnReconnect as its reconnect handler.
	AIASSISTANT_API void SetUpWebConnectionWidget(TFunction<void()>&& OnReconnect, bool bUseReconnectingTicker);
#endif

private:
	TSharedPtr<UE::AIAssistant::FWebApplication> CreateWebApplication();
	// The configuration whose agent the page runs now, or null while it runs the assistant service.
	TSharedPtr<const UE::AIAssistant::FConfig> GetAgentProcessBridgeConfig() const;
	// Whether the page at Url may use agents: it is under the bridge configuration's main_url.
	bool IsAgentProcessBridgePage(const FString& Url) const;
	// Creates a factory for the host of Config's agent on this browser's page.
	TFunction<TUniquePtr<UE::AIAssistant::FAgentProcessHost>()> MakeAgentProcessHostFactory(const UE::AIAssistant::FConfig& Config);
#if WITH_DEV_AUTOMATION_TESTS
	// Tests only, defined in AIAssistantWebBrowserTest.cpp: makes a web application as CreateWebApplication does, with
	// this browser's development options and host services, but on the web API that WebApiFactory makes.
	TSharedPtr<UE::AIAssistant::FWebApplication> CreateWebApplicationForTesting(TFunction<TSharedPtr<UE::AIAssistant::FWebApi>()>&& WebApiFactory);
#endif

	// Load the main page.
	void LoadMainUrl();

	// Handle a page load error. A timeout is the expected outcome while the page is unavailable,
	// such as a redirect to a login page that loads but never reports ready, so it is logged at
	// Display level; any other failure is logged as an error.
	void OnPageLoadError(bool bTimedOut = false);
	void HandlePageLoadError(EWebBrowserDocumentState DocumentState);
	// Handles document completion using PageUrl, the main frame's loaded URL, to authorize web API setup.
	void HandlePageLoadCompleted(EWebBrowserDocumentState DocumentState, const FString& PageUrl);
	// Applies the navigation policy. Returns true to block the navigation.
	bool HandleBeforeNavigation(const FString& Url, const FWebNavigationRequest& Request);

	// Initialize this object to its initial state.
	// This is used on construction and when reloading the page after the system has gone offline.
	void InitializeWebApplication();
	void HandleConversationUpdated(UE::AIAssistant::FWebApplication& WebApplication, const UE::AIAssistant::FConversationUpdateEvent& Event);
	void HandleNotificationCounts(UE::AIAssistant::FWebApplication& WebApplication, int32 UnreadConversationCount, int32 AttentionConversationCount);

	// Tell the web application whether the editor is the active application, from any thread.
	void TellHostActive(bool bActive);

	// As TellHostActive, with whether the editor is active read from Slate on the game thread.
	void TellCurrentHostActive();

	void HandleApplicationActivationChanged(bool bIsActive);

	// Whether the given instance is the one currently bound, as opposed to a replaced one.
	bool IsCurrentWebApplication(const UE::AIAssistant::FWebApplication& WebApplication) const;

	// Forget what the frontend reported, on the game thread, which the web view's callbacks
	// may not be on.
	void ResetNotificationsFrontendState();

	// Initialize the web application if it's not already initialized.
	void EnsureWebApplication();
	AIASSISTANT_API void ResetDesiredConversationSelectionAttempt();
	void TrySelectDesiredConversation();
	AIASSISTANT_API virtual bool RequestConversationSelection(const UE::AIAssistant::FConversationId& ConversationId, TFunction<void(bool, FString)> OnComplete);
	AIASSISTANT_API bool HandleDesiredConversationSelection(uint64 SelectionGeneration, bool bSucceeded, const FString& ErrorMessage);
	// Sends the route change, then broadcasts OnConversationSelectionSucceeded if SelectionGeneration is still current.
	void NavigateToSelectedConversation(uint64 SelectionGeneration, const UE::AIAssistant::FConversationId& ConversationId);
	AIASSISTANT_API virtual void NavigateToConversation(const UE::AIAssistant::FConversationId& ConversationId);
	AIASSISTANT_API static float GetConversationSelectionRetryDelay(int32 ConsecutiveFailures);
	AIASSISTANT_API static FString GetConversationRouteSegment(const UE::AIAssistant::FConversationId& ConversationId);

	// Start / restart the page load timer. It runs until the web application completes its load, so it also covers a
	// page that loads but whose assistant never reports ready.
	void StartPageLoadTimer();
	// One frame of the page load timer: stops it once the web application completes or fails its load, and fails the
	// page load once the credited time reaches the timeout. Returns whether the timer keeps ticking.
	bool TickPageLoadTimer(float DeltaTime);
	// Stop the page load timer.
	void StopPageLoadTimer();
	// Reset the page load timer.
	FLoadTimeout& ResetPageLoadTimer(bool bOnlyIfExpired = false);

	// Get the current connection state.
	EConnectionState GetConnectionState() const;
	// True when the web application is in its error state, in which it fails every request until it is replaced.
	bool IsWebApplicationFailed() const;

	// Widgets.
	TSharedPtr<SWebBrowser> WebBrowserWidget;
	TSharedPtr<FJavaScriptBridge> JavaScriptBridge;
	TSharedPtr<class SAIAssistantWebConnectionWidget> WebConnectionWidget;
	// Switches between web browser and connection widgets.
	TSharedPtr<SWidgetSwitcher> WebBrowserOrWebConnectionSwitcherWidget;

	// Configuration.
	TSharedPtr<UE::AIAssistant::FCurrentConfig> CurrentConfig;
	UE::AIAssistant::FWebHostServices HostServices;

	// May be null: the widget is constructed without one in tests, and every use is guarded.
	TSharedPtr<UE::AIAssistant::FConversationNotifications> ConversationNotifications;

	// Guards MaybeWebApplication and desired conversation selection state.
	mutable UE::FRecursiveMutex WebApplicationMutex;
	// Web application used by the widget.
	TSharedPtr<UE::AIAssistant::FWebApplication> MaybeWebApplication;
	// Navigation uses the bridge's configuration snapshot so later config reloads cannot remove
	// restrictions from a page that may use agents. Set while the page runs an agent, so a
	// switch to the assistant service in place lifts the restrictions.
	TSharedPtr<const UE::AIAssistant::FConfig> AgentProcessBridgeConfig;
	FDelegateHandle ConversationUpdatedDelegateHandle;
	FDelegateHandle NotificationCountsDelegateHandle;
	FDelegateHandle ApplicationActivationChangedHandle;
	TOptional<UE::AIAssistant::FConversationId> DesiredConversationId;
	uint64 DesiredConversationGeneration = 0;
	int32 DesiredConversationSelectionFailureCount = 0;
	bool bDesiredConversationSelectionPending = false;
	bool bDesiredConversationRetryScheduled = false;
	// Set when the page asks for a sign-in before it selects DesiredConversationId. Later load reports of that page
	// request nothing. After the user signs in from another browser, that page accepts the selection but still shows its
	// sign-in, and the page load that ends its own sign-in does not keep the selected conversation. The first load
	// report of the page that replaces it clears the flag and requests the conversation.
	bool bDesiredConversationWaitsForPageReplacement = false;

	// The embedded browser only runs when the game thread pumps it, so a frame that stalls the game thread gives the
	// page no time to load. A frame counts toward the page load timeout for at most this long.
	static constexpr float MaximumCreditedPageLoadTickSeconds = 1.0f;

	// Handle to the page load ticker.
	FTSTicker::FDelegateHandle PageLoadTickerHandle;
	TOptional<FLoadTimeout> PageLoadTimeout;
	// Timeout of the running page load timer, and the frame time credited to it so far.
	float PageLoadTimeoutSeconds = 0.0f;
	float PageLoadElapsedSeconds = 0.0f;

	// Page load state.
	std::atomic<EPageLoadState> PageLoadState = EPageLoadState::NotLoaded;
};
