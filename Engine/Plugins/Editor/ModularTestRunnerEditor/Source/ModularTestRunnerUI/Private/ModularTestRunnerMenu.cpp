// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunnerMenu.h"

#if WITH_MODULAR_TEST_RUNNER

#include "AIAssistantInstance.h"
#include "AsyncFunctionResult/AsyncFunctionResultFutureHandler.h"
#include "Containers/Ticker.h"
#include "Dom/JsonValue.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "ModularTestAIContext.h"
#include "ModularTestLog.h"
#include "SourceCodeNavigation.h"
#include "TestItems.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "ModularTestRunnerWindow"

namespace ModularTestRunnerMenu
{
	FString GetModeFlagsForContext(const EMTFTestContext Context)
	{
		if (EnumHasAnyFlags(Context, EMTFTestContext::Editor) || Context == EMTFTestContext::None)
		{
			return FString();
		}
		if (EnumHasAnyFlags(Context, EMTFTestContext::Commandlet))
		{
			return TEXT("-run=ModularTest");
		}
		if (EnumHasAllFlags(Context, EMTFTestContext::Server))
		{
			return TEXT("-server");
		}
		return TEXT("-game");
	}

	template<class TItem>
	bool CanNavigateToClass(const TSharedRef<TItem> Item)
	{
		return FSourceCodeNavigation::CanNavigateToClass(Item->GetClass());
	}

	template<class TItem>
	void OnNavigateToClass(const TSharedRef<TItem> Item)
	{
		FSourceCodeNavigation::NavigateToClass(Item->GetClass());
	}

	void CopyCliCommandToClipboard(const TSharedRef<FTestCaseItem> Test)
	{
		const FString Command =  FString::Format(
			TEXT("UnrealEditor-Cmd.exe {0} {1} -ModularTest.Run={2} -RenderOffScreen -NoSound -Unattended -log -ModularTest.Filter=\"{3}\""),
			{
				FPaths::GetProjectFilePath(),
				GetModeFlagsForContext(Test->GetContext()),
				Test->GetPluginName(),
				Test->GetDisplayName()
			});
		FPlatformApplicationMisc::ClipboardCopy(*Command);
	}

