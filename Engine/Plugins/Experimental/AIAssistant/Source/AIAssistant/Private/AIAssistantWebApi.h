// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Async/Future.h"
#include "Delegates/Delegate.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/ValueOrError.h"
#include "Serialization/JsonSerializable.h"
#include "Serialization/JsonSerializerMacros.h"
#include "UObject/StrongObjectPtr.h"

#include "AIAssistantAgentSelection.h"
#include "AIAssistantAssetTypes.h"
#include "AIAssistantLog.h"
#include "AIAssistantAgentEnvironmentTypes.h"
#include "AIAssistantConversationTypes.h"
#include "AIAssistantStagingBackend.h"
#include "AIAssistantToolAccessPreference.h"
#include "AIAssistantWebJavaScriptDelegateBinder.h"
#include "AIAssistantWebJavaScriptExecutor.h"
#include "AIAssistantWebJavaScriptResultDelegate.h"

namespace UE::AIAssistant
{
	// Sign-in state of a host that owns the user's sign-in (see AIAssistantHostSignIn.h).
	struct FHostSignInState : public FJsonSerializable
	{
		// Whether the host has a signed-in account.
		bool bIsSignedIn = false;
		// Whether the host can start a sign-in now.
		bool bCanSignIn = false;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("isSignedIn", bIsSignedIn);
			JSON_SERIALIZE("canSignIn", bCanSignIn);
		END_JSON_SERIALIZER
	};

	// Interface for a subset of the Epic Developer Assistant API.

	// API to communicate with the web assistant.
	class FWebApi : private IWebJavaScriptDelegateBinder
	{
		friend class FWebApiAccessor;

	public:
		AIASSISTANT_API FWebApi(
			IWebJavaScriptExecutor& JavaScriptExecutor,
			IWebJavaScriptDelegateBinder& JavaScriptDelegateBinder,
			FSimpleMulticastDelegate& UnbindDelegate);

		// Prevent copy.
		FWebApi(const FWebApi&) = delete;
		FWebApi& operator=(const FWebApi&) = delete;

		AIASSISTANT_API virtual ~FWebApi();

		// Checks whether the loaded page runs the assistant. Resolves to the page's availability, or to an error
		// string when the script fails. FWebApiAvailability::bValue is set once the page exposes the eda API.
		// FWebApiAvailability::bIsChallenge is set when the page lacks it and looks like a bot check. When neither
		// is set, the page is not available.
		AIASSISTANT_API TFuture<TValueOrError<FWebApiAvailability, FString>> IsAvailable();

		// Add a message to a conversation.
		AIASSISTANT_API TFuture<TValueOrError<FConversationId, FString>> AddMessageToConversation(
			const FAddMessageToConversationOptions& Options);

		// Create a new conversation.
		AIASSISTANT_API TFuture<TValueOrError<void, FString>> CreateConversation(
			const FCreateConversationOptions& Options);

		// Select an existing conversation.
		AIASSISTANT_API TFuture<TValueOrError<void, FString>> SelectConversation(
			const FConversationId& ConversationId);

		// Get a conversation by ID.
		// If no ID is specified, the current conversation should be returned.
		AIASSISTANT_API virtual TFuture<TValueOrError<FConversation, FString>> GetConversation(
			const TOptional<FConversationId>& ConversationId);

		// Add an agent environment for the currently logged in user
		// returning the ID. If a matching environment already exists for the
		// user, this should return the existing environment (i.e upsert).
		AIASSISTANT_API TFuture<TValueOrError<FAgentEnvironmentHandle, FString>> AddAgentEnvironment(
			const FAgentEnvironment& AgentEnvironment);

		// Set agent environment for the conversational UI.
		AIASSISTANT_API void SetAgentEnvironment(const FAgentEnvironmentId& AgentEnvironmentId);

		// Bypass the assistant's sign-in requirement for this session.
		// The requirement must never be bypassed in production.
#if WITH_DEV_AUTOMATION_TESTS
		AIASSISTANT_API void BypassSignInRequirement(bool bBypass);
#endif

		// Update the global locale state.
		AIASSISTANT_API void UpdateGlobalLocale(const FString& LocaleString);

		// Opaque handle to data needed to unregister an event callback.
		using FEventCallbackHandle = TTuple<FString, FString>;

		using FOnConversationUpdateCallback =
			TFunction<UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus(FConversationUpdateEvent)>;

		// Register for conversation updates. To unregister the callback return
		// EHandlerStatus::Unregister or explicitly call UnregisterOnConversationUpdate.
		AIASSISTANT_API TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnConversationUpdate(
			FOnConversationUpdateCallback OnConversationUpdate);

