// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantWebApi.h"

#include "AIAssistantEnum.h"
#include "AIAssistantJsonVariantSerializer.h"

#include "Async/Future.h"
#include "Containers/UnrealString.h"
#include "Misc/AssertionMacros.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"

#define UE_AIASSISTANT_WEB_API_PARENT_OBJECT_NAME TEXT("window")
#define UE_AIASSISTANT_WEB_API_CHILD_OBJECT_NAME TEXT("eda")

namespace UE::AIAssistant
{
	namespace
	{
		// Asset, Content Browser folder, or file on disk that the frontend asks the editor to show.
		struct FOnAssetOpenOptions : public FJsonSerializable
		{
			// Object path of the asset (the FSoftObjectPath string), the folder path, or the file path.
			FString FullPath;

			operator const FString&() const { return FullPath; }

			BEGIN_JSON_SERIALIZER
				JSON_SERIALIZE("fullPath", FullPath);
			END_JSON_SERIALIZER
		};

		// Argument of a host sign-in request. It carries nothing yet, but the frontend must pass
		// an object, because anything that does not parse as one unregisters the callback. Fields
		// a later frontend adds are ignored.
		struct FOnHostSignInRequestOptions : public FJsonSerializable
		{
			BEGIN_JSON_SERIALIZER
			END_JSON_SERIALIZER
		};

		// Assets the frontend asked the editor to describe.
		struct FOnAssetInfoRequestOptions : public FJsonSerializable
		{
			// Paths as written in the chips' unreal-asset: links.
			TArray<FString> FullPaths;

			BEGIN_JSON_SERIALIZER
				JSON_SERIALIZE_ARRAY("fullPaths", FullPaths);
			END_JSON_SERIALIZER
		};

		// Agent the user picked in the frontend's selector.
		struct FOnAgentSelectOptions : public FJsonSerializable
		{
			// ID of an entry in the last SetAvailableAgents call.
			FString Id;

			BEGIN_JSON_SERIALIZER
				JSON_SERIALIZE("id", Id);
			END_JSON_SERIALIZER
		};
	}

	void FMessageContent::Serialize(FJsonSerializerBase& Serializer, bool bFlatObject)
	{
		if (!bFlatObject)
		{
			Serializer.StartObject();
		}
		UE_JSON_SERIALIZE_ENUM_VARIANT_BEGIN("contentType", ContentType, "content", Content);
			UE_JSON_SERIALIZE_ENUM_VARIANT(EMessageContentType::Unknown, FUnknownMessageContent);
			UE_JSON_SERIALIZE_ENUM_VARIANT(EMessageContentType::Text, FTextMessageContent);
			UE_JSON_SERIALIZE_ENUM_VARIANT(EMessageContentType::ToolCall, FToolCallContent);
			UE_JSON_SERIALIZE_ENUM_VARIANT(EMessageContentType::ToolResponse, FToolResponseContent);
			UE_JSON_SERIALIZE_ENUM_VARIANT(EMessageContentType::Image, FImageMessageContent);
		UE_JSON_SERIALIZE_ENUM_VARIANT_END();
		JSON_SERIALIZE_WITHDEFAULT("visibleToUser", bVisibleToUser, true);
		if (!bFlatObject)
		{
			Serializer.EndObject();
		}
	}

	UE_ENUM_METADATA_DEFINE(EMessageRole, UE_AI_ASSISTANT_MESSAGE_ROLE_ENUM);
	UE_ENUM_METADATA_DEFINE(EMessageContentType, UE_AI_ASSISTANT_MESSAGE_CONTENT_TYPE_ENUM);
	UE_ENUM_METADATA_DEFINE(EPendingFileStatus, UE_AI_ASSISTANT_PENDING_FILE_STATUS_ENUM);
	UE_ENUM_METADATA_DEFINE(
		EAIAssistantConversationUpdateType, UE_AI_ASSISTANT_CONVERSATION_UPDATE_TYPE_ENUM);
	UE_ENUM_METADATA_DEFINE(
		EAIAssistantToolAccessPreference, UE_AI_ASSISTANT_TOOL_ACCESS_PREFERENCE_ENUM);

