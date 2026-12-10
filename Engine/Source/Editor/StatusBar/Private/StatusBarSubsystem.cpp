// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "StatusBarSubsystem.h"
#include "Containers/Set.h"
#include "ToolMenus.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "SourceControlMenuHelpers.h"
#include "SStatusBar.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Editor.h"
#include "Toolkits/GlobalEditorCommonCommands.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Interfaces/IMainFrameModule.h"
#include "Widgets/Notifications/SNotificationBackground.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Misc/ConfigCacheIni.h"
#include "OutputLogModule.h"
#include "WidgetDrawerConfig.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "OutputLogSettings.h"
#include "SOneTimeIndustryQuery.h"
#include "Types/SlateAttributeMetaData.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StatusBarSubsystem)

#define LOCTEXT_NAMESPACE "StatusBar"

DEFINE_LOG_CATEGORY_STATIC(LogStatusBar, Log, All);

int32 UStatusBarSubsystem::MessageHandleCounter = 0;

namespace UE
{
	namespace StatusBarSubsystem
	{
		namespace Private
		{
			TSharedPtr<SWindow> FindParentWindow()
			{
				TSharedPtr<SWindow> ParentWindow = FSlateApplication::Get().GetActiveTopLevelWindow();
				if (!ParentWindow.IsValid())
				{
					if (TSharedPtr<SDockTab> ActiveTab = FGlobalTabmanager::Get()->GetActiveTab())
					{
						if (TSharedPtr<FTabManager> ActiveTabManager = ActiveTab->GetTabManagerPtr())
						{
							if (TSharedPtr<SDockTab> ActiveMajorTab = FGlobalTabmanager::Get()->GetMajorTabForTabManager(ActiveTabManager.ToSharedRef()))
							{
								ParentWindow = ActiveMajorTab->GetParentWindow();
							}
						}
					}
				}

				return ParentWindow;
			}

			TSharedPtr<SWindow> FindParentWindowBehindNotification()
			{
				TSharedPtr<SWindow> ParentWindow = FSlateApplication::Get().GetActiveTopLevelWindow();
				if (!ParentWindow.IsValid())
				{
					if (TSharedPtr<SDockTab> ActiveTab = FGlobalTabmanager::Get()->GetActiveTab())
					{
						if (TSharedPtr<FTabManager> ActiveTabManager = ActiveTab->GetTabManagerPtr())
						{
							if (TSharedPtr<SDockTab> ActiveMajorTab = FGlobalTabmanager::Get()->GetMajorTabForTabManager(ActiveTabManager.ToSharedRef()))
							{
								ParentWindow = ActiveMajorTab->GetParentWindow();
							}
						}
					}
				}
				else if (ParentWindow->GetType() == EWindowType::Notification)
				{
					// Get the parent window directly behind the notification. 
					ParentWindow = FSlateApplication::Get().GetActiveTopLevelRegularWindow();
				}

				return ParentWindow;
			}

			TArray<UStatusBarSubsystem::FPanelDrawerSummonButton> CreatePanelDrawerSummonsData(const TSharedRef<SDockTab>& InParentDockTab, UStatusBarSubsystem::FRegisterPanelDrawerSummonDelegate& InPanelDrawerSummonsDelegate, UStatusBarSubsystem::FRegisterPanelDrawerSummonButtonsDelegate& InPanelDrawerSummonButtonsDelegate)
			{
				// Not great but that will do it as quick toggle to turn off the feature in 5.7 if needed
				if (TConsoleVariableData<bool>* EnablePanelDrawer = IConsoleManager::Get().FindTConsoleVariableDataBool(TEXT("EnablePanelDrawer")))
				{
					if (!EnablePanelDrawer->GetValueOnGameThread())
					{
						return {};
					}
				}

				// Label-only registrations come first, as RegisterPanelDrawerSummon documents.
				TArray<UStatusBarSubsystem::FTabIdAndButtonLabel> TabIdsAndLabels;
				InPanelDrawerSummonsDelegate.Broadcast(TabIdsAndLabels, InParentDockTab);

				TArray<UStatusBarSubsystem::FPanelDrawerSummonButton> PanelDrawerSummons;
				PanelDrawerSummons.Reserve(TabIdsAndLabels.Num());
				for (UStatusBarSubsystem::FTabIdAndButtonLabel& TabIdAndLabel : TabIdsAndLabels)
				{
					UStatusBarSubsystem::FPanelDrawerSummonButton& SummonButton =
						PanelDrawerSummons.AddDefaulted_GetRef();
					SummonButton.TabId = TabIdAndLabel.Key;
					SummonButton.Label = MoveTemp(TabIdAndLabel.Value);
				}

				InPanelDrawerSummonButtonsDelegate.Broadcast(PanelDrawerSummons, InParentDockTab);
				return PanelDrawerSummons;
			}

			/** True if InStatusBar's parent tab is the foreground tab of InWindow. */
			bool IsStatusBarForegroundInWindow(const TSharedRef<SStatusBar>& InStatusBar, const TSharedPtr<SWindow>& InWindow)
			{
				const TSharedPtr<SDockTab> ParentTab = InStatusBar->GetParentTab();
				return ParentTab && ParentTab->IsForeground() && ParentTab->GetParentWindow() == InWindow;
			}
		}
	}
}