		// Unregister conversation update callback using the CallbackRegistration returned from
		// RegisterOnConversationUpdate.
		AIASSISTANT_API void UnregisterOnConversationUpdate(const FEventCallbackHandle& Registration);

		// Update the list of pending files modified by tool calls for a conversation.
		// Called by the C++ backend after each tool call to report which files were modified.
		AIASSISTANT_API void UpdatePendingFileList(const FUpdatePendingFileListOptions& Options);

		// Send dropped assets to the frontend.
		void ConsumeDragAndDropPayload(const FDragAndDropPayload& Payload);

		using FOnPendingFileDecisionCallback = TFunction<void(FOnPendingFileDecisionOptions)>;

		// Register a callback for when the user approves or rejects pending file changes.
		AIASSISTANT_API TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnPendingFileDecision(
			FOnPendingFileDecisionCallback OnPendingFileDecision);

		// Unregister pending file decision callback using the handle returned from
		// RegisterOnPendingFileDecision.
		AIASSISTANT_API void UnregisterOnPendingFileDecision(const FEventCallbackHandle& Registration);

		using FOnNotificationCountsCallback = TFunction<void(FOnNotificationCountsOptions)>;

		// Register a callback for when the number of conversations with an unseen response, or
		// of conversations waiting on the user, changes. The frontend also reports the current
		// counts on registering.
		AIASSISTANT_API TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnNotificationCounts(
			FOnNotificationCountsCallback OnNotificationCounts);

		// Unregister notification counts callback using the handle returned from
		// RegisterOnNotificationCounts.
		AIASSISTANT_API void UnregisterOnNotificationCounts(const FEventCallbackHandle& Registration);

		// Tell the frontend whether the host application is the active one. A response that
		// finishes while it is not counts as unseen.
		AIASSISTANT_API void SetHostActive(bool bActive);

		using FOnAssetOpenCallback = TFunction<void(FString)>;

		// Register a callback for when the user opens an asset link in the chat. The
		// callback receives the asset's object path.
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnAssetOpen(
			FOnAssetOpenCallback OnAssetOpen);

		// Unregister asset-open callback.
		void UnregisterOnAssetOpen(const FEventCallbackHandle& Registration);

		// Replace the frontend's copy of the host's sign-in state. Only sent when the host owns
		// the user's sign-in.
		TFuture<TValueOrError<void, FString>> SetHostSignInState(const FHostSignInState& State);

		using FOnHostSignInRequestCallback = TFunction<void()>;

		// Register a callback for when the user asks the frontend to sign in, which the host
		// then does.
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnHostSignInRequest(
			FOnHostSignInRequestCallback OnHostSignInRequest);

		// Unregister host sign-in request callback.
		void UnregisterOnHostSignInRequest(const FEventCallbackHandle& Registration);

		using FOnPathLinkCallback = TFunction<void(FString)>;

		// Register a callback for when the user opens a folder link in the chat. The
		// callback receives the Content Browser folder path.
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnFolderOpen(
			FOnPathLinkCallback OnFolderOpen);

		// Unregister folder-open callback.
		void UnregisterOnFolderOpen(const FEventCallbackHandle& Registration);

		// Register a callback for when the user opens a file link in the chat. The
		// callback receives the absolute path on disk.
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnFileOpen(
			FOnPathLinkCallback OnFileOpen);

		// Unregister file-open callback.
		void UnregisterOnFileOpen(const FEventCallbackHandle& Registration);

		using FOnAssetInfoRequestCallback = TFunction<void(TArray<FString>)>;

		// Register a callback for when the frontend asks for the details of assets it shows as chips.
		// The host answers with SetAssetInfo.
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnAssetInfoRequest(
			FOnAssetInfoRequestCallback OnAssetInfoRequest);

		// Unregister asset-details callback.
		void UnregisterOnAssetInfoRequest(const FEventCallbackHandle& Registration);

		// Hand asset details to the frontend, answering its request for them.
		void SetAssetInfo(const FAssetInfoPayload& Payload);

		// Replace the frontend's agent selector. The frontend changes mode when the selected
		// agent changes, so call this after the host has switched.
		void SetAvailableAgents(const FAvailableAgents& Agents);

		using FOnAgentSelectCallback = TFunction<void(FString)>;

		// Register a callback for when the user picks an agent in the frontend. The callback
		// receives the agent's ID from SetAvailableAgents.
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterOnAgentSelect(
			FOnAgentSelectCallback OnAgentSelect);

		// Unregister agent-select callback.
		void UnregisterOnAgentSelect(const FEventCallbackHandle& Registration);

