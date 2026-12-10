// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistant.h"

#include "Async/Async.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/ConfigCacheIni.h"
#include "Slate/SceneViewport.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/StyleColors.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Templates/UnrealTemplate.h"

#include "AIAssistantCommands.h"
#include "AIAssistantConversationNotifications.h"
#include "AIAssistantCurrentConfig.h"
#include "AIAssistantExternalAgent.h"
#include "AIAssistantHostServices.h"
#include "AIAssistantInputProcessor.h"
#include "AIAssistantLog.h"
#include "AIAssistantNotificationOutputs.h"
#include "AIAssistantNotificationPresenter.h"
#include "AIAssistantNotificationSettings.h"
#include "AIAssistantSlateQuerier.h"
#include "AIAssistantStatusBarBadge.h"
#include "AIAssistantStyle.h"
#include "AIAssistantToolset.h"
#include "AIAssistantWebBrowser.h"
#include "AIAssistantFileLockManager.h"
#include "ToolsetRegistry/Private/ToolsetRegistry/EngineDelegatesCompatibility.h"

#define LOCTEXT_NAMESPACE "FAIAssistantModule"


//
// Statics
//


static const FName AIAssistantTabName("AIAssistant");

static TAutoConsoleVariable<bool> CVarAttentionBadgeAlongsideUnreadCount(
	TEXT("AIAssistant.AttentionBadge.AlongsideUnreadCount"),
	false,
	TEXT("When true, the \"Assistant\" button's needs-attention badge is drawn together with the ")
	TEXT("unread count instead of replacing it. The badge's position is chosen when a status bar ")
	TEXT("is created, so open a new window to see a change in layout."));

static TAutoConsoleVariable<bool> CVarAttentionButtonGlow(
	TEXT("AIAssistant.AttentionButtonGlow"),
	false,
	TEXT("Experimental. When true, the \"Assistant\" button pulses orange while a conversation needs ")
	TEXT("attention. The unread badge is unaffected."));

namespace
{
	// How often the taskbar badge is refreshed from the notification counts.
	constexpr float NotificationRefreshPeriodSeconds = 0.5f;

	// Pulse rate of the attention glow, and how far toward the tint color it reaches.
	constexpr float AttentionGlowRadiansPerSecond = 4.0f;
	constexpr float AttentionGlowTintStrength = 0.6f;

	// The brush attributes are polled every frame, so the names are built once.
	const FName UnreadBadgeBrushName(TEXT("AIAssistant.Badge.Unread"));
	const FName AttentionBadgeBrushName(TEXT("AIAssistant.Badge.Attention"));

	// Looks the brush up each time rather than holding a pointer, because status bars and
	// their attributes can outlive the style set.
	const FSlateBrush* FindAIAssistantBrush(FName BrushName)
	{
		const ISlateStyle* Style =
			FSlateStyleRegistry::FindSlateStyle(FAIAssistantStyle::GetStyleSetName());
		return Style ? Style->GetBrush(BrushName) : nullptr;
	}

	UE::AIAssistant::EAttentionBadgeStyle GetAttentionBadgeStyle()
	{
		return CVarAttentionBadgeAlongsideUnreadCount.GetValueOnGameThread()
			? UE::AIAssistant::EAttentionBadgeStyle::AlongsideUnreadCount
			: UE::AIAssistant::EAttentionBadgeStyle::ReplacesUnreadCount;
	}

	UE::AIAssistant::FStatusBarBadgeState ResolveBadgeState(
		const TWeakPtr<UE::AIAssistant::FConversationNotifications>& WeakNotifications)
	{
		const TSharedPtr<UE::AIAssistant::FConversationNotifications> Notifications =
			WeakNotifications.Pin();
		if (!Notifications.IsValid())
		{
			return UE::AIAssistant::FStatusBarBadgeState();
		}
		return UE::AIAssistant::ResolveStatusBarBadgeState(
			Notifications->GetUnreadConversationCount(),
			Notifications->GetAttentionConversationCount(),
			GetAttentionBadgeStyle());
	}