class SNewUserTipNotification : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SNewUserTipNotification)
	{}
	SLATE_END_ARGS()

	SNewUserTipNotification()
		: NewBadgeBrush(FStyleColors::Success)
		, KeybindBackgroundBrush(FLinearColor::Transparent, 6.0f, FStyleColors::ForegroundHover, 1.5f)
	{}

	static void Show(TSharedPtr<SWindow> InParentWindow)
	{
		if(!ActiveNotification.IsValid())
		{
			TSharedRef<SNewUserTipNotification> ActiveNotificationRef = 
				SNew(SNewUserTipNotification);

			ActiveNotification = ActiveNotificationRef;
			ParentWindow = InParentWindow;
			InParentWindow->AddOverlaySlot()
				.VAlign(VAlign_Bottom)
				.HAlign(HAlign_Left)
				.Padding(FMargin(20.0f, 20.0f, 10.0f, 50.f))
				[
					ActiveNotificationRef
				];
		}

	}

	static void Dismiss()
	{
		TSharedPtr<SNewUserTipNotification> ActiveNotificationPin = ActiveNotification.Pin();
		if (ParentWindow.IsValid() && ActiveNotificationPin.IsValid())
		{
			ParentWindow.Pin()->RemoveOverlaySlot(ActiveNotificationPin.ToSharedRef());
		}

		ParentWindow.Reset();

		ActiveNotification.Reset();
	}

	void Construct(const FArguments& InArgs)
	{
		ChildSlot
		[
			SNew(SBox)
			.WidthOverride(350.0f)
			.HeightOverride(128.0f)
			[
				SNew(SNotificationBackground)
				.Padding(FMargin(16, 8))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.Padding(0.0f, 6.0f, 0.0f, 0.0f)
					.VAlign(VAlign_Top)
					.AutoWidth()
					[
						SNew(SBorder)
						.Padding(FMargin(11,4))
						.BorderImage(&NewBadgeBrush)
						.ForegroundColor(FStyleColors::ForegroundInverted)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("NewBadge", "New"))
							.TextStyle(FAppStyle::Get(), "SmallButtonText")
							.ColorAndOpacity(FSlateColor::UseForeground())
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(16.0f, 8.0f, 0.0f, 0.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Font(FAppStyle::Get().GetFontStyle("NotificationList.FontBold"))
							.Text(LOCTEXT("ContentDrawerTipTitle", "Content Drawer"))
							.ColorAndOpacity(FStyleColors::ForegroundHover)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 12.0f, 0.0f, 0.0f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SBorder)
								.Padding(FMargin(20, 4))
								.BorderImage(&KeybindBackgroundBrush)
								[
									SNew(STextBlock)
									.TextStyle(FAppStyle::Get(), "DialogButtonText")
									.Text(FGlobalEditorCommonCommands::Get().OpenContentBrowserDrawer->GetActiveChord(EMultipleKeyBindingIndex::Primary)->GetModifierText(FText::GetEmpty()))
									.ColorAndOpacity(FStyleColors::ForegroundHover)
								]
							]
							+ SHorizontalBox::Slot()
							.Padding(8.0f, 0.0f)
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SImage)
								.Image(FAppStyle::Get().GetBrush("Icons.Plus"))
								.ColorAndOpacity(FStyleColors::ForegroundHover)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SBorder)
								.Padding(FMargin(20, 4))
								.BorderImage(&KeybindBackgroundBrush)
								[
									SNew(STextBlock)
									.TextStyle(FAppStyle::Get(), "DialogButtonText")
									.Text(FGlobalEditorCommonCommands::Get().OpenContentBrowserDrawer->GetActiveChord(EMultipleKeyBindingIndex::Primary)->Key.GetDisplayName(false))
									.ColorAndOpacity(FStyleColors::ForegroundHover)
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 12.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("ContentDrawerTipDesc", "Summon the content browser in\ncollapsable drawer."))
							.ColorAndOpacity(FStyleColors::Foreground)
						]
					]
					+ SHorizontalBox::Slot()
					.Padding(0.0f, 0.0f, 0.0f, 0.0f)
					.HAlign(HAlign_Right)
					.VAlign(VAlign_Top)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.OnClicked_Lambda([]() { SNewUserTipNotification::Dismiss(); return FReply::Handled(); })
						[
							SNew(SImage)
							.Image(FAppStyle::Get().GetBrush("Icons.X"))
							.ColorAndOpacity(FSlateColor::UseForeground())
						]
					]
				]
			]
		];
	}

private:
	FSlateRoundedBoxBrush NewBadgeBrush;
	FSlateRoundedBoxBrush KeybindBackgroundBrush;
	static TWeakPtr<SNewUserTipNotification> ActiveNotification;
	static TWeakPtr<SWindow> ParentWindow;
};

TWeakPtr<SNewUserTipNotification> SNewUserTipNotification::ActiveNotification;
TWeakPtr<SWindow> SNewUserTipNotification::ParentWindow;


TSharedRef<SWidget> UStatusBarSubsystem::CreateDockAreaStatusBar(FName StatusBarName, const TSharedRef<SDockTab>& InMajorTab, UE::Slate::FStatusBarPanelDrawerArgs InPanelDrawer, UE::Slate::StatusBarCreationOptions InStatusBarCreationOptions)
{
	TArray<FPanelDrawerSummonButton> SummonButtons = UE::StatusBarSubsystem::Private::CreatePanelDrawerSummonsData(InMajorTab, RegisteredPanelDrawerSummons, RegisteredPanelDrawerSummonButtons);
	const UE::Editor::Toolbars::ECreateStatusBarOptions CreationOptions = static_cast<UE::Editor::Toolbars::ECreateStatusBarOptions>(InStatusBarCreationOptions);
	return MakeStatusBarWidget(StatusBarName, InMajorTab, MoveTemp(InPanelDrawer), MoveTemp(SummonButtons), CreationOptions);
}

void UStatusBarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	FSourceControlCommands::Register();

	IMainFrameModule& MainFrameModule = IMainFrameModule::Get();
	if (MainFrameModule.IsWindowInitialized())
	{
		CreateAndShowNewUserTipIfNeeded(MainFrameModule.GetParentWindow(), false);
		CreateAndShowOneTimeIndustryQueryIfNeeded(MainFrameModule.GetParentWindow(), false);
	}
	else
	{
		MainFrameModule.OnMainFrameCreationFinished().AddUObject(this, &UStatusBarSubsystem::CreateAndShowNewUserTipIfNeeded);
		MainFrameModule.OnMainFrameCreationFinished().AddUObject(this, &UStatusBarSubsystem::CreateAndShowOneTimeIndustryQueryIfNeeded);
	}


	FSlateNotificationManager::Get().SetProgressNotificationHandler(this);
}

void UStatusBarSubsystem::ConnectToGlobalTabManager()
	{
	if (!FGlobalTabmanager::Get()->OnCreateDockAreaStatusBar.IsBound())
			{
		FGlobalTabmanager::Get()->OnCreateDockAreaStatusBar.BindUObject(this, &UStatusBarSubsystem::CreateDockAreaStatusBar);
	}
}

void UStatusBarSubsystem::Deinitialize()
{
	FSourceControlCommands::Unregister();

		FGlobalTabmanager::Get()->OnCreateDockAreaStatusBar.Unbind();

	FSlateNotificationManager::Get().SetProgressNotificationHandler(nullptr);

	StatusBarContentBrowser.Reset();
	StatusBarOutputLog.Reset();
}

