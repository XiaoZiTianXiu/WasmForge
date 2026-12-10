// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Editor.h"
#include "IPythonScriptPlugin.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "PythonScriptTypes.h"
#include "Templates/SharedPointer.h"

#include "AIAssistantCurrentConfig.h"
#include "AIAssistantHostServices.h"
#include "AIAssistantLog.h"
#include "AIAssistantMessages.h"
#include "AIAssistantWebApplication.h"
#include "AIAssistantWebBrowser.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

// These tests create a real browser (SWebBrowser) and a real FWebApplication,
// loading the actual EDA frontend over the network.
//
// They are gated by GIsBuildMachine so they never register on build machines.
// These tests are to be run locally as a way to spot check sending and receiving
// messages and tool calls on the client against a real backend.

// Holds the browser widget, WebApplication, and config for E2E tests.
// Member declaration order matters: destruction happens in reverse order. OnPreExit
// must outlive Browser because FCurrentConfig holds a reference to it.
struct FE2ETestEnvironment : public TSharedFromThis<FE2ETestEnvironment>
{
	FAutomationTestBase& Spec;
	FSimpleMulticastDelegate OnPreExit;
	TSharedPtr<FWebApplication> WebApplication;
	TSharedPtr<SAIAssistantWebBrowser> Browser;
	FString LastAgentResponse;
	FString SendError;
	TArray<FString> ProcessedToolCallNames;

	explicit FE2ETestEnvironment(FAutomationTestBase& InSpec) : Spec(InSpec) {}

	bool Initialize()
	{
		FCurrentConfig::FConstructorArgs ConfigArgs;
		ConfigArgs.OnPreExit = &OnPreExit;
		TSharedPtr<FCurrentConfig> Config = MakeShared<FCurrentConfig>(ConfigArgs);

		Browser = SNew(SAIAssistantWebBrowser).CurrentConfig(Config).HostServices(CreateEditorWebApplicationHostServices());
		if (!Browser.IsValid())
		{
			return false;
		}

		Browser->WithWebApplication([this](TSharedRef<FWebApplication> InWebApplication)
		{
			WebApplication = InWebApplication;
		});
		TWeakPtr<FE2ETestEnvironment> WeakThis = AsShared();
		Browser->OnConversationUpdated.AddLambda([WeakThis](const FConversationUpdateEvent& Event)
		{
			TSharedPtr<FE2ETestEnvironment> This = WeakThis.Pin();
			if (!This.IsValid() || Event.UpdateType != EAIAssistantConversationUpdateType::MessagesUpdated)
			{
				return;
			}
			This->Browser->GetConversation(Event.ConversationId).Next([WeakThis](const TValueOrError<FConversation, FString>& Result)
			{
				TSharedPtr<FE2ETestEnvironment> PinnedThis = WeakThis.Pin();
				if (!PinnedThis.IsValid() || Result.HasError())
				{
					return;
				}
				PinnedThis->UpdateConversationSnapshot(Result.GetValue());
			});
		});
		return WebApplication.IsValid();
	}

	void UpdateConversationSnapshot(const FConversation& Conversation)
	{
		LastAgentResponse.Reset();
		ProcessedToolCallNames.Reset();
		for (const FMessage& Message : Conversation.Messages)
		{
			for (const FMessageContent& ContentItem : Message.MessageContent)
			{
				if (ContentItem.ContentType == EMessageContentType::ToolCall)
				{
					ProcessedToolCallNames.Add(ContentItem.Content.Get<FToolCallContent>().Name);
				}
				if (Message.MessageRole == EMessageRole::Agent && ContentItem.ContentType == EMessageContentType::Text)
				{
					LastAgentResponse = ContentItem.Content.Get<FTextMessageContent>().Text;
				}
			}
		}
	}

	// Queues latent commands that wait for the WebApplication to reach Complete state.
	void QueueWaitForReady()
	{
		TSharedPtr<FE2ETestEnvironment> Self = AsShared();
		LastAgentResponse.Reset();
		ProcessedToolCallNames.Reset();
		Spec.AddCommand(new FUntilCommand(
			[Self]()
			{
				return Self->WebApplication->GetLoadState() ==
					FWebApplication::ELoadState::Complete;
			},
			[Self]()
			{
				Self->Spec.AddError(
					TEXT("E2E: WebApplication did not reach Complete state"));
				return true;
			},
			60.0f));
	}