	constexpr int32 UnreadBadgeFontSize = 9;
	// Size of the spot both badges occupy, which the unread badge fills.
	constexpr float BadgeSlotSize = 16.0f;

	// The badges that lead the Assistant button. Collapses with no badge showing, so the label then
	// sits at the button's leading edge. The unread badge fills the slot and the attention badge
	// is centered in it, replacing the unread badge unless bAttentionBesideCount is set. One per
	// status bar, since a widget can live in only one. The attributes hold the notifications
	// weakly, because status bars can outlive this module.
	TSharedRef<SWidget> MakeAskAIBadgeWidget(
		const TWeakPtr<UE::AIAssistant::FConversationNotifications>& WeakNotifications,
		bool bAttentionBesideCount)
	{
		const FSlateFontInfo CountFont =
			FCoreStyle::GetDefaultFontStyle("Bold", UnreadBadgeFontSize);

		return SNew(SBox)
			.WidthOverride(BadgeSlotSize)
			.HeightOverride(BadgeSlotSize)
			.Visibility_Lambda(
				[WeakNotifications]() -> EVisibility
				{
					const UE::AIAssistant::FStatusBarBadgeState State =
						ResolveBadgeState(WeakNotifications);
					return (State.bShowUnreadCount || State.bShowAttention)
						? EVisibility::HitTestInvisible : EVisibility::Collapsed;
				})
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SOverlay)
					.Visibility_Lambda(
						[WeakNotifications]() -> EVisibility
						{
							return ResolveBadgeState(WeakNotifications).bShowUnreadCount
								? EVisibility::HitTestInvisible : EVisibility::Collapsed;
						})
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image_Lambda(
							[]() -> const FSlateBrush*
							{
								return FindAIAssistantBrush(UnreadBadgeBrushName);
							})
					]
					+ SOverlay::Slot()
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Font(CountFont)
						.ColorAndOpacity(FStyleColors::ForegroundInverted)
						.Text_Lambda(
							[WeakNotifications]() -> FText
							{
								return ResolveBadgeState(WeakNotifications).UnreadCountText;
							})
					]
				]
				// Drawn after the count badge, so it covers it where they overlap.
				+ SOverlay::Slot()
				.HAlign(bAttentionBesideCount ? HAlign_Right : HAlign_Center)
				.VAlign(bAttentionBesideCount ? VAlign_Bottom : VAlign_Center)
				[
					SNew(SImage)
					.Image_Lambda(
						[]() -> const FSlateBrush*
						{
							return FindAIAssistantBrush(AttentionBadgeBrushName);
						})
					.ColorAndOpacity(FStyleColors::AccentOrange)
					.Visibility_Lambda(
						[WeakNotifications]() -> EVisibility
						{
							return ResolveBadgeState(WeakNotifications).bShowAttention
								? EVisibility::HitTestInvisible : EVisibility::Collapsed;
						})
				]
			];
	}
}


//
// FAIAssistantModule
//