bool UStatusBarSubsystem::ToggleDebugConsole(TSharedRef<SWindow> ParentWindow, bool bAlwaysToggleDrawer)
{
	FOutputLogModule& OutputLogModule = FModuleManager::Get().LoadModuleChecked<FOutputLogModule>("OutputLog");

	// Get the global output log tab if it exists. If it exists and is in the same editor as the status bar we'll focus that instead
	TSharedPtr<SDockTab> MainOutputLogTab = OutputLogModule.GetOutputLogTab();

	const bool bCycleToOutputLogDrawer = OutputLogModule.ShouldCycleToOutputLogDrawer() || bAlwaysToggleDrawer;

	return ForEachStatusBar([this, &ParentWindow, &OutputLogModule, &MainOutputLogTab, bAlwaysToggleDrawer, bCycleToOutputLogDrawer](const FStatusBarData& SBData, const TSharedRef<SStatusBar>& StatusBarPinned) -> bool
	{
		if (!UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ParentWindow))
		{
			return false;
		}

		FWidgetPath ConsoleEditBoxPath;
		if (!FSlateApplication::Get().GeneratePathToWidgetUnchecked(SBData.ConsoleEditBox.ToSharedRef(), ConsoleEditBoxPath))
		{
			// Couldn't resolve this bar's console box; keep looking for another foreground bar.
			return false;
		}

		const TSharedPtr<SDockTab> ParentTab = StatusBarPinned->GetParentTab();
		if (bAlwaysToggleDrawer && MainOutputLogTab && MainOutputLogTab->GetTabManagerPtr() && MainOutputLogTab->GetTabManagerPtr()->GetOwnerTab() == ParentTab)
		{
			OutputLogModule.FocusOutputLogConsoleBox(OutputLogModule.GetOutputLog().ToSharedRef());
		}
		else
		{
			// This toggles between 3 states:
			// If the drawer is opened, close it
			// if the console edit box is focused, open the drawer
			// if something else is focused, focus the console edit box
			if (StatusBarPinned->IsDrawerOpened(StatusBarDrawerIds::OutputLog))
			{
				StatusBarPinned->DismissDrawer(nullptr);
			}
			else if (SBData.ConsoleEditBox->HasKeyboardFocus() || bAlwaysToggleDrawer)
			{
				if (bCycleToOutputLogDrawer)
				{
					StatusBarPinned->OpenDrawer(StatusBarDrawerIds::OutputLog);
				}
				else
				{
					// Restore previous focus
					FSlateApplication::Get().SetKeyboardFocus(PreviousKeyboardFocusedWidget.Pin(), EFocusCause::SetDirectly);
					PreviousKeyboardFocusedWidget.Reset();
				}
			}
			else
			{
				// Cache off the previously focused widget so we can restore focus if the user hits the focus key again
				PreviousKeyboardFocusedWidget = FSlateApplication::Get().GetKeyboardFocusedWidget();
				FSlateApplication::Get().SetKeyboardFocus(ConsoleEditBoxPath, EFocusCause::SetDirectly);
			}
		}

		return true;
	});
}

bool UStatusBarSubsystem::OpenContentBrowserDrawer()
{
	return TriggerContentBrowser(EDrawerTriggerMode::Open);
}

bool UStatusBarSubsystem::ToggleContentBrowserDrawer()
{
	return TriggerContentBrowser(EDrawerTriggerMode::Toggle);
}

bool UStatusBarSubsystem::DismissContentBrowserDrawer()
{
	return TriggerContentBrowser(EDrawerTriggerMode::Dismiss);
}

bool UStatusBarSubsystem::OpenOutputLogDrawer()
{
	TSharedPtr<SWindow> ParentWindow = UE::StatusBarSubsystem::Private::FindParentWindowBehindNotification();
	
	if (ParentWindow.IsValid() && ParentWindow->GetType() == EWindowType::Normal)
	{
		constexpr bool bAlwaysToggleDrawer = true;
		return ToggleDebugConsole(ParentWindow.ToSharedRef(), bAlwaysToggleDrawer);
	}

	return false;
}

bool UStatusBarSubsystem::TryToggleDrawer(const FName DrawerId)
{
	TSharedPtr<SWindow> ParentWindow = UE::StatusBarSubsystem::Private::FindParentWindowBehindNotification();

	if (!ParentWindow.IsValid() || ParentWindow->GetType() != EWindowType::Normal)
	{
		return false;
	}

	return ForEachStatusBar([&ParentWindow, DrawerId](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned) -> bool
	{
		if (!UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ParentWindow))
		{
			return false;
		}

		if (StatusBarPinned->IsDrawerOpened(DrawerId))
		{
			StatusBarPinned->DismissDrawer(nullptr);
		}
		else
		{
			StatusBarPinned->OpenDrawer(DrawerId);
		}

		return true;
	});
}

bool UStatusBarSubsystem::ForceDismissDrawer()
{
	bool bWasDismissed = false;
	ForEachStatusBar([&bWasDismissed](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		bWasDismissed |= StatusBarPinned->DismissDrawer(nullptr);
		return false;
	});

	return bWasDismissed;
}

bool UStatusBarSubsystem::TriggerContentBrowser(EDrawerTriggerMode DrawerTriggerMode)
{
	TSharedPtr<SWindow> ParentWindow = UE::StatusBarSubsystem::Private::FindParentWindowBehindNotification();

	if (!ParentWindow)
	{
		return false;
	}

	bool bWasAlreadyOpened = false;

	SNewUserTipNotification::Dismiss();

	ForEachStatusBar([&ParentWindow, &bWasAlreadyOpened, DrawerTriggerMode](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		if (StatusBarPinned->IsDrawerOpened(StatusBarDrawerIds::ContentBrowser)
			&& UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ParentWindow))
		{
			if (EnumHasAllFlags(DrawerTriggerMode, EDrawerTriggerMode::Dismiss))
			{
				StatusBarPinned->DismissDrawer(nullptr);
			}

			bWasAlreadyOpened = true;
		}
		return false;
	});

	if(!bWasAlreadyOpened && EnumHasAllFlags(DrawerTriggerMode, EDrawerTriggerMode::Open))
	{
		TWeakPtr<SWindow> WeakWindow = ParentWindow;
		GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, WeakWindow]()
		{
			if (TSharedPtr<SWindow> Window = WeakWindow.Pin())
			{
				HandleDeferredOpenContentBrowser(Window);
			}
		}));
	}

	return true;
}

TSharedRef<SWidget> UStatusBarSubsystem::MakeStatusBarWidget(FName StatusBarName, const TSharedRef<SDockTab>& InParentTab, UE::Editor::Toolbars::ECreateStatusBarOptions CreateStatusBarOptions)
{
	// Back-compatible overload: no panel-drawer hooks and no summonable tabs, so the bar has no summon button.
	return MakeStatusBarWidget(StatusBarName, InParentTab, UE::Slate::FStatusBarPanelDrawerArgs{}, TArray<FPanelDrawerSummonButton>(), CreateStatusBarOptions);
}

TSharedRef<SWidget> UStatusBarSubsystem::MakeStatusBarWidget(FName StatusBarName, const TSharedRef<SDockTab>& InParentTab, UE::Slate::FStatusBarPanelDrawerArgs&& InPanelDrawer, TArray<FTabIdAndButtonLabel>&& InSummonableTabs, UE::Editor::Toolbars::ECreateStatusBarOptions CreateStatusBarOptions)
{
	// Label-only tabs become plain summon buttons.
	TArray<FPanelDrawerSummonButton> SummonButtons;
	SummonButtons.Reserve(InSummonableTabs.Num());
	for (FTabIdAndButtonLabel& TabIdAndLabel : InSummonableTabs)
	{
		FPanelDrawerSummonButton& SummonButton = SummonButtons.AddDefaulted_GetRef();
		SummonButton.TabId = TabIdAndLabel.Key;
		SummonButton.Label = MoveTemp(TabIdAndLabel.Value);
	}
	return MakeStatusBarWidget(StatusBarName, InParentTab, MoveTemp(InPanelDrawer), MoveTemp(SummonButtons), CreateStatusBarOptions);
}