	// Queues latent commands that send a user message, wait for the agent to respond,
	// log the response, and verify the app remains healthy.
	void QueueSendMessageAndWaitForResponse(
		const FString& MessageText, double ResponseTimeoutSeconds)
	{
		TSharedPtr<FE2ETestEnvironment> Self = AsShared();

		// Send the user message.
		Spec.AddCommand(new FDelayedFunctionLatentCommand(
			[Self, MessageText]()
			{
				Self->SendError.Reset();
				FAddMessageToConversationOptions Options = CreateUserMessage(MessageText, TEXT(""));
				Options.NewConversation = true;
				Self->WebApplication->AddUserMessageToConversation(
					MoveTemp(Options)).Next([WeakSelf = TWeakPtr<FE2ETestEnvironment>(Self)](TValueOrError<FConversationId, FString> Result)
					{
						TSharedPtr<FE2ETestEnvironment> PinnedSelf = WeakSelf.Pin();
						if (PinnedSelf.IsValid() && Result.HasError())
						{
							PinnedSelf->SendError = Result.GetError();
						}
					});
			},
			0.0f));

		// Wait for the agent to respond.
		Spec.AddCommand(new FUntilCommand(
			[Self]()
			{
				return !Self->LastAgentResponse.IsEmpty() || !Self->SendError.IsEmpty();
			},
			[Self]()
			{
				Self->Spec.AddError(TEXT("E2E: Timed out waiting for agent response"));
				return true;
			},
			static_cast<float>(ResponseTimeoutSeconds)));

		// Log the response and verify the WebApplication is still healthy.
		Spec.AddCommand(new FDelayedFunctionLatentCommand(
			[Self]()
			{
				if (!Self->SendError.IsEmpty())
				{
					Self->Spec.AddError(FString::Printf(TEXT("E2E: Failed to send message: %s"), *Self->SendError));
					return;
				}
				FString Response = Self->LastAgentResponse;
				UE_LOGF(LogAIAssistant, Display,
					"E2E Agent Response: %ls", *Response);
				Self->Spec.AddInfo(FString::Printf(
					TEXT("Agent Response: %s"), *Response));

				(void)Self->Spec.TestFalse(
					TEXT("E2E_ResponseNotEmpty"),
					Response.IsEmpty());

				(void)Self->Spec.TestNotEqual(
					TEXT("E2E_StillHealthy"),
					Self->WebApplication->GetLoadState(),
					FWebApplication::ELoadState::Error);
			},
			0.0f));
	}

	// Register the DemoPythonToolset via the Python ToolsetRegistry API. Returns false
	// if Python is not available or registration fails.
	bool RegisterDemoPythonToolset()
	{
		if (!IPythonScriptPlugin::Get()->IsPythonAvailable())
		{
			return false;
		}

		FPythonCommandEx PythonCommand;
		PythonCommand.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
		PythonCommand.Command = TEXT(
			"exec('from toolset_registry.tests.demo_toolset import DemoPythonToolset') "
			"or unreal.ToolsetRegistry.register_toolset_class(DemoPythonToolset)");
		return IPythonScriptPlugin::Get()->ExecPythonCommandEx(PythonCommand);
	}

	// Unregister the DemoPythonToolset via the Python ToolsetRegistry API.
	void UnregisterDemoPythonToolset()
	{
		if (!IPythonScriptPlugin::Get()->IsPythonAvailable())
		{
			return;
		}

		FPythonCommandEx PythonCommand;
		PythonCommand.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
		PythonCommand.Command = TEXT(
			"exec('from toolset_registry.tests.demo_toolset import DemoPythonToolset') "
			"or unreal.ToolsetRegistry.unregister_toolset_class(DemoPythonToolset)");
		IPythonScriptPlugin::Get()->ExecPythonCommandEx(PythonCommand);
	}

	~FE2ETestEnvironment()
	{
		OnPreExit.Broadcast();
		Browser.Reset();
		WebApplication.Reset();
		UnregisterDemoPythonToolset();
	}
};

BEGIN_DEFINE_SPEC(
	FAIAssistantEndToEndTest, "AIAssistant.Assistant.EndToEnd",
	AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantEndToEndTest)

void FAIAssistantEndToEndTest::Define()
{
	// Never register these tests on build machines.
	if (GIsBuildMachine)
	{
		return;
	}

	// UE 5.9: they need a rendering process with a web browser; a headless (-nullrhi) run skips them.
	if (!FApp::CanEverRender())
	{
		return;
	}

	Describe(TEXT("SendMessage"), [this]
	{
		It(TEXT("should send a simple message without error"), [this]
		{
			TSharedPtr<FE2ETestEnvironment> Env =
				MakeShared<FE2ETestEnvironment>(*this);
			if (!TestTrue(TEXT("E2E_Initialize"), Env->Initialize()))
			{
				return;
			}
			Env->QueueWaitForReady();
			Env->QueueSendMessageAndWaitForResponse(TEXT("hi"), 30.0);
		});
	});

	Describe(TEXT("ToolCall"), [this]
	{
		It(TEXT("should trigger a tool call and remain healthy"), [this]
		{
			TSharedPtr<FE2ETestEnvironment> Env =
				MakeShared<FE2ETestEnvironment>(*this);
			if (!TestTrue(TEXT("E2E_Initialize"), Env->Initialize()))
			{
				return;
			}
			if (!TestTrue(TEXT("E2E_RegisterToolset"),
				Env->RegisterDemoPythonToolset()))
			{
				return;
			}

			Env->QueueWaitForReady();
			Env->QueueSendMessageAndWaitForResponse(
				TEXT("Please call the hello_world tool with "
						"msg set to 'E2E test'"),
				60.0);

			// Verify the hello_world tool was actually invoked.
			AddCommand(new FDelayedFunctionLatentCommand(
				[this, Env]()
				{
					(void)TestTrue(
						TEXT("E2E_ToolCallProcessed"),
						Env->ProcessedToolCallNames.Num() > 0);

					const TArray<FString>& ToolCallNames = Env->ProcessedToolCallNames;
					(void)TestTrue(
						TEXT("E2E_HelloWorldToolCalled"),
						ToolCallNames.FindLastByPredicate(
							[](const FString& ToolCall) {
								return ToolCall.Contains(TEXT("hello_world"));
							}) != INDEX_NONE);

					// Verify the tool output appeared in the agent
					// response. DemoPythonToolset.hello_world returns
					// "Hello, world! <msg> from demo toolset".
					FString Response = Env->LastAgentResponse;
					(void)TestTrue(
						TEXT("E2E_ResponseContainsToolOutput"),
						Response.Contains(TEXT("Hello, world!")));
				},
				0.0f));
		});
	});
}

#endif