	protected:
		// Format a function call of a member with result handling.
		AIASSISTANT_API FString FormatFunctionCall(
			const TCHAR* InstanceName, const TCHAR* FunctionName,
			const TCHAR* Arguments = TEXT(""), const FString& HandlerId = FString()) const;

		// Format a function callback which calls a given handler ID with a result.
		AIASSISTANT_API FString FormatFunctionCallback(const FString& HandlerId) const;

		// Format JavaScript for result and error handler function calls.
		AIASSISTANT_API TPair<FString, FString> FormatResultAndErrorHandlers(const FString& HandlerId) const;

		// Execute a javascript function getting the result as a JSON encoded string.
		AIASSISTANT_API TFuture<UAIAssistantWebJavaScriptResultDelegate::FResult> ExecuteFunction(
			const TCHAR* InstanceName, const TCHAR* FunctionName,
			const TCHAR* Arguments = TEXT(""));

		// Register a callback with Javascript, allowing the given TFunction to be called multiple
		// times from Javascript. This is virtual so that the returned handler ID can be captured
		// in tests.
		AIASSISTANT_API virtual FString RegisterCallback(
			TFunction<UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus(
				UAIAssistantWebJavaScriptResultDelegate::FResult)> Callback);

		// Execute a javascript function handling the result with the specified handler.
		// NOTE: This is virtual so tests can capture the function, arguments and handler ID before
		// they're inserted into a script.
		AIASSISTANT_API virtual void ExecuteAsyncFunction(
			const TCHAR* InstanceName, const TCHAR* FunctionName, const TCHAR* Arguments,
			const TCHAR* HandlerId);

		// Execute a javascript function converting an argument to JSON.
		template<typename JsonSerializableArgType>
		TFuture<UAIAssistantWebJavaScriptResultDelegate::FResult> ExecuteFunctionWithJsonArgument(
			const TCHAR* InstanceName, const TCHAR* FunctionName,
			const JsonSerializableArgType& Argument)
		{
			return ExecuteFunction(InstanceName, FunctionName, *Argument.ToJson(false));
		}

		// Execute a javascript function converting an empty argument to JSON null.
		TFuture<UAIAssistantWebJavaScriptResultDelegate::FResult> ExecuteFunctionWithJsonArgument(
			const TCHAR* InstanceName, const TCHAR* FunctionName,
			std::nullptr_t NullPtr)
		{
			return ExecuteFunction(InstanceName, FunctionName, TEXT("null"));
		}

		// Create a promise and handler for the execution of a JavaScript function that optionally
		// parses a JSON result value.
		template<typename JsonSerializableReturnType>
		TTuple<
			TSharedPtr<TPromise<TValueOrError<JsonSerializableReturnType, FString>>>,
			TFunction<void(const TFuture<UAIAssistantWebJavaScriptResultDelegate::FResult>&)>>
			CreatePromiseAndHandlerForFunction()
		{
			auto Result =
				MakeShared<TPromise<TValueOrError<JsonSerializableReturnType, FString>>>();
			auto ResultHandler =
				[Result](
					const TFuture<UAIAssistantWebJavaScriptResultDelegate::FResult>&
					ExecutionResultFuture) mutable -> void
				{
					auto ExecutionResult = ExecutionResultFuture.Get();
					const FString& Json = ExecutionResult.Json;
					if (ExecutionResult.bJsonIsError)
					{
						Result->SetValue(MakeError(Json));
					}
					else
					{
						Result->SetValue(ParseJsonIfNotVoid<JsonSerializableReturnType>(Json));
					}
				};
			return MakeTuple(Result, MoveTemp(ResultHandler));
		}

		// Execute a function with no arguments optionally marshalling a return value from JSON or
		// setting an error.
		template<typename JsonSerializableReturnType>
		TFuture<TValueOrError<JsonSerializableReturnType, FString>>
			ExecutionFunctionParseJson(const TCHAR* InstanceName, const TCHAR* FunctionName)
		{
			auto ResultAndHandler = CreatePromiseAndHandlerForFunction<JsonSerializableReturnType>();
			ExecuteFunction(InstanceName, FunctionName).Then(MoveTemp(ResultAndHandler.Value));
			return ResultAndHandler.Key->GetFuture();
		}

		// Execute a function marshalling an argument to JSON and the return value from JSON or
		// setting an error.
		template<typename JsonSerializableReturnType, typename JsonSerializableArgType>
		TFuture<TValueOrError<JsonSerializableReturnType, FString>>
			ExecutionFunctionParseJson(
				const TCHAR* InstanceName,
				const TCHAR* FunctionName,
				const JsonSerializableArgType& Argument)
		{
			auto ResultAndHandler = CreatePromiseAndHandlerForFunction<JsonSerializableReturnType>();
			ExecuteFunctionWithJsonArgument(InstanceName, FunctionName, Argument).Then(
				MoveTemp(ResultAndHandler.Value));
			return ResultAndHandler.Key->GetFuture();
		}