	const FString FWebApi::WebApiObjectName =
		UE_AIASSISTANT_WEB_API_PARENT_OBJECT_NAME TEXT(".")
		UE_AIASSISTANT_WEB_API_CHILD_OBJECT_NAME;
	const FString FWebApi::WebApiAvailableFunction = FString::Format(
		TEXT(R"js(
(
  async () => {
    const timeoutInMilliseconds = {0};
    const pollIntervalInMilliseconds = {1};
    const deadline = Date.now() + timeoutInMilliseconds;
    let hasEdaApi = false;
    let isChallenge = false;
    while (true) {
      hasEdaApi = Object.hasOwn({2}, '{3}');
      // Cloudflare's bot check page defines _cf_chl_opt.
      isChallenge = !hasEdaApi && '_cf_chl_opt' in window;
      if (hasEdaApi || isChallenge || Date.now() > deadline) break;
      await new Promise(resolve => setTimeout(resolve, pollIntervalInMilliseconds));
    }
    return { value: hasEdaApi, isChallenge: isChallenge };
  }
)
)js"),
		{
			2000, // Timeout in milliseconds.
			100, // Poll interval in milliseconds.
			UE_AIASSISTANT_WEB_API_PARENT_OBJECT_NAME,
			UE_AIASSISTANT_WEB_API_CHILD_OBJECT_NAME
		});

	const FString FWebApi::FunctionCallFormatTemplate = TEXT(R"js(
try {
  Promise.resolve({Function}({Arguments})).then(
    (result) => {
      {NotifyHandlerOfResult}
    },
    (error) => {
      {NotifyHandlerOfError}
    });
} catch (error) {
  {NotifyHandlerOfError}
}
)js");

	const FString FWebApi::FunctionCallbackFormatTemplate = TEXT(R"js(
(result) => {
  {NotifyHandlerOfResult}
}
)js");

	const FString FWebApi::ConvertErrorToString =
		TEXT(R"js(error instanceof Error ? error.toString() : error)js");

	FWebApi::FWebApi(
		IWebJavaScriptExecutor& JavaScriptExecutor,
		IWebJavaScriptDelegateBinder& JavaScriptDelegateBinder,
		FSimpleMulticastDelegate& UnbindDelegate) :
		WebJavaScriptExecutor(JavaScriptExecutor),
		WebJavaScriptDelegateBinder(JavaScriptDelegateBinder),
		WebJavaScriptResultDelegate(NewObject<UAIAssistantWebJavaScriptResultDelegate>())
	{
		WebJavaScriptResultDelegate->Bind(*this, UnbindDelegate);
	}

	FWebApi::~FWebApi()
	{
		// Unfortunately on shutdown the delegate can be garbage collected even though a strong
		// reference to it is held.
		if (WebJavaScriptResultDelegate.IsValid())
		{
			WebJavaScriptResultDelegate->Unbind();
		}
	}

	TFuture<TValueOrError<FWebApiAvailability, FString>> FWebApi::IsAvailable()
	{
		return ExecutionFunctionParseJson<FWebApiAvailability>(nullptr, *WebApiAvailableFunction);
	}

	TFuture<TValueOrError<FConversationId, FString>> FWebApi::AddMessageToConversation(
		const FAddMessageToConversationOptions& Options)
	{
		return ExecutionFunctionParseJson<FConversationId>(
			*WebApiObjectName, TEXT("addMessageToConversation"), Options);
	}

	TFuture<TValueOrError<void, FString>> FWebApi::CreateConversation(
		const FCreateConversationOptions& Options)
	{
		return ExecutionFunctionParseJson<void>(
			*WebApiObjectName, TEXT("createConversation"), Options);
	}

	TFuture<TValueOrError<void, FString>> FWebApi::SelectConversation(
		const FConversationId& ConversationId)
	{
		return ExecutionFunctionParseJson<void>(
			*WebApiObjectName, TEXT("selectConversation"), ConversationId);
	}