/*virtual*/ void FAIAssistantModule::StartupModule()
{
	UE::AIAssistant::FCurrentConfig::FConstructorArgs CurrentConfigArgs;
	CurrentConfigArgs.ConfigIniFilename = GEditorIni;
	CurrentConfigArgs.FindApprovedExternalAgent = [this, WeakModuleAlive = ModuleAlive.ToWeakPtr()]() -> TOptional<UE::AIAssistant::FExternalAgentLaunch>
	{
		// The open browser keeps the configuration, and with it this callback, after the module unloads.
		if (!WeakModuleAlive.IsValid())
		{
			return UE::AIAssistant::FindApprovedExternalAgent({});
		}
		// A selected agent that cannot start keeps the agent the open panel runs, rather than switch the panel to the
		// assistant service, and the agent report names the selected agent with the reason in its status, so the page
		// can say why the switch failed.
		return UE::AIAssistant::FindApprovedExternalAgent(WebBrowserExternalAgent);
	};
	CurrentConfig = MakeShared<UE::AIAssistant::FCurrentConfig>(CurrentConfigArgs);
	if (!CurrentConfig->IsEnabled()) return;

	FAIAssistantStyle::Initialize();
	FAIAssistantStyle::ReloadTextures();
	
	FAIAssistantCommands::Register();

	ConversationNotifications = MakeShared<UE::AIAssistant::FConversationNotifications>();
	// Some scenarios, like commandlets, don't have slate initialized, so there is no window to
	// flash or badge.
	if (FSlateApplication::IsInitialized())
	{
		StartNotificationPresenter();
	}

	PluginCommands = MakeShareable(new FUICommandList);

	PluginCommands->MapAction(
		FAIAssistantCommands::Get().OpenAIAssistantTab,
		FExecuteAction::CreateRaw(this, &FAIAssistantModule::OnOpenPluginTab),
		FCanExecuteAction());

	PluginCommands->MapAction(
		FAIAssistantCommands::Get().SummonAIAssistantTab,
		FExecuteAction::CreateRaw(this, &FAIAssistantModule::OnTogglePluginTabBasedOnCursorLocation),
		FCanExecuteAction());

	PluginCommands->MapAction(
		FAIAssistantCommands::Get().AISlateQueryCommand,
		FExecuteAction::CreateRaw(this, &FAIAssistantModule::OnSlateQuery),
		FCanExecuteAction());


	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAIAssistantModule::RegisterMenus));

	ToolMenuPrompts.Register();


	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(AIAssistantTabName, FOnSpawnTab::CreateRaw(this, &FAIAssistantModule::OnSpawnPluginTab))
		.SetDisplayName(LOCTEXT("FAIAssistantTabTitle", "Assistant"))
		.SetMenuType(ETabSpawnerMenuType::Hidden)
		.SetIcon(FSlateIcon("AIAssistantStyle","AIAssistant.OpenPluginWindow"))
		// Sidebar tabs stil cause some issue with the panel drawer
		.SetCanSidebarTab(false);

	UAIAssistantContextUser* UserSettings = GetMutableDefault<UAIAssistantContextUser>();
	SelectedExternalAgent = UE::AIAssistant::GetSelectedExternalAgent(*UserSettings);
	UserSettings->OnSettingChanged().AddRaw(this, &FAIAssistantModule::HandleExternalAgentSettingChanged);
	UE::AIAssistant::OnExternalAgentApproved().AddRaw(this, &FAIAssistantModule::HandleExternalAgentApproved);
	UE::AIAssistant::OnExternalAgentSelectionDeclined().AddRaw(this, &FAIAssistantModule::HandleExternalAgentSelectionDeclined);
	UE::AIAssistant::OnAgentSelectionConfirmed().AddRaw(this, &FAIAssistantModule::HandleAgentSelectionConfirmed);


	InputProcessor = MakeShared<FAIAssistantInputProcessor>(PluginCommands);

	auto SetupWhenEditorIsReady = [this]()
		{
			RegisterStatusBarPanelDrawerSummon();
			UE::AIAssistant::FFileLockManager::RegisterWithEditor();
		};
	if (GEditor)
	{
		SetupWhenEditorIsReady();
	}
	else
	{
		FSimpleMulticastDelegate& OnPostEngineInit = FOnPostEngineInit<FCoreDelegates>::Get();
		OnPostEngineInitHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			OnPostEngineInit, OnPostEngineInit.AddLambda(MoveTemp(SetupWhenEditorIsReady)));
	}

	// Some scenarios, like commandlets, don't have slate initialized
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor);
	}
}