TSharedRef<SWidget> UStatusBarSubsystem::MakeStatusBarWidget(FName StatusBarName, const TSharedRef<SDockTab>& InParentTab, UE::Slate::FStatusBarPanelDrawerArgs&& InPanelDrawer, TArray<FPanelDrawerSummonButton>&& InSummonButtons, UE::Editor::Toolbars::ECreateStatusBarOptions CreateStatusBarOptions)
{
	using namespace UE::Editor::Toolbars;

	LLM_SCOPE(ELLMTag::UI);

	CreateContentBrowserIfNeeded();

	TSharedRef<SStatusBar> StatusBar =
		SNew(SStatusBar, StatusBarName, InParentTab, MoveTemp(InPanelDrawer), MoveTemp(InSummonButtons))
		.CreateSourceControlSection(!EnumHasAnyFlags(CreateStatusBarOptions, ECreateStatusBarOptions::HideSourceControl));

	// Ids of the drawers registered on this bar so far. SWidgetDrawer adds one button per unique drawer id, so this
	// doubles as the button count used to bound the replayed slot indices below.
	TSet<FName> RegisteredDrawerIds;

	if (!EnumHasAnyFlags(CreateStatusBarOptions, UE::Editor::Toolbars::ECreateStatusBarOptions::HideContentBrowser))
	{
		FWidgetDrawerConfig ContentBrowserDrawer(StatusBarDrawerIds::ContentBrowser);
		ContentBrowserDrawer.GetDrawerContentDelegate.BindUObject(this, &UStatusBarSubsystem::OnGetContentBrowser);
		ContentBrowserDrawer.OnDrawerOpenedDelegate.BindUObject(this, &UStatusBarSubsystem::OnContentBrowserOpened, StatusBar.ToWeakPtr());
		ContentBrowserDrawer.OnDrawerDismissedDelegate.BindUObject(this, &UStatusBarSubsystem::OnContentBrowserDismissed);
		ContentBrowserDrawer.ButtonText = LOCTEXT("StatusBar_ContentBrowserButton", "Content Drawer");
		ContentBrowserDrawer.ToolTipText = FText::Format(LOCTEXT("StatusBar_ContentBrowserDrawerToolTip", "Opens a temporary content browser above this status which will dismiss when it loses focus ({0})"), FGlobalEditorCommonCommands::Get().OpenContentBrowserDrawer->GetInputText());
		ContentBrowserDrawer.Icon = FAppStyle::Get().GetBrush("ContentBrowser.TabIcon");

		for (const TUniquePtr<IGlobalStatusBarExtension>& Extension : GlobalStatusBarExtensions)
		{
			Extension->ExtendContentBrowserDrawer(ContentBrowserDrawer);
		}

		StatusBar->RegisterDrawer(MoveTemp(ContentBrowserDrawer));
		RegisteredDrawerIds.Add(StatusBarDrawerIds::ContentBrowser);
	}

	FOutputLogModule& OutputLogModule = FModuleManager::Get().LoadModuleChecked<FOutputLogModule>("OutputLog");

	TWeakPtr<SStatusBar> StatusBarWeakPtr = StatusBar;

	TSharedPtr<SMultiLineEditableTextBox> ConsoleEditBox;
	if (!EnumHasAnyFlags(CreateStatusBarOptions, UE::Editor::Toolbars::ECreateStatusBarOptions::HideOutputLog))
	{
		FSimpleDelegate OnConsoleClosed = FSimpleDelegate::CreateUObject(this, &UStatusBarSubsystem::OnDebugConsoleClosed, StatusBarWeakPtr);
		FSimpleDelegate OnConsoleCommandExecuted;

		
		TSharedPtr<SWidget> OutputLog;
		{
			TSharedRef<SWidget> ConsoleInputBox = OutputLogModule.MakeConsoleInputBox(ConsoleEditBox, OnConsoleClosed, OnConsoleCommandExecuted);

			auto IsConsoleInputBoxBorderVisible = [ConsoleInputBoxWeak = ConsoleInputBox.ToWeakPtr()]()
				{
					if (TSharedPtr<SWidget> ConsoleInputBox = ConsoleInputBoxWeak.Pin())
					{
						FSlateAttributeMetaData::UpdateOnlyVisibilityAttributes(*ConsoleInputBox, FSlateAttributeMetaData::EInvalidationPermission::AllowInvalidationIfConstructed);
						if (ConsoleInputBox->GetVisibility() == EVisibility::Collapsed)
						{
							return EVisibility::Collapsed;
						}
					}
					return EVisibility::Visible;
				};

			OutputLog =
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("Brushes.Panel"))
				.VAlign(VAlign_Center)
				.Padding(FMargin(6.0f, 0.0f))
				.Visibility(MakeAttributeLambda(IsConsoleInputBoxBorderVisible))
				[
					SNew(SBox)
						[
							ConsoleInputBox
						]
				];
		}

		FWidgetDrawerConfig OutputLogDrawer(StatusBarDrawerIds::OutputLog);

		OutputLogDrawer.GetDrawerContentDelegate.BindUObject(this, &UStatusBarSubsystem::OnGetOutputLog);
		OutputLogDrawer.OnDrawerOpenedDelegate.BindUObject(this, &UStatusBarSubsystem::OnOutputLogOpened, StatusBar.ToWeakPtr());
		OutputLogDrawer.OnDrawerDismissedDelegate.BindUObject(this, &UStatusBarSubsystem::OnOutputLogDismised);
		OutputLogDrawer.CustomWidget = OutputLog;

		OutputLogDrawer.ButtonText = LOCTEXT("StatusBar_OutputLogButton", "Output Log");
		OutputLogDrawer.ToolTipText = FText::Format(LOCTEXT("StatusBar_OutputLogButtonTip", "Opens the output log drawer. ({0}) cycles between focusing the console command box, opening the output log drawer, and closing it.\nThe output log drawer may also be toggled directly with ({1})"), FGlobalEditorCommonCommands::Get().OpenConsoleCommandBox->GetInputText(), FGlobalEditorCommonCommands::Get().OpenOutputLogDrawer->GetInputText());
		OutputLogDrawer.Icon = FAppStyle::Get().GetBrush("Log.TabIcon");

		for (const TUniquePtr<IGlobalStatusBarExtension>& Extension : GlobalStatusBarExtensions)
		{
			Extension->ExtendOutputLogDrawer(OutputLogDrawer);
		}

		StatusBar->RegisterDrawer(MoveTemp(OutputLogDrawer));
		RegisteredDrawerIds.Add(StatusBarDrawerIds::OutputLog);
	}


	// Clean up stale status bars
	for (auto OuterIt = StatusBars.CreateIterator(); OuterIt; ++OuterIt)
	{
		TArray<FStatusBarData>& Bars = OuterIt.Value();
		Bars.RemoveAll([](const FStatusBarData& Data) { return !Data.StatusBarWidget.IsValid(); });
		if (Bars.IsEmpty())
		{
			OuterIt.RemoveCurrent();
		}
	}

	FStatusBarData StatusBarData;
	StatusBarData.StatusBarWidget = StatusBar;
	StatusBarData.ConsoleEditBox = ConsoleEditBox ? ConsoleEditBox : SNullWidget::NullWidget.ToSharedPtr();

	StatusBars.FindOrAdd(StatusBarName).Add(StatusBarData);

	// Replay app-level drawers registered against this StatusBarName, in registration order, so a
	// bar created after RegisterDrawer (a new dock area, or this bar being rebuilt) shows them too.
	if (const TArray<FRegisteredDrawer>* PendingDrawers = RegisteredDrawersByName.Find(StatusBarName))
	{
		for (const FRegisteredDrawer& Pending : *PendingDrawers)
		{
			if (RegisteredDrawerIds.Contains(Pending.Config.UniqueId))
			{
				// Already on this bar, so replaying would be a no-op insert that leaves the button count unchanged.
				continue;
			}

			// The retained SlotIndex was resolved against a different bar, and this one can have fewer buttons (its
			// creation options may hide the content browser or output log). An index past the end inserts out of range.
			const int32 SlotIndex = Pending.SlotIndex == INDEX_NONE
				? INDEX_NONE
				: FMath::Clamp(Pending.SlotIndex, 0, RegisteredDrawerIds.Num());

			FWidgetDrawerConfig DrawerCopy = Pending.Config;
			StatusBar->RegisterDrawer(MoveTemp(DrawerCopy), SlotIndex);
			RegisteredDrawerIds.Add(Pending.Config.UniqueId);
		}
	}

	return StatusBar;
}