		// Parse a JSON string if JsonSerializableReturnType is not void otherwise return an empty value.
		template<typename JsonSerializableReturnType>
		static TValueOrError<JsonSerializableReturnType, FString> ParseJsonIfNotVoid(const FString& Json)
		{
			JsonSerializableReturnType Parsed;
			if (!Parsed.FromJson(Json))
			{
				return MakeError(FString(TEXT("Failed to parse: ")) + Json);
			}
			return MakeValue(MoveTemp(Parsed));
		}

		// Overload that ignores the supplied JSON string and returns an empty value.
		template<>
		inline TValueOrError<void, FString> ParseJsonIfNotVoid(const FString& UnusedJson)
		{
			return MakeValue();
		}

		// Register a callback for a JavaScript event, parsing the result JSON into
		// OptionsType. InternalCallback returns EHandlerStatus to control whether
		// the callback remains registered.
		template<typename OptionsType>
		TFuture<TValueOrError<FEventCallbackHandle, FString>> RegisterEventCallback(
			const TCHAR* JsFunctionName,
			TFunction<UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus(
				const OptionsType&)> InternalCallback)
		{
			using FResult = UAIAssistantWebJavaScriptResultDelegate::FResult;
			FString HandlerId = RegisterCallback(
				[InternalCallback = MoveTemp(InternalCallback)](FResult Result) {
					OptionsType ParsedOptions;
					if (Result.bJsonIsError || !ParsedOptions.FromJson(Result.Json))
					{
						UE_LOGF(
							LogAIAssistant, Error,
							"Javascript Error running callback: %ls",
							*Result.Json);
						return UAIAssistantWebJavaScriptResultDelegate::
							EHandlerStatus::Unregister;
					}
					return InternalCallback(ParsedOptions);
				});

			TFuture<FResult> Future = ExecuteFunction(
				*WebApiObjectName, JsFunctionName,
				*FormatFunctionCallback(HandlerId));

			TWeakObjectPtr<UAIAssistantWebJavaScriptResultDelegate> WeakDelegate(
				WebJavaScriptResultDelegate.Get());

			return Future.Next(
				[HandlerId, WeakDelegate](const FResult& Result)
					-> TValueOrError<FEventCallbackHandle, FString>
				{
					if (Result.bJsonIsError)
					{
						// The JS registration failed; the handler will never fire.
						// Clean it up to avoid leaking it in the delegate's map.
						if (UAIAssistantWebJavaScriptResultDelegate* Delegate = WeakDelegate.Get())
						{
							Delegate->UnregisterResultHandler(HandlerId);
						}
						return MakeError(Result.Json);
					}
					return MakeValue(FEventCallbackHandle
						{
							HandlerId,
							Result.Json
						});
				});
		}

		// Unregister a previously registered event callback.
		AIASSISTANT_API void UnregisterEventCallback(
			const TCHAR* JsFunctionName, const FEventCallbackHandle& Handle);

	private:
		// Call the underlying binder.
		AIASSISTANT_API void BindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override;

		// Unbind from the underlying binder and remove the reference to
		// WebJavaScriptResultDelegate as it is likely being destroyed.
		AIASSISTANT_API void UnbindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override;

	protected:
		IWebJavaScriptExecutor& WebJavaScriptExecutor;
		IWebJavaScriptDelegateBinder& WebJavaScriptDelegateBinder;
		TStrongObjectPtr<UAIAssistantWebJavaScriptResultDelegate> WebJavaScriptResultDelegate;

	public:
		// Global receiver name shared with the agent process host's event dispatch.
		static AIASSISTANT_API const FString WebApiObjectName;

	protected:
		// JavaScript function that determines whether the web API is available.
		static AIASSISTANT_API const FString WebApiAvailableFunction;

	private:
		// FString::Format() template that requires:
		// * Function: Fully qualified name of the function to call.
		// * Arguments: String that contains the arguments to pass to the function.
		// * NotifyHandlerOfResult: JavaScript snippet that is called with "result" to handle
		//   the result of the function.
		// * NotifyHandlerOfError: JavaScript snippet that is called with "error" to handle
		//   a function error.
		static AIASSISTANT_API const FString FunctionCallFormatTemplate;
		static AIASSISTANT_API const FString FunctionCallbackFormatTemplate;

		// JavaScript that converts a variable called "error" into a string or returns the
		// original object.
		static AIASSISTANT_API const FString ConvertErrorToString;
	};
}