/*virtual*/ void FAIAssistantModule::ShutdownModule()
{
	if (!CurrentConfig->IsEnabled()) return;
	
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
	}

	UnregisterStatusBarPanelDrawerSummon();
	StopNotificationPresenter();
	ConversationNotifications.Reset();
	InputProcessor.Reset();


	ToolMenuPrompts.Unregister();

	UToolMenus::UnRegisterStartupCallback(this);

	UToolMenus::UnregisterOwner(this);

	FAIAssistantStyle::Shutdown();

	FAIAssistantCommands::Unregister();
	
	UE::AIAssistant::FFileLockManager::UnregisterFromEditor();

	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(AIAssistantTabName);

	UE::AIAssistant::OnExternalAgentApproved().RemoveAll(this);
	UE::AIAssistant::OnExternalAgentSelectionDeclined().RemoveAll(this);
	UE::AIAssistant::OnAgentSelectionConfirmed().RemoveAll(this);
	if (UObjectInitialized())
	{
		GetMutableDefault<UAIAssistantContextUser>()->OnSettingChanged().RemoveAll(this);
	}
	FTSTicker::GetCoreTicker().RemoveTicker(ExternalAgentRefreshTickerHandle);
	// The open tab keeps the browser after the module unloads.
	RemoveWebBrowserListeners();
}

void FAIAssistantModule::RemoveWebBrowserListeners()
{
	if (AIAssistantWebBrowserWidget.IsValid())
	{
		AIAssistantWebBrowserWidget->OnConversationUpdated.Remove(ConversationUpdatedHandle);
		AIAssistantWebBrowserWidget->OnWebApplicationReplaced.Remove(WebApplicationReplacedHandle);
		AIAssistantWebBrowserWidget->OnPageReplaced.Remove(PageReplacedHandle);
	}
}

void FAIAssistantModule::EnsureAssistantPanelOpen()
{
	FGlobalTabmanager::Get()->TryInvokeTab(AIAssistantTabName);
}

void FAIAssistantModule::OnOpenPluginTab()
{
	EnsureAssistantPanelOpen();
}

void FAIAssistantModule::OnTogglePluginTabBasedOnCursorLocation()
{
	InvokeAssistantInPanelDrawer(UE::AIAssistant::SlateQuerier::GetWidgetPathUnderCursor(), /*bToggle*/ true);
}

void FAIAssistantModule::OnOpenPluginTab(const FWidgetPath& InWidgetPath)
{
	InvokeAssistantInPanelDrawer(InWidgetPath, /*bToggle*/ false);
}

void FAIAssistantModule::InvokeAssistantInPanelDrawer(const FWidgetPath& InWidgetPath, bool bToggle)
{
	if (!InWidgetPath.IsValid())
	{
		// No window under the cursor to target a panel drawer in - open the assistant as a standalone tab.
		EnsureAssistantPanelOpen();
		return;
	}

	const TSharedRef<SWindow> HoveredWindow = InWidgetPath.GetWindow();

	TSharedPtr<FTabManager> TabManager = FGlobalTabmanager::Get()->GetSubTabManagerForWindow(HoveredWindow);
	if (!TabManager)
	{
		TabManager = FGlobalTabmanager::Get();
	}


	TSharedPtr<SDockTab> AIAssistantTab;
	if (bToggle)
	{
		AIAssistantTab = TabManager->TryToggleTabInPanelDrawer(AIAssistantTabName, HoveredWindow);
	}
	else
	{
		AIAssistantTab = TabManager->TryOpenTabInPanelDrawer(AIAssistantTabName, HoveredWindow);
	}

	if (!AIAssistantTab)
	{
		EnsureAssistantPanelOpen();
	}
}

void FAIAssistantModule::OnSlateQuery()
{
	UEditorEngine* EditorEngine = Cast<UEditorEngine>(GEngine);
	if (EditorEngine && EditorEngine->IsPlayingSessionInEditor())
	{
		// PIE is currently active
		if (GEngine->GameViewport)
		{
			FSceneViewport* SceneViewport = GEngine->GameViewport->GetGameViewport();
			if (SceneViewport)
			{
				if (SceneViewport->HasMouseCapture())
				{
					// If mouse is currently captured by PIE, do nothing.
					return;
				}
			}
		}
	}

	FWidgetPath WidgetPath = UE::AIAssistant::SlateQuerier::GetWidgetPathUnderCursor();
	if (WidgetPath.IsValid())
	{
		OnOpenPluginTab(WidgetPath);
		// OnOpenPluginTab can silently fail in contexts that don't support the AI Assistant tab
		// (e.g. the UEFN widget editor). Guard against proceeding with a null browser widget.
		if (!GetAIAssistantWebBrowserWidget().IsValid())
		{
			UE_LOGF(
				LogAIAssistant, Warning, "Cannot query UI: AI Assistant tab failed to open.");
			return;
		}
		UE::AIAssistant::SlateQuerier::QueryAIAssistantAboutSlateWidget(WidgetPath);
	}
}