	TFuture<TValueOrError<FConversation, FString>> FWebApi::GetConversation(
		const TOptional<FConversationId>& ConversationId)
	{
		if (ConversationId.IsSet())
		{
			return ExecutionFunctionParseJson<FConversation>(
				*WebApiObjectName, TEXT("getConversation"), *ConversationId);
		}
		else
		{
			return ExecutionFunctionParseJson<FConversation>(
				*WebApiObjectName, TEXT("getConversation"), nullptr);
		}
	}

	TFuture<TValueOrError<FAgentEnvironmentHandle, FString>> FWebApi::AddAgentEnvironment(
		const FAgentEnvironment& AgentEnvironment)
	{
		return ExecutionFunctionParseJson<FAgentEnvironmentHandle>(
			*WebApiObjectName, TEXT("addAgentEnvironment"), AgentEnvironment);
	}

	void FWebApi::SetAgentEnvironment(const FAgentEnvironmentId& AgentEnvironmentId)
	{
		(void)ExecuteFunctionWithJsonArgument(
			*WebApiObjectName, TEXT("setAgentEnvironment"), AgentEnvironmentId);
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FWebApi::BypassSignInRequirement(bool bBypass)
	{
		(void)ExecuteFunction(
			*WebApiObjectName, TEXT("bypassSignInRequirement"),
			bBypass ? TEXT("true") : TEXT("false"));
	}
#endif

	void FWebApi::UpdateGlobalLocale(const FString& LocaleString)
	{
		(void)ExecuteFunction(
			*WebApiObjectName, TEXT("updateGlobalLocale"),
			*FString::Printf(TEXT("\"%s\""), *LocaleString));
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnConversationUpdate(
		FOnConversationUpdateCallback OnConversationUpdate)
	{
		return RegisterEventCallback<FConversationUpdateEvent>(
			TEXT("registerOnConversationUpdate"),
			[OnConversationUpdate = MoveTemp(OnConversationUpdate)](
				const FConversationUpdateEvent& Event) {
				return OnConversationUpdate(Event);
			});
	}

	void FWebApi::UnregisterOnConversationUpdate(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnConversationUpdate"), Handle);
	}

	void FWebApi::UpdatePendingFileList(const FUpdatePendingFileListOptions& Options)
	{
		(void)ExecuteFunctionWithJsonArgument(
			*WebApiObjectName, TEXT("updatePendingFileList"), Options);
	}

	void FWebApi::ConsumeDragAndDropPayload(const FDragAndDropPayload& Payload)
	{
		(void)ExecuteFunctionWithJsonArgument(
			*WebApiObjectName, TEXT("consumeDragAndDropPayload"), Payload);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnPendingFileDecision(
		FOnPendingFileDecisionCallback OnPendingFileDecision)
	{
		return RegisterEventCallback<FOnPendingFileDecisionOptions>(
			TEXT("registerOnPendingFileDecision"),
			[OnPendingFileDecision = MoveTemp(OnPendingFileDecision)](
				const FOnPendingFileDecisionOptions& Options) {
				OnPendingFileDecision(Options);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnPendingFileDecision(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnPendingFileDecision"), Handle);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnNotificationCounts(
		FOnNotificationCountsCallback OnNotificationCounts)
	{
		return RegisterEventCallback<FOnNotificationCountsOptions>(
			TEXT("registerOnNotificationCounts"),
			[OnNotificationCounts = MoveTemp(OnNotificationCounts)](
				const FOnNotificationCountsOptions& Options) {
				OnNotificationCounts(Options);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnNotificationCounts(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnNotificationCounts"), Handle);
	}

	void FWebApi::SetHostActive(bool bActive)
	{
		// A frontend without this function simply keeps counting every conversation as seen.
		ExecuteFunction(
			*WebApiObjectName, TEXT("setHostActive"), bActive ? TEXT("true") : TEXT("false"));
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnAssetOpen(FOnAssetOpenCallback OnAssetOpen)
	{
		return RegisterEventCallback<FOnAssetOpenOptions>(
			TEXT("registerOnAssetOpen"),
			[OnAssetOpen = MoveTemp(OnAssetOpen)](const FOnAssetOpenOptions& AssetPath) {
				OnAssetOpen(AssetPath);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnAssetOpen(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnAssetOpen"), Handle);
	}

	TFuture<TValueOrError<void, FString>> FWebApi::SetHostSignInState(const FHostSignInState& State)
	{
		return ExecutionFunctionParseJson<void>(
			*WebApiObjectName, TEXT("setHostSignInState"), State);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnHostSignInRequest(FOnHostSignInRequestCallback OnHostSignInRequest)
	{
		return RegisterEventCallback<FOnHostSignInRequestOptions>(
			TEXT("registerOnHostSignInRequest"),
			[OnHostSignInRequest = MoveTemp(OnHostSignInRequest)](
				const FOnHostSignInRequestOptions& UnusedOptions) {
				OnHostSignInRequest();
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnHostSignInRequest(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnHostSignInRequest"), Handle);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnFolderOpen(FOnPathLinkCallback OnFolderOpen)
	{
		return RegisterEventCallback<FOnAssetOpenOptions>(
			TEXT("registerOnFolderOpen"),
			[OnFolderOpen = MoveTemp(OnFolderOpen)](const FOnAssetOpenOptions& FolderPath) {
				OnFolderOpen(FolderPath);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnFolderOpen(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnFolderOpen"), Handle);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnFileOpen(FOnPathLinkCallback OnFileOpen)
	{
		return RegisterEventCallback<FOnAssetOpenOptions>(
			TEXT("registerOnFileOpen"),
			[OnFileOpen = MoveTemp(OnFileOpen)](const FOnAssetOpenOptions& FilePath) {
				OnFileOpen(FilePath);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnFileOpen(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnFileOpen"), Handle);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnAssetInfoRequest(FOnAssetInfoRequestCallback OnAssetInfoRequest)
	{
		return RegisterEventCallback<FOnAssetInfoRequestOptions>(
			TEXT("registerOnAssetInfoRequest"),
			[OnAssetInfoRequest = MoveTemp(OnAssetInfoRequest)](const FOnAssetInfoRequestOptions& Request) {
				OnAssetInfoRequest(Request.FullPaths);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnAssetInfoRequest(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnAssetInfoRequest"), Handle);
	}

	void FWebApi::SetAssetInfo(const FAssetInfoPayload& Payload)
	{
		(void)ExecuteFunctionWithJsonArgument(
			*WebApiObjectName, TEXT("setAssetInfo"), Payload);
	}

	void FWebApi::SetAvailableAgents(const FAvailableAgents& Agents)
	{
		ExecuteFunctionWithJsonArgument(
			*WebApiObjectName, TEXT("setAvailableAgents"), Agents);
	}

	TFuture<TValueOrError<FWebApi::FEventCallbackHandle, FString>>
		FWebApi::RegisterOnAgentSelect(FOnAgentSelectCallback OnAgentSelect)
	{
		return RegisterEventCallback<FOnAgentSelectOptions>(
			TEXT("registerOnAgentSelect"),
			[OnAgentSelect = MoveTemp(OnAgentSelect)](const FOnAgentSelectOptions& Options) {
				OnAgentSelect(Options.Id);
				return UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus::Continue;
			});
	}

	void FWebApi::UnregisterOnAgentSelect(const FEventCallbackHandle& Handle)
	{
		UnregisterEventCallback(TEXT("unregisterOnAgentSelect"), Handle);
	}

	void FWebApi::UnregisterEventCallback(
		const TCHAR* JsFunctionName,
		const FEventCallbackHandle& Handle)
	{
		auto& [HandlerId, CallbackHandle] = Handle;
		if (!WebJavaScriptResultDelegate.IsValid())
		{
			return;
		}
		(void)ExecuteFunction(
			*WebApiObjectName, JsFunctionName,
			*FString::Printf(TEXT("%s"), *CallbackHandle));
		WebJavaScriptResultDelegate->UnregisterResultHandler(HandlerId);
	}

	FString FWebApi::FormatFunctionCall(
		const TCHAR* InstanceName, const TCHAR* FunctionName, const TCHAR* Arguments,
		const FString& HandlerId) const
	{
		check(FunctionName);
		check(Arguments);
		auto Handlers = FormatResultAndErrorHandlers(HandlerId);
		FString Function =
			InstanceName && *InstanceName != '\0'
			? FString(InstanceName) + TEXT(".") + FunctionName
			: FunctionName;
		return FString::Format(
			*FunctionCallFormatTemplate,
			{
				{ TEXT("Function"), Function },
				{ TEXT("Arguments"), Arguments },
				{ TEXT("NotifyHandlerOfResult"), Handlers.Key },
				{ TEXT("NotifyHandlerOfError"), Handlers.Value },
			});
	}

	FString FWebApi::FormatFunctionCallback(const FString& HandlerId) const
	{
		auto Handlers = FormatResultAndErrorHandlers(HandlerId);
		return FString::Format(
			*FunctionCallbackFormatTemplate,
			FStringFormatNamedArguments {
				{ TEXT("NotifyHandlerOfResult"), Handlers.Key }
			});
	}

	TPair<FString, FString> FWebApi::FormatResultAndErrorHandlers(const FString& HandlerId) const
	{
		if (!HandlerId.IsEmpty())
		{
			FString HandlerFormat =
				WebJavaScriptResultDelegate->FormatJavaScriptHandler(HandlerId);
			return TPair<FString, FString>(
				FString::Format(*HandlerFormat, { TEXT("result"), TEXT("false") }),
				FString::Format(*HandlerFormat, { *ConvertErrorToString, TEXT("true") }));
		}
		return TPair<FString, FString>();
	}

	TFuture<UAIAssistantWebJavaScriptResultDelegate::FResult> FWebApi::ExecuteFunction(
		const TCHAR* InstanceName, const TCHAR* FunctionName, const TCHAR* Arguments)
	{
		if (!WebJavaScriptResultDelegate.IsValid())
		{
			return MakeFulfilledPromise<UAIAssistantWebJavaScriptResultDelegate::FResult>(
				UAIAssistantWebJavaScriptResultDelegate::CanceledError, true).GetFuture();
		}
		auto HandlerIdAndFuture = WebJavaScriptResultDelegate->RegisterResultHandlerForFuture();
		ExecuteAsyncFunction(InstanceName, FunctionName, Arguments, *HandlerIdAndFuture.Key);
		return MoveTemp(HandlerIdAndFuture.Value);
	}

	FString FWebApi::RegisterCallback(
		TFunction<UAIAssistantWebJavaScriptResultDelegate::EHandlerStatus(
			UAIAssistantWebJavaScriptResultDelegate::FResult)> Callback)
	{
		if (!WebJavaScriptResultDelegate.IsValid())
		{
			return FString();
		}
		return WebJavaScriptResultDelegate->RegisterResultHandlerForCallback(Callback);
	}

	void FWebApi::ExecuteAsyncFunction(
		const TCHAR* InstanceName, const TCHAR* FunctionName, const TCHAR* Arguments,
		const TCHAR* HandlerId)
	{
		WebJavaScriptExecutor.ExecuteJavaScript(
			FormatFunctionCall(InstanceName, FunctionName, Arguments, HandlerId));
	}

	void FWebApi::BindUObject(const FString& Name, UObject* Object, bool bIsPermanent)
	{
		WebJavaScriptDelegateBinder.BindUObject(Name, Object, bIsPermanent);
	}

	void FWebApi::UnbindUObject(const FString& Name, UObject* Object, bool bIsPermanent)
	{
		WebJavaScriptDelegateBinder.UnbindUObject(Name, Object, bIsPermanent);
		WebJavaScriptResultDelegate.Reset();
	}

}  // namespace UE::AIAssistant