bool UStatusBarSubsystem::ActiveWindowHasStatusBar() const
{
	TSharedPtr<SWindow> ParentWindow = UE::StatusBarSubsystem::Private::FindParentWindow();

	if (!ParentWindow.IsValid() || ParentWindow->GetType() != EWindowType::Normal)
	{
		return false;
	}

	return ForEachStatusBar([&ParentWindow](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		return UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ParentWindow);
	});
}

// This function is identical to UStatusBarSubsystem::ActiveWindowHasStatusBar(), except the variable ParentWindow stores the topmost
// Regular window rather than the direct parent window. This function is only used when users click on the hyperlink "Show Output Log" on 
// the notification window. 
bool UStatusBarSubsystem::ActiveWindowBehindNotificationHasStatusBar()
{
	TSharedPtr<SWindow> ParentWindow = FSlateApplication::Get().GetActiveTopLevelRegularWindow();

	// Same check as ActiveWindowHasStatusBar(), but ParentWindow is the topmost regular window rather than the direct parent.
	if (!ParentWindow.IsValid() || ParentWindow->GetType() != EWindowType::Normal)
	{
		return false;
	}

	return ForEachStatusBar([&ParentWindow](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		return UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ParentWindow);
	});
}

void UStatusBarSubsystem::RegisterDrawer(FName StatusBarName, FWidgetDrawerConfig&& Drawer, int32 SlotIndex)
{
	/**
	 * A drawer registered against an app - level StatusBarName belongs to the whole app, so apply it to
	 * every status bar currently under this name. SStatusBar::RegisterDrawer consumes the config by move,
	 * so each bar gets its own copy to move from
	 *
	 * Todo Rework the DrawerConfig argument to use a factory function instead of directly passing a custom widget.
	 */
	ForEachStatusBar(StatusBarName, [&Drawer, SlotIndex](const TSharedRef<SStatusBar>& StatusBar)
	{
		FWidgetDrawerConfig DrawerCopy = Drawer;
		StatusBar->RegisterDrawer(MoveTemp(DrawerCopy), SlotIndex);
		return false;
	});

	/**
	 * Remember the registration so a sub - area status bar created later receives it via the replay in
	 * MakeStatusBarWidget, appending so registration order is preserved.
	 *
	 * An id that is already registered keeps its first config, matching SWidgetDrawer::RegisterDrawer: that AddUniques
	 * by drawer id and silently ignores a repeat, so the bars above stay on the config they were built with. Replacing
	 * the retained copy instead would leave bars created later replaying a different config than the live ones show.
	 */
	TArray<FRegisteredDrawer>& Stored = RegisteredDrawersByName.FindOrAdd(StatusBarName);
	const bool bAlreadyRegistered = Stored.ContainsByPredicate(
		[&Drawer](const FRegisteredDrawer& Existing) { return Existing.Config.UniqueId == Drawer.UniqueId; });
	if (!bAlreadyRegistered)
	{
		Stored.Add(FRegisteredDrawer{ MoveTemp(Drawer), SlotIndex });
	}
}

void UStatusBarSubsystem::UnregisterDrawer(FName StatusBarName, FName DrawerId)
{
	// Drop the stored registration so it is no longer replayed to bars created later (RemoveAll keeps the
	// order of the remaining drawers), then remove it from every status bar under this name.
	if (TArray<FRegisteredDrawer>* Stored = RegisteredDrawersByName.Find(StatusBarName))
	{
		Stored->RemoveAll([DrawerId](const FRegisteredDrawer& Existing) { return Existing.Config.UniqueId == DrawerId; });
		if (Stored->IsEmpty())
		{
			RegisteredDrawersByName.Remove(StatusBarName);
		}
	}

	ForEachStatusBar(StatusBarName, [DrawerId](const TSharedRef<SStatusBar>& StatusBar)
	{
		StatusBar->UnregisterDrawer(DrawerId);
		return false;
	});
	}

void UStatusBarSubsystem::UnregisterStatusBar(FName StatusBarName)
{
	// The owning host is going away: drop its retained drawer registrations and its (now-dead) status bar
	// entries. The name is unique per host instance and never reused, so these would otherwise linger for the
	// whole session (the RegisteredDrawersByName entry in particular, which the stale-weak sweep never touches).
	RegisteredDrawersByName.Remove(StatusBarName);
	StatusBars.Remove(StatusBarName);
}