TSharedPtr<SAIAssistantWebBrowser> FAIAssistantModule::GetAIAssistantWebBrowserWidget()
{
	return AIAssistantWebBrowserWidget;
}


void FAIAssistantModule::ShowContextMenu(const FString& SelectedString, const FVector2f& ClientLocation) const
{
	if (!AIAssistantWebBrowserWidget.IsValid())
	{
		return;
	}

	const bool bIsSelectedTextValid = (!SelectedString.IsEmpty());


	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		FText::FromString("Copy"),
		FText::FromString("Copy selected text to the clipboard."),
		FSlateIcon("AIAssistantStyle", "AIAssistant.Copy"),
		FUIAction(
			FExecuteAction::CreateLambda([SelectedString]() -> void
				{
					// When chosen.

					FPlatformApplicationMisc::ClipboardCopy(*SelectedString);
				}),
			FCanExecuteAction::CreateLambda([bIsSelectedTextValid]() -> bool
				{
					// Whether is enabled.

					return bIsSelectedTextValid;
				})
		)
	);


	const FGeometry Geometry = AIAssistantWebBrowserWidget->GetCachedGeometry();
	const FVector2f ScreenLocation = Geometry.LocalToAbsolute(ClientLocation);

	FSlateApplication::Get().PushMenu(
		AIAssistantWebBrowserWidget.ToSharedRef(),
		FWidgetPath(),
		MenuBuilder.MakeWidget(),
		ScreenLocation,
		FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu)
	);
}


void FAIAssistantModule::RegisterMenus()
{
	// Owner will be used for cleanup in call to UToolMenus::UnregisterOwner().
	FToolMenuOwnerScoped OwnerScoped(this);

	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("MainFrame.MainMenu.Window");

		FToolMenuSection& Section = Menu->AddSection("Assistance", LOCTEXT("AIAssistantMenuSection_Label", "Assistance"), FToolMenuInsert("GetContent", EToolMenuInsertType::Before));

		Section.AddMenuEntryWithCommandList(FAIAssistantCommands::Get().OpenAIAssistantTab, PluginCommands, TAttribute<FText>(), TAttribute<FText>(), FSlateIcon("AIAssistantStyle", "AIAssistant.OpenPluginWindow"));
	}

}

void FAIAssistantModule::RegisterStatusBarPanelDrawerSummon()
{
	if (GEditor)
	{
		// Load the module in case it wasn't yet loaded
		FModuleManager::Get().LoadModuleChecked(TEXT("StatusBar"));
		if (UStatusBarSubsystem* StatusBarSubsystem = GEditor->GetEditorSubsystem<UStatusBarSubsystem>())
		{
			UStatusBarSubsystem::FRegisterPanelDrawerSummonButtonsDelegate::FDelegate Callback;
			Callback.BindRaw(this, &FAIAssistantModule::GenerateStatusBarPanelDrawerSummon);
			StatusBarPanelDrawerSummonHandle =
				StatusBarSubsystem->RegisterPanelDrawerSummon(MoveTemp(Callback));
		}
	}
}

void FAIAssistantModule::UnregisterStatusBarPanelDrawerSummon()
{
	if (GEditor)
	{
		if (UStatusBarSubsystem* StatusBarSubsystem = GEditor->GetEditorSubsystem<UStatusBarSubsystem>())
		{
			StatusBarSubsystem->UnregisterPanelDrawerSummon(StatusBarPanelDrawerSummonHandle);
		}
	}
}

