// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>

#include "Async/Future.h"
#include "Async/Mutex.h"
#include "Async/RecursiveMutex.h"
#include "Containers/Set.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "IWebBrowserWindow.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

#include "AIAssistantAssetTypes.h"
#include "AIAssistantConversationTypes.h"
#include "AIAssistantToolCallScheduler.h"
#include "AIAssistantWebHostServices.h"
#include "ToolsetRegistry/DelegateHandle.h"
#include "ToolsetRegistry/ToolCallContext.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

class SAIAssistantWebBrowser;

namespace UE::AIAssistant
{
	class FAgentProcessDelegateOwner;
	class FAgentProcessHost;
	struct FConfig;
	class FConversationReadyExecutor;
	class FSpyWebApplication;
	class FToolCallToolset;
	struct FAgentEnvironment;
	class FWebApi;
	class FProjectIdSubscription;
	class FUefnModeSubscription;
	class IHostSignIn;
	class IWebJavaScriptDelegateBinder;
	class IWebJavaScriptExecutor;
	// Assistant web application.
	class FWebApplication :
		public TSharedFromThis<FWebApplication, ESPMode::ThreadSafe>,
		public IToolCallSink
	{
	public:
		static constexpr float DefaultToolCallBlockingWindowSeconds = 5.0f;
		// Whether a tool call may be backgrounded when the EnableToolCallBackgrounding dev
		// option is absent or unusable. Flip to true to make backgrounding the default.
		static constexpr bool DefaultEnableToolCallBackgrounding = false;

		// Load state of the AI Assistant URL.
		enum class ELoadState
		{
			NotLoaded,
			Error,
			Complete,
			// The page is a bot check, which loads the URL again once it passes, by itself or with the user's help.
			AwaitingChallenge,
		};

		/**
		 * The conversation a call belongs to, or unset once the scheduler has dropped its
		 * record. A finished call still answers until its whole round is evicted, so this
		 * says who made a call, not whether it is still running - ask GetActiveToolCalls
		 * for that.
		 */
		AIASSISTANT_API TOptional<FString> FindToolCallConversation(
			const FString& ToolCallId) const;

		/** This conversation's calls that have not finished, in dispatch order. */
		AIASSISTANT_API TArray<FToolCallScheduler::FActiveToolCall> GetActiveToolCalls(
			const FString& ConversationId) const;

		/** Ask one call's tool to stop. Cooperative: a tool that never polls runs on. */
		AIASSISTANT_API void RequestCancelToolCall(const FString& ToolCallId);

		/**
		 * Send backgrounded tool call outcomes to a conversation as one message.
		 *
		 * @param ConversationId The conversation to report to.
		 * @param Outcomes The outcome messages' content, in the order the calls landed.
		 */
		void SendBackgroundedOutcomes(
			const FString& ConversationId, TArray<FMessageContent>&& Outcomes);

		/**
		 * Whether this conversation made this call and its tool is still running.
		 *
		 * Answers for a call the scheduler no longer has a record of, which is what a page
		 * reset leaves behind: the record goes, the tool does not. Without this such a call
		 * reads as one that never existed, and the agent is told to stop waiting for an
		 * outcome that is still coming.
		 *
		 * @param ConversationId The conversation asking. A call another one made reads as
		 *        absent, so one conversation cannot see another's work.
		 * @param ToolCallId The call to look up.
		 * @return True only when both match a tool that has not settled.
		 */
		AIASSISTANT_API bool HasRunningToolCall(
			const FString& ConversationId, const FString& ToolCallId) const;

		/**
		 * Whether a kept tool call result can actually be read back by id, which needs the
		 * tool that reads it to be offered to the agent rather than filtered out of its
		 * schema. False means a result has to travel in the message instead.
		 *
		 * Holding the toolset is taken as proof that it is the one the registry answers
		 * "ToolCalls" with, which rests on two things together: nothing ever withdraws this
		 * toolset, so its entry stays once registered, and the registry refuses to register
		 * another over a valid one at the same name. An application of its own is what keeps
		 * it valid, so for as long as this one holds it the entry is both present and
		 * unreplaceable. Withdrawing it anywhere would break that and leave this answering
		 * for a toolset the agent cannot reach. What holding it does not settle is whether
		 * its tools are offered to the agent, so that is what gets asked.
		 */
		bool CanFetchToolCallResults() const;

		/**
		 * Attach to the toolset that lets the agent manage its own running calls, which is
		 * shared with every other application on the same registry and registered with it
		 * on behalf of the first.
		 *
		 * Separate from construction because the toolset holds a weak pointer back here,
		 * which does not exist until this is owned by a shared reference. Does nothing when
		 * already attached.
		 */
		AIASSISTANT_API void RegisterToolCallToolset();

	public:
		// This *must* be constructed using MakeShared.
		virtual AIASSISTANT_API ~FWebApplication();

		// Fires once when this WebApplication is being destroyed.
		FSimpleMulticastDelegate OnShutdown;

		// Disable move and delete.
		FWebApplication(const FWebApplication&) = delete;
		FWebApplication& operator=(const FWebApplication&) = delete;
		FWebApplication(FWebApplication&&) = delete;
		FWebApplication& operator=(FWebApplication&&) = delete;

		using FOnConversationUpdated =
			TMulticastDelegate<void(FWebApplication&, const FConversationUpdateEvent&)>;

		// Fires on the game thread for each conversation update event received from the
		// frontend (e.g. Started, MessagesUpdated, Complete, Stopped). Mirrors the JavaScript
		// onConversationUpdate callback. Bind and unbind on the game thread.
		FOnConversationUpdated OnConversationUpdated;

		using FOnNotificationCounts =
			TMulticastDelegate<void(FWebApplication&, int32 /*UnreadCount*/, int32 /*AttentionCount*/)>;

		// Fires on the game thread when the frontend reports how many conversations have a
		// response the user has not seen and how many are waiting on the user. Mirrors the
		// JavaScript onNotificationCounts callback. Bind and unbind on the game thread.
		FOnNotificationCounts OnNotificationCounts;

		/**
		 * Tell the frontend whether the host application is the active one. The frontend counts
		 * a response that finishes while it is not as unseen. Remembered and sent again once the
		 * page has loaded, so it can be called before then. Call on the game thread.
		 *
		 * @param bActive Whether the host application is the active one.
		 */
		AIASSISTANT_API void SetHostActive(bool bActive);

		// Create a new conversation with no creation options.
		AIASSISTANT_API TFuture<TValueOrError<void, FString>> CreateConversation();

		// Create a new conversation. SystemPrompt / DevOptionsJson, when non-empty,
		// are applied to the new conversation. The returned future resolves when the
		// frontend's createConversation call completes; it does not carry the new
		// conversation's id, which can be learned from OnConversationUpdated.
		virtual AIASSISTANT_API TFuture<TValueOrError<void, FString>> CreateConversation(
			const FString& SystemPrompt,
			const FString& DevOptionsJson);

		// Select an existing conversation after the frontend is ready.
		AIASSISTANT_API TFuture<TValueOrError<void, FString>> SelectConversation(
			const FConversationId& ConversationId);

		// Retrieve the conversation with the given ID as a parsed FConversation.
		// If ConversationId is unset, the active conversation is used.
		virtual AIASSISTANT_API TFuture<TValueOrError<FConversation, FString>> GetConversation(
			const TOptional<FConversationId>& ConversationId = TOptional<FConversationId>());

		// Add a user message to the existing conversation.
		// Returned future resolves with the canonical conversation ID the message was added to.
		virtual AIASSISTANT_API TFuture<TValueOrError<FConversationId, FString>> AddUserMessageToConversation(
			FAddMessageToConversationOptions&& Options);

		// Add pending files modified by tool calls to the conversation.
		AIASSISTANT_API void UpdatePendingFileList(FUpdatePendingFileListOptions&& Options);

		// Send dropped assets to the frontend. Returns false without dispatching if the application is not loaded.
		AIASSISTANT_API bool DispatchAssetsDropped(TArrayView<const FAssistantAssetRef> Assets);

		// Should be called before navigation to a new webpage occurs.
		AIASSISTANT_API void OnBeforeNavigation(const FString& Url, const FWebNavigationRequest& Request);

		// Handles a completed page load. bIsAssistantPage permits web API setup for a page under main_url.
		// bAllowAgentProcessBridge controls agent host creation. Each bridge call also checks the current page.
		AIASSISTANT_API void OnPageLoadComplete(bool bAllowAgentProcessBridge = true, bool bIsAssistantPage = true);

		// Notify the application that a page load error occurred.
		AIASSISTANT_API void OnPageLoadError();

		// Get the load state of the application.
		// If the application enters ELoadState::Error a new instance of this object must be
		// created to use the application.
		AIASSISTANT_API ELoadState GetLoadState() const;

		// Whether the loaded page has an agent selector, so it can switch between the assistant
		// service and agents without a reload. Call on the game thread.
		AIASSISTANT_API bool SupportsAgentSelection() const;

		// Send the page the agents it can switch between, with the one this application runs
		// selected. Does nothing unless the page has an agent selector. Call on the game thread.
		AIASSISTANT_API void UpdateAvailableAgents();

		/**
		 * Switch the loaded page between the assistant service and an agent without reloading it.
		 * Call on the game thread, before UpdateAvailableAgents tells the page.
		 *
		 * @param BridgeConfig The configuration whose agent the page runs, or null for the service.
		 * @param CreateAgentProcessHost Creates a host for BridgeConfig. Used when no host exists.
		 *        An existing host closes its channels and runs BridgeConfig's agent instead.
		 *        Without a configuration, the host is destroyed, which closes its channels and
		 *        leaves the page object answering nothing.
		 * @param bBindCurrentPage Whether the loaded page may use agents, which only pages inside
		 *        main_url may. When false, no host is created until such a page loads.
		 */
		AIASSISTANT_API void SwitchAgentProcessHost(
			TSharedPtr<const FConfig> BridgeConfig,
			TFunction<TUniquePtr<FAgentProcessHost>()> CreateAgentProcessHost,
			bool bBindCurrentPage = true);

		friend class FAIAssistantWebApplicationAccessor;

	private:
		FWebApplication(TFunction<TSharedPtr<FWebApi>()>&& WebApiFactory, const FString& DevOptionsRawJson = FString());
		FWebApplication(TFunction<TSharedPtr<FWebApi>()>&& WebApiFactory, const FString& DevOptionsRawJson, FWebHostServices HostServices);
		static TSharedPtr<FWebApplication> Create(TFunction<TSharedPtr<FWebApi>()>&& WebApiFactory, const FString& DevOptionsRawJson, FWebHostServices HostServices);
		TUniquePtr<FAgentEnvironment> GetAgentEnvironment(bool bUseUefnMode);
		void ScheduleAgentEnvironmentUpdate();
		static TFunction<TSharedPtr<FWebApi>()> CreateWebApiFactory(IWebJavaScriptExecutor& JavaScriptExecutor, IWebJavaScriptDelegateBinder& JavaScriptDelegateBinder, FSimpleMulticastDelegate& UnbindDelegate);
		// Create a factory for agent process hosts, starting real child processes. Every host attaches to the browser
		// window's one page object, which AgentProcessDelegateOwner binds when the first host is made.
		static TFunction<TUniquePtr<FAgentProcessHost>()> CreateAgentProcessHostFactory(IWebJavaScriptExecutor& JavaScriptExecutor, FAgentProcessDelegateOwner& AgentProcessDelegateOwner, const FConfig& Config, FSimpleMulticastDelegate& UnbindDelegate, TFunction<TOptional<FString>()> FindEditorMcpServers);
		friend class ::SAIAssistantWebBrowser;
		friend class FSpyWebApplication;

		// Handle language / culture changed notification.
		void OnCultureChanged();

		// Update the agent environment exposed to the assistant.
		void TryUpdateAgentEnvironment(bool bUseUefnMode, bool bForce = false);

		// Check a result for an error, logging the error if one is present, setting the load state
		// to error and returning true. Returns false if the result does not have an error.
		template<typename ValueType>
		bool HandleErrorResult(const FString& HandlerContext, const TValueOrError<ValueType, FString>& Result);

		// Ensure state that needs to lazily initialized is initialized.
		void EnsureInitialized();

		// Register for conversation updates. Called when IsLoaded() becomes true.
		void RegisterForConversationUpdates();

		// The host's sign-in, or null while the host has no sign-in of its own.
		IHostSignIn* GetHostSignIn() const;

		// Send the host's sign-in state to the frontend and make sure the frontend can ask the
		// host to sign in. Does nothing when the host does not own the user's sign-in.
		void UpdateHostSignIn();

		// Register for sign-in requests from the frontend, unless registered or registering.
		void RegisterForHostSignInRequests();

		// Handle a sign-in request from the frontend.
		void OnHostSignInRequest();

		// The agent the host runs, or unset while the page runs the assistant service.
		TOptional<FExternalAgentLaunch> GetRunningAgent() const;

		// Create the agent host when a page that may use agents has loaded, the application has a
		// factory and no host exists yet.
		void UpdateAgentProcessBinding(bool bAllowAgentProcessBridge);

		// Get / create the web API.
		TSharedPtr<FWebApi> EnsureWebApi();

		// Ensure the web API is initialized and get a reference to it if possible.
		// Returns true if the function was executed, false if the web API was not available.
		//
		// NOTE: The provided reference to the web API is only valid within the current stack
		// frame. If the web API needs to be accessed later (e.g in a future continuation) it
		// should be requested again using this method.
		bool WithWebApi(TFunction<void(FWebApi&)>&& UsingWebApi);

		/**
		 * Invoke UsingWebApi with the WebApi when available; otherwise resolve Promise with a
		 * shutdown error. This wraps the common pattern of returning a TFuture-backed result
		 * that must fail cleanly when the application is not loaded.
		 * @param Promise Promise to fail with a shutdown error if the WebApi is unavailable.
		 * @param UsingWebApi Callable invoked with the WebApi reference if available.
		 */
		template<typename T>
		void WithWebApiOrFailPromise(
			const TSharedRef<TPromise<TValueOrError<T, FString>>>& Promise,
			TFunction<void(FWebApi&)>&& UsingWebApi);

		// Error message used when an operation fails because the web API is unavailable.
		static const FString WebApplicationShutDownMessage;

		// Error message used when an operation fails because the application has not
		// finished loading (distinct from having been shut down).
		static const FString WebApplicationNotLoadedMessage;

		// Use the web API when the conversation is ready.
		// IMPORTANT: See caveats in WithWebApi() documentation.
		// NOTE: It's possible that UsingWebApi is never called if ConversationReadyExecutor's
		// queue is flushed.
		void WithWebApiWhenConversationReady(
			TFunction<void(FWebApi&)>&& UsingWebApi);

		// Reset the conversation state.
		void ResetConversationState();

		// Resets load/conversation state without tearing down the WebApi.
		void ResetPageState();

		// Whether the assistant application has been loaded.
		bool IsLoaded() const;

	protected:
		AIASSISTANT_API FWebApplication();

		// Reset the application state.
		AIASSISTANT_API void ResetState(const TOptional<ELoadState>&& NewLoadState = TOptional<ELoadState>());

		// Get the toolset registry. This is virtual to allow overriding in tests.
		virtual AIASSISTANT_API UE::ToolsetRegistry::FToolsetRegistry& GetToolsetRegistry();

		// Handle updates to the conversation.
		AIASSISTANT_API TFuture<TValueOrError<void, FString>> OnConversationUpdate(const FConversationId& ConversationId);

		// Handle pending file decision (accept/reject) from the user.
		AIASSISTANT_API void OnPendingFileDecision(const FOnPendingFileDecisionOptions& Options);

		// Handle an asset-open request from the frontend.
		AIASSISTANT_API void OnAssetOpen(const FString& AssetPath);

		// Handle a folder-open request from the frontend.
		AIASSISTANT_API void OnFolderOpen(const FString& FolderPath);

		// Handle a file-open request from the frontend.
		AIASSISTANT_API void OnFileOpen(const FString& FilePath);

		// Handle a request from the frontend for the details of assets it shows as chips.
		AIASSISTANT_API void OnAssetInfoRequest(const TArray<FString>& AssetPaths);

		// Handle the user picking an agent in the frontend's selector.
		AIASSISTANT_API void OnAgentSelect(const FString& AgentId);

		// Handle stop generating notification from the frontend.
		AIASSISTANT_API void OnStopGenerating(const FConversationId& ConversationId);

		// Check whether a conversation has been cancelled by the user.
		AIASSISTANT_API bool IsConversationCancelled(const FString& ConversationId) const;

		// Process a message from the conversation.
		virtual AIASSISTANT_API bool ProcessMessage(const FMessage& Message, const FString& ConversationId);

		// Extract all tool call IDs from their responses in a set of messages and store
		// them in ProcessedToolCallIds.
		AIASSISTANT_API void TrackToolResponses(const TArray<FMessage>& Messages);

		/**
		 * Execute one tool call and post its response to the conversation.
		 *
		 * @param ToolCall The call to run. One with no id is rejected, because a call that
		 *        cannot be named cannot be answered.
		 * @param ConversationId The conversation the response is posted to.
		 * @param CancellationToken Polled by the tool to stop early. A null token - the
		 *        default - runs the call uncancellable, which is what a caller with no
		 *        scheduler record to signal should pass.
		 * @return Settles when the call is answered, which for a backgrounded call is
		 *         before its tool finishes.
		 */
		virtual AIASSISTANT_API TFuture<TValueOrError<void, FString>> ProcessToolCallContent(
			const FToolCallContent& ToolCall,
			const FString& ConversationId,
			UE::ToolsetRegistry::FToolCancellationToken CancellationToken = {});

		// Answer a tool call that outlasted its blocking window. The tool keeps running.
		void OnToolCallBackgrounded(
			const FString& ToolName, const FString& ToolCallId, const FString& ConversationId);

		// Report a finished tool call: its staging attribution, and either the answer or,
		// when the call was already answered as backgrounded, the outcome as context.
		void OnToolCallSettled(
			TUniquePtr<IToolCallScope> Scope,
			const FString& ToolName,
			const FString& ToolCallId,
			const FString& ConversationId,
			const TValueOrError<FString, FString>& ToolResult,
			bool bWasBackgrounded);

		// IToolCallSink.
		virtual AIASSISTANT_API void Dispatch(FToolCallRecord Record) override;
		virtual AIASSISTANT_API void Answer(FToolCallRecord Record) override;
		virtual AIASSISTANT_API void ReportOutcome(FToolCallRecord Record) override;

	private:
		// Handles deferring adding messages until a conversation is ready.
		TUniquePtr<FConversationReadyExecutor> ConversationReadyExecutor;
		// Used to construct the web API.
		const TFunction<TSharedPtr<FWebApi>()> CreateWebApi;
		// Raw JSON string for dev options passed to the agent environment.
		FString DevOptionsRawJson;
		// Read from the EnableToolCallBackgrounding dev option at construction. Off by
		// default: a tool call blocks until it finishes and is never answered early.
		bool bEnableToolCallBackgrounding = DefaultEnableToolCallBackgrounding;
		// Read from the ToolCallBlockingWindowSeconds dev option at construction. Unused
		// while bEnableToolCallBackgrounding is false.
		float ToolCallBlockingWindowSeconds = DefaultToolCallBlockingWindowSeconds;
		FWebHostServices HostServices;
		UE::FMutex InitializationMutex;
		// Subscription to a cvar that controls the mode of the assistant.
		TUniquePtr<FUefnModeSubscription> UefnModeSubscription;
		// Subscription to a cvar that carries the id of the host's open project.
		TUniquePtr<FProjectIdSubscription> ProjectIdSubscription;
		// Reference to the host's sign-in change notification delegate.
		UE::ToolsetRegistry::FDelegateHandleRaii HostSignInChangedHandle;
		// Reference to a culture change notification delegate.
		UE::ToolsetRegistry::FDelegateHandleRaii CultureChangeDelegateHandle;

		// Handle for conversation update registration.
		TOptional<TTuple<FString, FString>> OnConversationUpdateHandle;
		// Handle for notification counts registration.
		TOptional<TTuple<FString, FString>> OnNotificationCountsHandle;
		// Whether the host last said it is the active application. Unset until it says.
		TOptional<bool> HostActive;
		// Handle for pending file decision registration.
		TOptional<TTuple<FString, FString>> OnPendingFileDecisionHandle;
		// Handle for asset-open callback registration.
		TOptional<TTuple<FString, FString>> OnAssetOpenHandle;
		// Handle for host sign-in request callback registration.
		TOptional<TTuple<FString, FString>> OnHostSignInRequestHandle;
		// Whether a host sign-in request registration is in flight. Unlike the registrations
		// above, this one is attempted on every host sign-in change, not once per page.
		bool bRegisteringForHostSignInRequests = false;
		// Identifies the latest host sign-in request registration. A page reset changes it, so a
		// result that arrives from an earlier page, while the next page registers, is dropped.
		uint32 HostSignInRequestRegistrationId = 0;
		// Handle for folder-open callback registration.
		TOptional<TTuple<FString, FString>> OnFolderOpenHandle;
		// Handle for file-open callback registration.
		TOptional<TTuple<FString, FString>> OnFileOpenHandle;
		// Handle for asset-details callback registration.
		TOptional<TTuple<FString, FString>> OnAssetInfoRequestHandle;

		// Handle for agent-select callback registration. Set only while the page has an agent
		// selector, which is what lets an agent change switch the page in place.
		TOptional<TTuple<FString, FString>> OnAgentSelectHandle;
		// The set of message IDs that have been processed previously.
		TSet<FMessageId> ProcessedMessageIds;
		// Set of tool call IDs that have been processed.
		TSet<FString> ProcessedToolCallIds;
		// The conversation of each tool call whose tool is still running. A tool outlives the
		// page that started it, so this deliberately survives a page reset, where it is what
		// tells the abandon path that the tool will answer for itself. On a user's stop it
		// means the opposite: the answer is owed now, so the tool's own result does not go
		// to the conversation when it lands - it is kept for GetResult instead.
		//
		// The conversation is carried alongside because a reset takes the scheduler's records
		// with it, and this is then the only thing left that knows whose call an id was. The
		// ToolCalls tools answer only for their caller's conversation, so an id they cannot
		// place is one they must refuse.
		TMap<FString, FString> RunningToolCallConversations;
		// Tool calls already answered as aborted while their tool kept running. The tool's
		// own result arrives later and would be a second response to the same call, so it
		// is kept for GetResult rather than posted - and lost only when nothing is offered
		// that could read it back. An id is removed when that result lands, and for the same
		// reason as the map above this survives a page reset: the answer it is there to
		// suppress was already posted, and the tool outlives the page that asked for it.
		TSet<FString> AbortedToolCallIds;
		// Tool calls the agent asked to stop through ToolCalls.Cancel or CancelAll. A stop
		// means the tool's partial changes are kept rather than rolled back as a failure's
		// would be, and that has to hold however long the tool takes to notice. The
		// scheduler's record says the same thing while it lasts, but a page reset drains it,
		// so this is what carries the answer across one. An id is removed when the tool
		// settles; one whose tool never settles stays, as in AbortedToolCallIds.
		TSet<FString> AgentStoppedToolCallIds;
		// Tool calls their blocking window answered, so the tool is still out and will
		// report for itself. Kept here rather than read off the scheduler's record, because
		// a page reset inside the window drains that record before the window expires: the
		// window's answer would then look like the tool's own, and the call would be retired
		// while its tool was still running. An id is removed when the tool lands.
		TSet<FString> WindowAnsweredToolCallIds;
		// The toolset answering for this application's calls, shared with every other
		// application on the same registry. Held so this one can detach from it; once the
		// last application has, the toolset reads as invalid and the registry stops offering
		// it. It stays registered through all of that - CanFetchToolCallResults above and
		// the handover of kept results in AttachShared both depend on nothing withdrawing it.
		TSharedPtr<FToolCallToolset> ToolCallToolset;
		// True only while ResetPageState drains the scheduler. Drain forces every unfinished
		// call to Canceled, the state a user's stop also produces, so this is what keeps a
		// navigation from being reported to the agent as a stop.
		bool bDrainingForPageReset = false;
		// Owns every in-flight tool call. Game thread only, so it is not guarded.
		FToolCallScheduler ToolCallScheduler{this};
		// Set of conversation IDs that the user has cancelled via "Stop Generating".
		// Guarded by StateMutex.
		TSet<FString> CancelledConversationIds;
		// The current ID of each conversation a lookup by an earlier ID returned, keyed by
		// that earlier ID, so a stop by the earlier ID also reaches the current one.
		// Guarded by StateMutex.
		TMap<FString, FString> CurrentConversationIdsByEarlierId;

		// Guards:
		// * MaybeWebApi
		// * bAgentEnvironmentIsUefn
		// * bRequestedAgentEnvironmentIsUefn
		// * bPageLoaded
		// * bLoadedPageIsAssistantPage
		// * bApplicationAvailable
		// * LoadState
		// * PageStateGeneration
		// * CancelledConversationIds
		// * CurrentConversationIdsByEarlierId
		mutable UE::FRecursiveMutex StateMutex;

		// Interface for the assistant web application.
		TSharedPtr<FWebApi> MaybeWebApi;

		// Current agent environment mode if set.
		TOptional<bool> bAgentEnvironmentIsUefn;
		// Requested agent environment mode.
		bool bRequestedAgentEnvironmentIsUefn = false;

		// Whether a page load is complete.
		bool bPageLoaded = false;
		// Whether the loaded page is under main_url. Valid while bPageLoaded is true.
		bool bLoadedPageIsAssistantPage = false;
		// Whether the application is available on the loaded page.
		bool bApplicationAvailable = false;
		// State of the application.
		ELoadState LoadState = ELoadState::NotLoaded;
		// Advances with each page state reset, so a check that started before it is not taken for the current page.
		uint32 PageStateGeneration = 0;

		UE::ToolsetRegistry::FDelegateHandleRaii OnToolsetRegisteredCallbackHandle;
		FTSTicker::FDelegateHandle AgentEnvironmentUpdateTickerHandle;

		// Registration and sending an environment each advance the generation.
		// Only the matching generation's completion can release waiting messages.
		std::atomic<uint32> AgentEnvironmentUpdateGeneration = 0;

		// Owns all staging orchestration: per-conversation change tracking, tool-call
		// entry, and accept/revert handling. The concrete backend (sandbox or source
		// control) is chosen in EnsureInitialized() from the dev options.
		TSharedPtr<IAgentStagingBackend> StagingBackend;

		// Retain the host across page loads. OnBeforeNavigation() closes the previous page's
		// channels. Null while the page runs the assistant service. The browser calls
		// OnPageLoadComplete(), OnBeforeNavigation() and SwitchAgentProcessHost() on the game
		// thread, where the host runs, so neither mutex guards this member.
		TUniquePtr<FAgentProcessHost> AgentProcessHost;
	};
}