FStatusBarMessageHandle UStatusBarSubsystem::PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage, const TAttribute<FText>& InHintText)
{
	const TArray<FStatusBarData>* Bars = StatusBars.Find(StatusBarName);
	if (!Bars || Bars->IsEmpty())
	{
		return FStatusBarMessageHandle();
	}

	// One handle identifies the message across every bar of the app, so a later Pop/Clear removes it from all.
	const FStatusBarMessageHandle NewHandle(++MessageHandleCounter);
	bool bDidShowMessage = false;
	ForEachStatusBar(StatusBarName, [&NewHandle, &InMessage, &InHintText, &bDidShowMessage](const TSharedRef<SStatusBar>& StatusBar)
	{
		StatusBar->PushMessage(NewHandle, InMessage, InHintText);
		bDidShowMessage = true;
		return false;
	});

	return bDidShowMessage ? NewHandle : FStatusBarMessageHandle();
}

FStatusBarMessageHandle UStatusBarSubsystem::PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage)
{
	return PushStatusBarMessage(StatusBarName, InMessage, TAttribute<FText>());
}

FStatusBarMessageHandle UStatusBarSubsystem::PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage, const TAttribute<FText>& InHintText,
	const TAttribute<const FSlateBrush*>& InIconBrush, const TAttribute<FSlateColor>& InIconColor)
{
	return PushStatusBarMessage(StatusBarName, InMessage, InHintText, InIconBrush, InIconColor, FSimpleDelegate());
}

FStatusBarMessageHandle UStatusBarSubsystem::PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage, const TAttribute<FText>& InHintText, const TAttribute<const FSlateBrush*>& InIconBrush, const TAttribute<FSlateColor>& InIconColor, const FSimpleDelegate& InOnMessageClicked)
{
		const FStatusBarMessageHandle NewHandle(++MessageHandleCounter);
	bool bDidShowMessage = false;
	ForEachStatusBar(StatusBarName, [&NewHandle, &InMessage, &InHintText, &InIconBrush, &InIconColor, &bDidShowMessage, &InOnMessageClicked](const TSharedRef<SStatusBar>& StatusBar)
	{
		StatusBar->PushMessage(NewHandle, InMessage, InHintText, InIconBrush, InIconColor, InOnMessageClicked);
		bDidShowMessage = true;
		return false;
	});

	// The name can still hold entries whose widgets have all expired, so only hand back a usable handle when a bar
	// actually took the message - otherwise callers would treat Handle.IsValid() as "it is showing somewhere".
	return bDidShowMessage ? NewHandle : FStatusBarMessageHandle();
}

void UStatusBarSubsystem::PopStatusBarMessage(FName StatusBarName, FStatusBarMessageHandle InHandle)
{
	ForEachStatusBar(StatusBarName, [InHandle](const TSharedRef<SStatusBar>& StatusBar)
	{
		StatusBar->PopMessage(InHandle);
		return false;
	});
}

void UStatusBarSubsystem::ClearStatusBarMessages(FName StatusBarName)
{
	ForEachStatusBar(StatusBarName, [](const TSharedRef<SStatusBar>& StatusBar)
	{
		StatusBar->ClearAllMessages();
		return false;
	});
}

IGlobalStatusBarExtension& UStatusBarSubsystem::RegisterGlobalStatusBarExtension(TUniquePtr<IGlobalStatusBarExtension>&& Extension)
{
	int32 Index = GlobalStatusBarExtensions.Add(MoveTemp(Extension));
	// NOTE: It is safe to return this reference because it's stored in a TUniquePtr which is
	// guaranteed not to change its address if the array reallocates.
	return *GlobalStatusBarExtensions[Index];
}

TUniquePtr<IGlobalStatusBarExtension> UStatusBarSubsystem::UnregisterGlobalStatusBarExtension(IGlobalStatusBarExtension* Extension)
{
	int32 Index = GlobalStatusBarExtensions.IndexOfByPredicate([Extension](const TUniquePtr<IGlobalStatusBarExtension>& Other)
	{
		return &*Other == Extension;
	});
	TUniquePtr<IGlobalStatusBarExtension> RemovedExtension = MoveTemp(GlobalStatusBarExtensions[Index]);
	GlobalStatusBarExtensions.RemoveAtSwap(Index);
	return RemovedExtension;
}

FDelegateHandle UStatusBarSubsystem::RegisterPanelDrawerSummon(FRegisterPanelDrawerSummonDelegate::FDelegate&& InRegistrationCallback)
{
	return RegisteredPanelDrawerSummons.Add(MoveTemp(InRegistrationCallback));
}

FDelegateHandle UStatusBarSubsystem::RegisterPanelDrawerSummon(FRegisterPanelDrawerSummonButtonsDelegate::FDelegate&& InRegistrationCallback)
{
	return RegisteredPanelDrawerSummonButtons.Add(MoveTemp(InRegistrationCallback));
}

void UStatusBarSubsystem::UnregisterPanelDrawerSummon(FDelegateHandle RegistrationHandle)
{
	// The list that does not own the handle ignores it.
	RegisteredPanelDrawerSummons.Remove(RegistrationHandle);
	RegisteredPanelDrawerSummonButtons.Remove(RegistrationHandle);
}

void UStatusBarSubsystem::StartProgressNotification(FProgressNotificationHandle Handle, FText DisplayText, int32 TotalWorkToDo)
{
	// Avoid crashing when starting progress notification while slate is still uninitialized. (i.e. commandlet)
	if (FSlateApplication::IsInitialized())
	{
		// Get the active window, if one is not active a notification was started when the application was deactivated so use the focus path to find a window or just use the root window if there is no keyboard focus
		TSharedPtr<SWindow> ActiveWindow = FSlateApplication::Get().GetActiveTopLevelRegularWindow();
		if (!ActiveWindow)
		{
			TSharedPtr<SWidget> FocusedWidget = FSlateApplication::Get().GetKeyboardFocusedWidget();
			ActiveWindow = FocusedWidget ? FSlateApplication::Get().FindWidgetWindow(FocusedWidget.ToSharedRef()) : FGlobalTabmanager::Get()->GetRootWindow();
		}

		// Progress goes to one bar only - the one the user is looking at - instead of being broadcast to every bar of an
		// app the way messages and drawers are.
		ForEachStatusBar([&ActiveWindow, Handle, &DisplayText, TotalWorkToDo](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
		{
			if (!UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ActiveWindow))
			{
				return false;
			}

			StatusBarPinned->StartProgressNotification(Handle, DisplayText, TotalWorkToDo);
			return true;
		});
	}
}

void UStatusBarSubsystem::UpdateProgressNotification(FProgressNotificationHandle Handle, int32 TotalWorkDone, int32 UpdatedTotalWorkToDo, FText UpdatedDisplayText)
{
	// Only the bar StartProgressNotification picked holds this handle, so each bar reports whether it owned the
	// notification and the visit stops there.
	ForEachStatusBar([Handle, TotalWorkDone, UpdatedTotalWorkToDo, &UpdatedDisplayText](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		return StatusBarPinned->UpdateProgressNotification(Handle, TotalWorkDone, UpdatedTotalWorkToDo, UpdatedDisplayText);
	});
}