void FAIAssistantModule::GenerateStatusBarPanelDrawerSummon(
	TArray<UStatusBarSubsystem::FPanelDrawerSummonButton>& OutSummonButtons,
	const TSharedRef<SDockTab>& InParentTab) const
{
	using namespace UE::AIAssistant;

	// Don't offer the Assistant button on the Assistant tab's own status bar.
	if (InParentTab->GetLayoutIdentifier().TabType == AIAssistantTabName)
	{
		return;
	}

	// The attributes below are polled by status bars that can outlive this module, so they
	// hold the notifications weakly rather than capturing the module.
	const TWeakPtr<FConversationNotifications> WeakNotifications = ConversationNotifications;
	const bool bAlongsideUnreadCount =
		GetAttentionBadgeStyle() == EAttentionBadgeStyle::AlongsideUnreadCount;

	UStatusBarSubsystem::FPanelDrawerSummonButton& Button = OutSummonButtons.AddDefaulted_GetRef();
	Button.TabId = AIAssistantTabName;
	Button.Label = LOCTEXT("StatusBarSummonAI", "Assistant");
	Button.IconWidget = MakeAskAIBadgeWidget(WeakNotifications, bAlongsideUnreadCount);
	Button.bChevronAfterLabel = true;

	Button.ButtonColorAndOpacity = TAttribute<FSlateColor>::CreateLambda(
		[WeakNotifications]() -> FSlateColor
		{
			const TSharedPtr<FConversationNotifications> Notifications = WeakNotifications.Pin();
			if (!CVarAttentionButtonGlow.GetValueOnGameThread() || !Notifications.IsValid() ||
				Notifications->GetAttentionConversationCount() == 0 ||
				!FSlateApplication::IsInitialized())
			{
				return FSlateColor(FLinearColor::White);
			}
			// Pulse between the button's own color and an orange tint.
			const float Time = static_cast<float>(FSlateApplication::Get().GetCurrentTime());
			const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * AttentionGlowRadiansPerSecond);
			return FSlateColor(FMath::Lerp(
				FLinearColor::White, FStyleColors::Warning.GetSpecifiedColor(),
				Pulse * AttentionGlowTintStrength));
		});
}

void FAIAssistantModule::StartNotificationPresenter()
{
	using namespace UE::AIAssistant;

	NotificationPresenter = MakeShared<FNotificationPresenter>(
		*ConversationNotifications,
		MakeEditorNotificationOutputs(),
		[]() -> FNotificationPreferences
		{
			return GetDefault<UAIAssistantNotificationSettings>()->ToPreferences();
		});

	// The counts fall when the user looks at a conversation, which raises no notification, so
	// the taskbar badge is refreshed on a timer.
	NotificationRefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda(
			[this](float) -> bool
			{
				if (NotificationPresenter.IsValid())
				{
					NotificationPresenter->Refresh();
				}
				return true;
			}),
		NotificationRefreshPeriodSeconds);
}

void FAIAssistantModule::StopNotificationPresenter()
{
	FTSTicker::GetCoreTicker().RemoveTicker(NotificationRefreshTickerHandle);
	NotificationRefreshTickerHandle.Reset();
	NotificationPresenter.Reset();
}

TSharedRef<SDockTab> FAIAssistantModule::OnSpawnPluginTab(const FSpawnTabArgs& SpawnTabArgs)
{
	TSharedRef<SDockTab> DockTabWidget = SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		.OnTabClosed_Lambda(
			[this](TSharedRef<SDockTab>) -> void
			{
				RemoveWebBrowserListeners();
				AIAssistantWebBrowserWidget.Reset();
				AIAssistantWebBrowserBox.Reset();
				ExternalAgentSwitchWait.Reset();
				// A closed panel runs no agent, so a selected agent that cannot start keeps none.
				WebBrowserExternalAgent.Reset();
			});

	AIAssistantWebBrowserWidget = CreateWebBrowserWidget();
	SAssignNew(AIAssistantWebBrowserBox, SBox)
	[
		AIAssistantWebBrowserWidget.ToSharedRef()
	];
	DockTabWidget->SetContent(AIAssistantWebBrowserBox.ToSharedRef());

	return DockTabWidget;
}