	void AddCopyNameEntry(FMenuBuilder& MenuBuilder, const TSharedRef<FTestItemBase>& Item)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CopyName", "Copy Name"),
			LOCTEXT("CopyNameTooltip", "Copy the name to the clipboard."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Item]()
			{
				FPlatformApplicationMisc::ClipboardCopy(*Item->GetDisplayName());
			})));
	}

	void AddCopyCliCommandEntry(FMenuBuilder& MenuBuilder, const TSharedRef<FTestCaseItem>& Item)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CopyCommand", "Copy command"),
			LOCTEXT("CopyCommandTooltip", "Copy the command to run this test in a terminal."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateStatic(&CopyCliCommandToClipboard, Item)));
	}

	FString ComposeHubRelaunchArgs(const FPluginItem& Plugin)
	{
		// The scope that discovered this plugin rides along, so startup enablement resolves it the same way.
		if (FApp::HasProjectName())
		{
			return FString::Printf(TEXT("\"%s\" -EnablePlugins=%s"), *FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()), *Plugin.GetPluginName());
		}

		return FString::Printf(TEXT("-EnablePlugins=%s"), *Plugin.GetPluginName());
	}

	void AddRelaunchEntries(FMenuBuilder& MenuBuilder, const TSharedRef<FPluginItem>& Plugin)
	{
		if (Plugin->GetLoadability() != EPluginLoadability::RelaunchWithChunk)
		{
			return;
		}

		MenuBuilder.AddMenuEntry(
			LOCTEXT("CopyRelaunchCommand", "Copy hub launch command"),
			LOCTEXT("CopyRelaunchCommandTooltip", "Copy a ModularTestHub command line that can load this plugin."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Plugin]()
			{
				FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("ModularTestHub.exe %s"), *ComposeHubRelaunchArgs(*Plugin)));
			})));
	}

	template<class TItem>
	void AddOpenInIdeEntry(FMenuBuilder& MenuBuilder, const TSharedRef<TItem>& Item)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("OpenInIDE", "Open in IDE"),
			LOCTEXT("OpenInIDETooltip", "Open the source file in the IDE."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateStatic(&OnNavigateToClass, Item),
				FCanExecuteAction::CreateStatic(&CanNavigateToClass, Item)));
	}

	// Shared between CreateConversation and SendTextMessage so a retried stage keeps the same deadline.
	struct FAskAIAssistantRequest
	{
		FText VisiblePrompt;
		FString HiddenContext;
		double DeadlineSeconds = 0.0;
	};

	constexpr double AskAIAssistantTimeoutSeconds = 30.0;
	constexpr float AskAIAssistantRetryIntervalSeconds = 0.5f;

	// SendTextMessage's implicit new-conversation path mis-routes later tool call responses to
	// whatever conversation was already open, so this uses Create-then-Send instead and retries
	// CreateConversation's transient "not loaded" failure rather than falling back to it (UE-387857
	// tracks a separate, narrower readiness race this doesn't close).
	//
	// FWebApplication::WebApplicationNotLoadedMessage is private to the AIAssistant module, so this
	// matches its stable text rather than the real constant.
	const FString WebApplicationNotLoadedErrorPhrase(TEXT("not loaded"));

	void SendAIAssistantMessage(const TSharedRef<FAskAIAssistantRequest>& Request, const FString& ConversationId)
	{
		UAsyncFunctionResultString* Result = UAIAssistantInstance::SendTextMessage(
			ConversationId, Request->VisiblePrompt.ToString(), Request->HiddenContext);
		if (!Result)
		{
			UE_LOGF(LogModularTest, Warning, "Ask AI Assistant: SendTextMessage returned null (assistant panel unavailable).");
			return;
		}

		TStrongObjectPtr<UAsyncFunctionResultString> StrongResult(Result);
		TStrongObjectPtr<UAsyncFunctionResultFutureHandler> Handler = UAsyncFunctionResultFutureHandler::Create(Result);

		Handler->GetValueAsJson().Next(
			[StrongResult, Handler](const TValueOrError<TSharedPtr<FJsonValue>, FString>& Value)
			{
				if (Value.HasError())
				{
					UE_LOGF(LogModularTest, Warning, "Ask AI Assistant: SendTextMessage failed: %ls", *Value.GetError());
				}
			});
	}

	void CreateAIAssistantConversation(const TSharedRef<FAskAIAssistantRequest>& Request)
	{
		UAsyncFunctionResultString* Result = UAIAssistantInstance::CreateConversation(FString(), FString());
		if (!Result)
		{
			UE_LOGF(LogModularTest, Warning, "Ask AI Assistant: CreateConversation returned null (assistant panel unavailable).");
			return;
		}

		TStrongObjectPtr<UAsyncFunctionResultString> StrongResult(Result);
		TStrongObjectPtr<UAsyncFunctionResultFutureHandler> Handler = UAsyncFunctionResultFutureHandler::Create(Result);

		Handler->GetValueAsJson().Next(
			[Request, StrongResult, Handler](const TValueOrError<TSharedPtr<FJsonValue>, FString>& Value)
			{
				if (Value.HasError())
				{
					if (!Value.GetError().Contains(WebApplicationNotLoadedErrorPhrase))
					{
						UE_LOGF(LogModularTest, Warning, "Ask AI Assistant: CreateConversation failed: %ls", *Value.GetError());
						return;
					}

					if (FPlatformTime::Seconds() >= Request->DeadlineSeconds)
					{
						UE_LOGF(LogModularTest, Warning, "Ask AI Assistant: timed out waiting for the assistant panel to become ready.");
						return;
					}

					FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
						[Request](float) -> bool
						{
							CreateAIAssistantConversation(Request);
							return false;
						}), AskAIAssistantRetryIntervalSeconds);
					return;
				}

				FString ConversationId;
				if (!Value.GetValue().IsValid() || !Value.GetValue()->TryGetString(ConversationId) || ConversationId.IsEmpty())
				{
					UE_LOGF(LogModularTest, Warning, "Ask AI Assistant: CreateConversation succeeded but returned an empty conversation id.");
					return;
				}

				SendAIAssistantMessage(Request, ConversationId);
			});
	}

	void SendAskAIAssistantMessage(const FText& VisiblePrompt, const FString& HiddenContext)
	{
		TSharedRef<FAskAIAssistantRequest> Request = MakeShared<FAskAIAssistantRequest>();
		Request->VisiblePrompt = VisiblePrompt;
		Request->HiddenContext = HiddenContext;
		Request->DeadlineSeconds = FPlatformTime::Seconds() + AskAIAssistantTimeoutSeconds;

		CreateAIAssistantConversation(Request);
	}

	void AddAskAIAssistantEntry(FMenuBuilder& MenuBuilder, const TSharedRef<FPluginItem>& Plugin)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("AskAIForPlugin", "Create test suite using AI Assistant..."),
			LOCTEXT("AskAIForPluginTooltip", "Open AI Assistant to create a new suite in this plugin."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Plugin]()
			{
				const FText Prompt = FText::Format(LOCTEXT("AskAIPluginPrompt", "Add a new suite to {0}"),
					{ FText::FromString(Plugin->GetDisplayName()) });
				const FString HiddenContext = ModularTestAIContext::BuildContextForNewSuite(*Plugin);
				SendAskAIAssistantMessage(Prompt, HiddenContext);
			})));
	}

	void AddAskAIAssistantEntry(FMenuBuilder& MenuBuilder, const TSharedRef<FSuiteItem>& Suite)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("AskAIForSuite", "Create test using AI Assistant..."),
			LOCTEXT("AskAIForSuiteTooltip", "Open AI Assistant to create a new test in this suite."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Suite]()
			{
				const FText Prompt = FText::Format(LOCTEXT("AskAISuitePrompt", "Add a new test to {0} in plugin {1}"),
					{ FText::FromString(Suite->GetDisplayName()), FText::FromString(Suite->GetPluginName()) });
				const FString HiddenContext = ModularTestAIContext::BuildContextForNewTest(*Suite);
				SendAskAIAssistantMessage(Prompt, HiddenContext);
			})));
	}

	struct FItemMenuBuilder : ITestItemVisitor
	{
		FItemMenuBuilder(const TArray<TSharedPtr<FTestItemBase>>& InMountableSelection, const FModularTestRunnerMenu::FOnMountPlugins& InOnMountPlugins, const TArray<TSharedPtr<FTestItemBase>>& InUnmountableSelection, const FModularTestRunnerMenu::FOnUnmountPlugins& InOnUnmountPlugins)
			: MountableSelection(InMountableSelection)
			, OnMountPlugins(InOnMountPlugins)
			, UnmountableSelection(InUnmountableSelection)
			, OnUnmountPlugins(InOnUnmountPlugins)
			, MenuBuilder(/*bShouldCloseAfterMenuSelection*/ true, nullptr)
		{
			MenuBuilder.BeginSection("ModularTestRunnerContextMenu", LOCTEXT("ContextMenuHeading", "Modular Test Framework"));
		}

		TArray<TSharedPtr<FTestItemBase>> MountableSelection;
		FModularTestRunnerMenu::FOnMountPlugins OnMountPlugins;
		TArray<TSharedPtr<FTestItemBase>> UnmountableSelection;
		FModularTestRunnerMenu::FOnUnmountPlugins OnUnmountPlugins;

		TSharedPtr<SWidget> CreateMenuWidget()
		{
			MenuBuilder.EndSection();
			return MenuBuilder.MakeWidget();
		}

		FMenuBuilder MenuBuilder;

		virtual void Visit(TSharedRef<FPluginItem> Plugin) override
		{
			if (MountableSelection.Num() > 0 && OnMountPlugins.IsBound())
			{
				bool bAllEntryRefsLocal = true;
				for (const TSharedPtr<FTestItemBase>& Selected : MountableSelection)
				{
					bAllEntryRefsLocal &= static_cast<const FPluginItem&>(*Selected).AreAllEntryRefsLocal();
				}

				FText MountLabel;
				if (MountableSelection.Num() == 1)
				{
					MountLabel = bAllEntryRefsLocal ? LOCTEXT("MountPlugin", "Mount") : LOCTEXT("ResolvePlugin", "Resolve (may download)");
				}
				else
				{
					const FText CountLabel = FText::AsNumber(MountableSelection.Num());
					MountLabel = bAllEntryRefsLocal
						? FText::Format(LOCTEXT("MountPlugins", "Mount {0} plugins"), CountLabel)
						: FText::Format(LOCTEXT("ResolvePlugins", "Resolve {0} plugins (may download)"), CountLabel);
				}

				MenuBuilder.AddMenuEntry(
					MountLabel,
					LOCTEXT("MountPluginTooltip", "Mount the selected plugins' test companions and discover their tests."),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([OnMount = OnMountPlugins, Selection = MountableSelection]()
					{
						OnMount.ExecuteIfBound(Selection);
					})));
			}

			if (UnmountableSelection.Num() > 0 && OnUnmountPlugins.IsBound())
			{
				const FText UnmountLabel = UnmountableSelection.Num() == 1
					? LOCTEXT("UnmountPlugin", "Unmount")
					: FText::Format(LOCTEXT("UnmountPlugins", "Unmount {0} plugins"), FText::AsNumber(UnmountableSelection.Num()));

				MenuBuilder.AddMenuEntry(
					UnmountLabel,
					LOCTEXT("UnmountPluginTooltip", "Unregister the selected plugins' tests and unmount their test companions."),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([OnUnmount = OnUnmountPlugins, Selection = UnmountableSelection]()
					{
						OnUnmount.ExecuteIfBound(Selection);
					})));
			}

			AddRelaunchEntries(MenuBuilder, Plugin);
			AddCopyNameEntry(MenuBuilder, Plugin);
			AddAskAIAssistantEntry(MenuBuilder, Plugin);
		}

		virtual void Visit(TSharedRef<FSuiteItem> Suite) override
		{
			AddCopyNameEntry(MenuBuilder, Suite);
			AddOpenInIdeEntry(MenuBuilder, Suite);
			AddAskAIAssistantEntry(MenuBuilder, Suite);
		}

		virtual void Visit(TSharedRef<FTestCaseItem> Test) override
		{
			AddCopyNameEntry(MenuBuilder, Test);
			AddOpenInIdeEntry(MenuBuilder, Test);
			AddCopyCliCommandEntry(MenuBuilder, Test);
		}
	};
}

TSharedPtr<SWidget> FModularTestRunnerMenu::BuildMenuForItem(const TSharedRef<FTestItemBase>& Item, const TArray<TSharedPtr<FTestItemBase>>& MountableSelection, const FOnMountPlugins& OnMountPlugins, const TArray<TSharedPtr<FTestItemBase>>& UnmountableSelection, const FOnUnmountPlugins& OnUnmountPlugins)
{
	ModularTestRunnerMenu::FItemMenuBuilder Visitor(MountableSelection, OnMountPlugins, UnmountableSelection, OnUnmountPlugins);
	Item->Accept(Visitor);
	return Visitor.CreateMenuWidget();
}

#undef LOCTEXT_NAMESPACE

#endif