void UStatusBarSubsystem::CancelProgressNotification(FProgressNotificationHandle Handle)
{
	// As in UpdateProgressNotification: resolves to the single bar that owns the handle.
	ForEachStatusBar([Handle](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		return StatusBarPinned->CancelProgressNotification(Handle);
	});
}

void UStatusBarSubsystem::OnDebugConsoleClosed(TWeakPtr<SStatusBar> OwningStatusBar)
{
	if (TSharedPtr<SStatusBar> OwningStatusBarPinned = OwningStatusBar.Pin())
	{
		if (TSharedPtr<SDockTab> ParentTab = OwningStatusBarPinned->GetParentTab())
		{
			if (TSharedPtr<SWindow> OwningWindow = ParentTab->GetParentWindow())
			{
				ToggleDebugConsole(OwningWindow.ToSharedRef());
			}
		}
	}
}

void UStatusBarSubsystem::CreateContentBrowserIfNeeded()
{
	if(!StatusBarContentBrowser.IsValid())
	{
		IContentBrowserSingleton& ContentBrowserSingleton = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get();;

		FContentBrowserConfig Config;
		Config.bCanSetAsPrimaryBrowser = true;

		TFunction<TSharedPtr<SDockTab>()> GetTab(
			[this]() -> TSharedPtr<SDockTab>
			{
				UE_LOGF(LogStatusBar, Log, "Looking status bar with open content browser drawer...")
				TSharedPtr<SDockTab> FoundTab;
				ForEachStatusBar([&FoundTab](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
				{
					if (StatusBarPinned->IsDrawerOpened(StatusBarDrawerIds::ContentBrowser))
					{
						UE_LOGF(LogStatusBar, Log, "Using status bar: %ls to dock content browser", *StatusBarPinned->GetStatusBarName().ToString());
						FoundTab = StatusBarPinned->GetParentTab();
						return true;
					}

					UE_LOGF(LogStatusBar, Log, "StatusBar: %ls was content browser was not opened", *StatusBarPinned->GetStatusBarName().ToString());
					return false;
				});

				ensureMsgf(FoundTab.IsValid(), TEXT("If we get here somehow a content browser drawer is opened but no status bar claims it"));
				return FoundTab;
			}
		);
		StatusBarContentBrowser = ContentBrowserSingleton.CreateContentBrowserDrawer(Config, GetTab);
	}
}

void UStatusBarSubsystem::CreateAndShowNewUserTipIfNeeded(TSharedPtr<SWindow> ParentWindow, bool bIsRunningStartupDialog)
{
	if(!bIsRunningStartupDialog)
	{
		FString CurrentState = GetNewUserTipState();

		if(CurrentState != TEXT("1"))
		{
			SNewUserTipNotification::Show(ParentWindow);

			const FString StoreId = TEXT("Epic Games");
			const FString SectionName = TEXT("Unreal Engine/Editor");
			const FString KeyName = TEXT("LaunchTipShown");

			const FString FallbackIniLocation = TEXT("/Script/UnrealEd.EditorSettings");
			const FString FallbackIniKey = TEXT("LaunchTipShownFallback");
			// Write that we've shown the notification
			UStatusBarSubsystem::SetOneTimeStateWithFallback(StoreId, SectionName, KeyName, FallbackIniLocation, FallbackIniKey);
		}
	}

	// Ignore the if the main frame gets recreated this session
	IMainFrameModule::Get().OnMainFrameCreationFinished().RemoveAll(this);
}

const FString UStatusBarSubsystem::GetNewUserTipState() const
{
	const FString StoreId = TEXT("Epic Games");
	const FString SectionName = TEXT("Unreal Engine/Editor");
	const FString KeyName = TEXT("LaunchTipShown");

	const FString FallbackIniLocation = TEXT("/Script/UnrealEd.EditorSettings");
	const FString FallbackIniKey = TEXT("LaunchTipShownFallback");

	FString CurrentState = UStatusBarSubsystem::GetOneTimeStateWithFallback(StoreId, SectionName, KeyName, FallbackIniLocation, FallbackIniKey);
	
	return CurrentState;
}

void UStatusBarSubsystem::CreateAndShowOneTimeIndustryQueryIfNeeded(TSharedPtr<SWindow> ParentWindow, bool bIsRunningStartupDialog)
{
	// Only show for external builds where editor analytics are on and the industry popup is not suppressed
	if(SOneTimeIndustryQuery::ShouldShowIndustryQuery())
	{
		FString NewUserTipState = GetNewUserTipState();
		if (!bIsRunningStartupDialog && NewUserTipState == TEXT("1"))
		{
			const FString StoreId = TEXT("Epic Games");
			const FString SectionName = TEXT("Unreal Engine/Editor");
			const FString KeyName = TEXT("OneTimeIndustryQueryShown");

			const FString FallbackIniLocation = TEXT("/Script/UnrealEd.EditorSettings");
			const FString FallbackIniKey = TEXT("OneTimeIndustryQueryShownFallback");

			FString CurrentState = UStatusBarSubsystem::GetOneTimeStateWithFallback(StoreId, SectionName, KeyName, FallbackIniLocation, FallbackIniKey);

			if (CurrentState != TEXT("1"))
			{
				SOneTimeIndustryQuery::Show(ParentWindow);
				SetOneTimeStateWithFallback(StoreId, SectionName, KeyName, FallbackIniLocation, FallbackIniKey);
			}
		}
	}
	// Ignore this if the main frame gets recreated this session
	IMainFrameModule::Get().OnMainFrameCreationFinished().RemoveAll(this);
}

const FString UStatusBarSubsystem::GetOneTimeStateWithFallback(const FString StoreId, const FString SectionName, const FString KeyName, const FString FallbackIniLocation, const FString FallbackIniKey)
{
	// Its important that this new user message does not appear after the first launch so we store it in a more permanent place
	FString CurrentState = TEXT("0");
	if (!FPlatformMisc::GetStoredValue(StoreId, SectionName, KeyName, CurrentState))
	{
		// As a fallback where the registry was not readable or writable, save a flag in the editor ini. This will be less permanent as the registry but will prevent 
		// the notification from appearing on every launch
		GConfig->GetString(*FallbackIniLocation, *FallbackIniKey, CurrentState, GEditorSettingsIni);
	}
	return CurrentState;
}

void UStatusBarSubsystem::SetOneTimeStateWithFallback(const FString StoreId, const FString SectionName, const FString KeyName, const FString FallbackIniLocation, const FString FallbackIniKey)
{
	// Write that we've shown the notification
	if (!FPlatformMisc::SetStoredValue(StoreId, SectionName, KeyName, TEXT("1")))
	{
		// Use fallback
		GConfig->SetString(*FallbackIniLocation, *FallbackIniKey, TEXT("1"), GEditorSettingsIni);
	}
}

bool UStatusBarSubsystem::ForEachStatusBar(FName StatusBarName, TFunctionRef<bool(const TSharedRef<SStatusBar>&)> Func) const
{
	// Snapshot first: Func runs editor code that can add or remove status bars mid-visit - dismissing a drawer restores
	// focus, which foregrounds a tab and builds a bar. Pinning each bar also keeps it alive for the whole visit.
	TArray<TSharedRef<SStatusBar>> BarsToVisit;
	if (const TArray<FStatusBarData>* Bars = StatusBars.Find(StatusBarName))
	{
		BarsToVisit.Reserve(Bars->Num());
		for (const FStatusBarData& Data : *Bars)
		{
			if (TSharedPtr<SStatusBar> StatusBar = Data.StatusBarWidget.Pin())
			{
				BarsToVisit.Add(StatusBar.ToSharedRef());
			}
		}
	}

	for (const TSharedRef<SStatusBar>& StatusBar : BarsToVisit)
	{
		if (Func(StatusBar))
		{
			return true;
		}
	}

	return false;
}

bool UStatusBarSubsystem::ForEachStatusBar(TFunctionRef<bool(const FStatusBarData&, const TSharedRef<SStatusBar>&)> Func) const
{
	// Snapshot before visiting, for the same reason as the per-name overload above.
	TArray<TPair<FStatusBarData, TSharedRef<SStatusBar>>> BarsToVisit;
	for (const TPair<FName, TArray<FStatusBarData>>& OuterPair : StatusBars)
	{
		for (const FStatusBarData& Data : OuterPair.Value)
		{
			if (TSharedPtr<SStatusBar> StatusBar = Data.StatusBarWidget.Pin())
			{
				BarsToVisit.Emplace(Data, StatusBar.ToSharedRef());
			}
		}
	}

	for (const TPair<FStatusBarData, TSharedRef<SStatusBar>>& BarToVisit : BarsToVisit)
	{
		if (Func(BarToVisit.Key, BarToVisit.Value))
		{
			return true;
		}
	}
	return false;
}

TSharedRef<SWidget> UStatusBarSubsystem::OnGetContentBrowser()
{
	CreateContentBrowserIfNeeded();

	return StatusBarContentBrowser.ToSharedRef();
}

void UStatusBarSubsystem::OnContentBrowserOpened(FName /*StatusBarWithDrawerName*/, TWeakPtr<SStatusBar> OpenerBar)
{
	SNewUserTipNotification::Dismiss();

	if (const TSharedPtr<SStatusBar> Opener = OpenerBar.Pin())
	{
		ForEachStatusBar([&Opener](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
		{
			if (StatusBarPinned != Opener || StatusBarPinned->IsAnyOtherDrawerOpened(StatusBarDrawerIds::ContentBrowser))
		{
			StatusBarPinned->CloseDrawerImmediately();
		}
		return false;
	});
	}

	IContentBrowserSingleton& ContentBrowserSingleton = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get();;

	// Cache off the previously focused widget so we can restore focus if the user hits the focus key again
	PreviousKeyboardFocusedWidget = FSlateApplication::Get().GetKeyboardFocusedWidget();

	ContentBrowserSingleton.FocusContentBrowserSearchField(StatusBarContentBrowser);
}

void UStatusBarSubsystem::OnContentBrowserDismissed(const TSharedPtr<SWidget>& NewlyFocusedWidget)
{
	if (PreviousKeyboardFocusedWidget.IsValid() && !NewlyFocusedWidget.IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(PreviousKeyboardFocusedWidget.Pin());
	}

	IContentBrowserSingleton& ContentBrowserSingleton = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get();;
	ContentBrowserSingleton.SaveContentBrowserSettings(StatusBarContentBrowser);

	PreviousKeyboardFocusedWidget.Reset();
}

void UStatusBarSubsystem::HandleDeferredOpenContentBrowser(TSharedPtr<SWindow> ParentWindow)
{
	ForEachStatusBar([&ParentWindow](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		if (!UE::StatusBarSubsystem::Private::IsStatusBarForegroundInWindow(StatusBarPinned, ParentWindow))
		{
			return false;
		}

		StatusBarPinned->OpenDrawer(StatusBarDrawerIds::ContentBrowser);
		return true;
	});
}

TSharedRef<SWidget> UStatusBarSubsystem::OnGetOutputLog()
{
	FOutputLogModule& OutputLogModule = FModuleManager::Get().LoadModuleChecked<FOutputLogModule>("OutputLog"); 

	if (!StatusBarOutputLog)
	{
		StatusBarOutputLog = OutputLogModule.MakeOutputLogDrawerWidget(FSimpleDelegate::CreateUObject(this, &UStatusBarSubsystem::OnDebugConsoleDrawerClosed));
	}

	return StatusBarOutputLog.ToSharedRef();
}

void UStatusBarSubsystem::OnOutputLogOpened(FName /*StatusBarWithDrawerName*/, TWeakPtr<SStatusBar> OpenerBar)
{
	// The output log drawer is a shared resource and shouldn't be in the layout twice, so close it everywhere
	// except the bar that just opened it. Bars of one editor share a name, so identify the opener by widget
	// instance rather than by name.
	// If the opener has already gone away, skip dismissal rather than risk closing the just-opened drawer.
	if (const TSharedPtr<SStatusBar> Opener = OpenerBar.Pin())
	{
		ForEachStatusBar([&Opener](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
		{
			if (StatusBarPinned != Opener || StatusBarPinned->IsAnyOtherDrawerOpened(StatusBarDrawerIds::OutputLog))
		{
			StatusBarPinned->CloseDrawerImmediately();
		}
		return false;
	});
	}
	FOutputLogModule& OutputLogModule = FModuleManager::Get().LoadModuleChecked<FOutputLogModule>("OutputLog");
	OutputLogModule.FocusOutputLogConsoleBox(StatusBarOutputLog.ToSharedRef());
}

void UStatusBarSubsystem::OnOutputLogDismised(const TSharedPtr<SWidget>& NewlyFocusedWidget)
{
	if (PreviousKeyboardFocusedWidget.IsValid() && !NewlyFocusedWidget.IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(PreviousKeyboardFocusedWidget.Pin());
	}

	PreviousKeyboardFocusedWidget.Reset();

}

void UStatusBarSubsystem::OnDebugConsoleDrawerClosed()
{
	ForEachStatusBar([this](const FStatusBarData&, const TSharedRef<SStatusBar>& StatusBarPinned)
	{
		if (!StatusBarPinned->IsDrawerOpened(StatusBarDrawerIds::OutputLog))
		{
			return false;
		}

		if (TSharedPtr<SDockTab> ParentTab = StatusBarPinned->GetParentTab())
		{
			if (TSharedPtr<SWindow> ParentWindow = ParentTab->GetParentWindow())
			{
				ToggleDebugConsole(ParentWindow.ToSharedRef());
			}
		}
		return true;
	});
}

#undef LOCTEXT_NAMESPACE