TSharedRef<SAIAssistantWebBrowser> FAIAssistantModule::CreateWebBrowserWidget()
{
	// Work around for the web browser drawing out of bounds while doing the on demand clipping
	TSharedRef<SAIAssistantWebBrowser> WebBrowser = SNew(SAIAssistantWebBrowser)
		.Clipping(EWidgetClipping::ClipToBounds)
		.CurrentConfig(CurrentConfig)
		.ConversationNotifications(ConversationNotifications)
		.HostServices(UE::AIAssistant::CreateEditorWebApplicationHostServices());
	WebBrowserExternalAgent = CurrentConfig->GetLoadedExternalAgent();
	ConversationUpdatedHandle = WebBrowser->OnConversationUpdated.AddLambda(
		[this, WeakWebBrowser = WebBrowser.ToWeakPtr()](const UE::AIAssistant::FConversationUpdateEvent& Event) -> void
		{
			if (WeakWebBrowser.Pin() == AIAssistantWebBrowserWidget)
			{
				ExternalAgentSwitchWait.HandleConversationUpdated(Event, FPlatformTime::Seconds());
			}
		});
	// Reconnect replaces the web application. The browser stops forwarding the replaced instance's updates, so
	// ExternalAgentSwitchWait would never see that instance's turns end. Releasing the instance closes its agent channels,
	// so none of those turns still runs. The new instance runs the agent of the configuration that Reconnect reloaded, which
	// can be a switch that was still waiting, so the refresh that the reset releases compares against that agent.
	WebApplicationReplacedHandle = WebBrowser->OnWebApplicationReplaced.AddLambda(
		[this, WeakWebBrowser = WebBrowser.ToWeakPtr()]() -> void
		{
			if (WeakWebBrowser.Pin() == AIAssistantWebBrowserWidget)
			{
				ExternalAgentSwitchWait.Reset();
				WebBrowserExternalAgent = CurrentConfig->GetLoadedExternalAgent();
			}
		});
	// A navigation keeps the web application but closes the replaced page's agent channels, and the new page never
	// reports the replaced page's turns.
	PageReplacedHandle = WebBrowser->OnPageReplaced.AddLambda(
		[this, WeakWebBrowser = WebBrowser.ToWeakPtr()]() -> void
		{
			if (WeakWebBrowser.Pin() == AIAssistantWebBrowserWidget)
			{
				ExternalAgentSwitchWait.Reset();
			}
		});
	return WebBrowser;
}

void FAIAssistantModule::HandleExternalAgentSettingChanged(UObject* Settings, FPropertyChangedEvent& PropertyChangedEvent)
{
	TOptional<UE::AIAssistant::FExternalAgentLaunch> Selected =
		UE::AIAssistant::GetSelectedExternalAgent(*CastChecked<UAIAssistantContextUser>(Settings));
	if (UE::AIAssistant::IsSameExternalAgent(Selected, SelectedExternalAgent))
	{
		// Other settings, such as the command of a Custom agent that is not selected, still change what the page
		// lists. A scheduled switch tells the page once it applies, or at once when the user accepted it from the page.
		if (!ExternalAgentRefreshTickerHandle.IsValid() && AIAssistantWebBrowserWidget.IsValid())
		{
			AIAssistantWebBrowserWidget->UpdateAvailableAgents();
		}
		return;
	}
	SelectedExternalAgent = MoveTemp(Selected);
	ScheduleExternalAgentRefresh(/*bOpenPanel*/ false);
}

void FAIAssistantModule::HandleExternalAgentApproved()
{
	ScheduleExternalAgentRefresh(/*bOpenPanel*/ true);
}

void FAIAssistantModule::HandleAgentSelectionConfirmed()
{
	// The user switched from the open panel, so a panel they close before the refresh stays closed.
	ScheduleExternalAgentRefresh(/*bOpenPanel*/ false);
	// The switch can wait for a running turn. Until it applies, the settings name the accepted agent while the panel
	// still runs the previous one, which tells the page the user accepted, so it can stop the running answers.
	if (AIAssistantWebBrowserWidget.IsValid())
	{
		AIAssistantWebBrowserWidget->UpdateAvailableAgents();
	}
}

void FAIAssistantModule::HandleExternalAgentSelectionDeclined()
{
	// Nothing switched, so tell the page again what runs; its selector stops waiting.
	if (AIAssistantWebBrowserWidget.IsValid())
	{
		AIAssistantWebBrowserWidget->UpdateAvailableAgents();
	}
}

void FAIAssistantModule::ScheduleExternalAgentRefresh(bool bOpenPanel)
{
	// An undo or a run of edits can change several settings, so the panel rebuilds once.
	bOpenPanelOnExternalAgentRefresh |= bOpenPanel;
	ExternalAgentSwitchWait.HandleSwitchRequested(FPlatformTime::Seconds());
	if (ExternalAgentRefreshTickerHandle.IsValid())
	{
		return;
	}
	ExternalAgentRefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([this](float) -> bool
		{
			if (ExternalAgentSwitchWait.ShouldWait(FPlatformTime::Seconds()))
			{
				return true;
			}
			ExternalAgentRefreshTickerHandle.Reset();
			RefreshExternalAgent();
			return false;
		}));
}

void FAIAssistantModule::RefreshExternalAgent()
{
	const bool bOpenPanel = bOpenPanelOnExternalAgentRefresh;
	bOpenPanelOnExternalAgentRefresh = false;
	if (!AIAssistantWebBrowserBox.IsValid() && bOpenPanel)
	{
		EnsureAssistantPanelOpen();
		return;
	}
	// Load() can request approval, so keep the current page while the selected agent's
	// notification is pending.
	CurrentConfig->Load();
	const TOptional<UE::AIAssistant::FExternalAgentLaunch> LoadedAgent = CurrentConfig->GetLoadedExternalAgent();
	if (!UE::AIAssistant::ShouldReplaceExternalAgentBrowser(
		AIAssistantWebBrowserBox.IsValid(), LoadedAgent, WebBrowserExternalAgent,
		UE::AIAssistant::IsExternalAgentApprovalPending(SelectedExternalAgent)))
	{
		// The panel keeps its agent, but the statuses can have changed, such as an agent now awaiting approval.
		if (AIAssistantWebBrowserWidget.IsValid())
		{
			AIAssistantWebBrowserWidget->UpdateAvailableAgents();
		}
		return;
	}
	// A page with an agent selector switches in place and keeps its conversations. The wait for a running turn still
	// applies, because the switch closes the agent channels. The wait lets a switch through with a turn still tracked
	// only after it times out on that turn. Forgetting the turn keeps it from delaying each later switch by the full
	// timeout.
	if (AIAssistantWebBrowserWidget.IsValid() && AIAssistantWebBrowserWidget->SwitchExternalAgentInPlace())
	{
		WebBrowserExternalAgent = LoadedAgent;
		ExternalAgentSwitchWait.Reset();
		return;
	}
	// The engine's browser view queues game thread tasks that use it after a URL change. Game
	// thread tasks run in order, so a task queued now releases the replaced browser after them.
	AsyncTask(ENamedThreads::GameThread, [ReplacedWebBrowser = AIAssistantWebBrowserWidget]() -> void {});
	// That task can run after the module unloads.
	RemoveWebBrowserListeners();
	ExternalAgentSwitchWait.Reset();
	// The browser reloads the configuration during construction.
	AIAssistantWebBrowserWidget = CreateWebBrowserWidget();
	AIAssistantWebBrowserBox->SetContent(AIAssistantWebBrowserWidget.ToSharedRef());
}


#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FAIAssistantModule, AIAssistantEditor)
