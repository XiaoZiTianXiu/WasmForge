// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPanel.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasVersionManager.h"
#include "SWebBrowser.h"
#include "IWebBrowserWindow.h"
#include "WebBrowserModule.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SWindow.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/UnrealCanvasHolePunchViewport.h"
#include "HolePunch/UnrealCanvasPunchMediaKinds.h"
#include "HolePunch/SUnrealCanvasHolePunchMedia.h"
#include "HolePunch/SUnrealCanvasHolePunchWipe.h"
#include "HolePunch/SUnrealCanvasHolePunchSurfaces.h"
#include "HolePunch/SUnrealCanvasPunchCutout.h"
#include "UnrealCanvasHostBinding.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Async/Async.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "UnrealCanvasVersionDropdown.h"
#include "Install/UnrealCanvasAssetInstaller.h"
#include "Install/UnrealCanvasAssetPlan.h"
#include "Install/UnrealCanvasInstaller.h"
#include "Install/UnrealCanvasInstallState.h"
#include "Install/UnrealCanvasInstallDecision.h"
#include "SUnrealCanvasComponentsDialog.h"
#include "Algo/AllOf.h"
#include "Misc/App.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasPanel"

void SUnrealCanvasPanel::Construct(const FArguments& InArgs)
{
	UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasBridge] Opening Unreal Canvas panel, target server: %ls", *GetServerURL());

	// Build version dropdown options
	BuildVersionOptions();

	const bool bWebAvailable =
		IWebBrowserModule::IsAvailable() && IWebBrowserModule::Get().IsWebModuleAvailable();

	ChildSlot
	[
		SNew(SVerticalBox)

		// Toolbar — always constructed; visibility tracks bShowVersionToolbar so the
		// user can toggle it from settings without reopening the panel.
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBox)
			.Visibility_Lambda([]() -> EVisibility
			{
				return GetDefault<UUnrealCanvasBridgeSettings>()->bShowVersionToolbar
					? EVisibility::Visible
					: EVisibility::Collapsed;
			})
			[
				BuildToolbar()
			]
		]

		// Collapsed unless a newer Unreal Canvas build than the installed one waits in the
		// Perforce workspace; the install card only covers having no build at all.
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildUpdateBanner()
		]

		// Collapsed unless the release's optional components are missing on disk.
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildComponentsBanner()
		]

		// The browser lives inside a swappable SBox host. It holds the waiting
		// placeholder until a readiness probe confirms the server is serving,
		// the live SWebBrowser once ready, and the fullscreen restore-hint while
		// the browser is reparented into the fullscreen window.
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(BrowserHost, SBox)
		]
	];

	if (!bWebAvailable)
	{
		BrowserHost->SetContent(
			SNew(STextBlock)
			.Text(LOCTEXT("WebBrowserModuleUnavailable", "Unable display the Unreal Canvas web content"))
			.Font(FAppStyle::GetFontStyle("BoldFont")));
		return;
	}

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");

	// Seed the initial view from the module's current state — the panel may be
	// opened long after the server already became ready or failed, so we can't
	// assume a fresh start.
	if (Module && Module->GetServerState() == EUnrealCanvasServerState::Failed)
	{
		ShowErrorState(Module->GetServerStateReason());
	}
	else
	{
		EnterWaitingState();
	}

	// React to lifecycle transitions: spinner while Starting, error card on
	// Failed, and re-poll on Ready (the poll confirms the URL serves, then loads).
	if (Module)
	{
		OnServerStateChangedHandle = Module->OnServerStateChanged().AddLambda(
			[this](EUnrealCanvasServerState State, FText Reason)
		{
			if (State == EUnrealCanvasServerState::Failed)
			{
				ShowErrorState(Reason);
			}
			else if (State == EUnrealCanvasServerState::Ready)
			{
				ShowReadyServer();
			}
			else
			{
				EnterWaitingState();
			}

			if (CurrentVersionTextBlock.IsValid())
			{
				CurrentVersionTextBlock->SetText(GetCurrentVersionText());
			}

			// A restart can follow a rescan that found a newly installed build.
			RefreshVersionOptionsIfChanged();

			// A restart may run a different build, and a finished install changes
			// what counts as installed.
			RefreshUpdateOffer();
			RefreshComponentsOffer();
		});

		OnRemoteVersionsChangedHandle = Module->OnRemoteVersionsChanged().AddLambda([this]()
		{
			RefreshVersionOptionsIfChanged();
		});

		OnInstallFinishedHandle = Module->GetInstaller().OnInstallFinished().AddLambda(
			[this](bool bSuccess, FText Reason)
		{
			const bool bWasInstalling = bInstalling;
			bInstalling = false;
			bInstallAttemptFailed = !bSuccess;

			FUnrealCanvasBridgeModule* LocalModule = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");

			// A release picked from the version dropdown is pinned now that it exists.
			// The module's rescan reads the pin when it resolves, on a later tick, so it
			// runs this build whichever handler hears the install first.
			if (!PendingReleasePick.IsEmpty())
			{
				if (bSuccess && LocalModule)
				{
					// The version the installer produced, which a sync since the dropdown was
					// built may have moved past the picked entry's name.
					UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();
					Settings->VersionSelectionMode = EUnrealCanvasVersionSelectionMode::Pinned;
					Settings->SelectedVersionFolder = LocalModule->GetInstaller().GetLastInstallVersion();
					Settings->SaveConfig();

					// The dropdown still holds the entry that was picked; it is installed now.
					for (const TSharedPtr<FUnrealCanvasVersionInfo>& Option : VersionOptions)
					{
						if (Option.IsValid() && Option->FolderName == PendingReleasePick)
						{
							Option->bNotInstalled = false;
						}
					}
				}
				else if (VersionComboBox.IsValid())
				{
					// The combo ignores picking its current item again, so let a retry through.
					VersionComboBox->ClearSelection();
				}
				PendingReleasePick.Reset();
			}

			// Now, not at the restart: until then the banner would offer the version just installed.
			RefreshUpdateOffer();
			RefreshComponentsOffer();

			// The installing card replaced the page of a server that kept running (an
			// update): put the page back whatever the outcome. A restart that follows
			// swaps in the waiting card itself. An immediate rejection never swapped it out.
			if (bWasInstalling && LocalModule && LocalModule->GetServerState() == EUnrealCanvasServerState::Ready
				&& WebBrowser.IsValid() && BrowserHost.IsValid() && !FullscreenWindow.IsValid())
			{
				BrowserHost->SetContent(BuildBrowserContent());
			}

			// An update held for the user is not offered its optional components either:
			// that dialog is modal, and the point of holding is not to interrupt.
			if (bSuccess && LocalModule
				&& LocalModule->GetInstaller().GetLastInstallVersion() != LocalModule->GetPendingUpdateVersion())
			{
				// The module's own handler moves the pin, rescans and restarts onto the
				// new build, so that happens with no panel open too. The panel only offers
				// the optional components, which may need a consent dialog.
				const TOptional<UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo> Installed = UE::UnrealCanvasBridge::LoadBuildManifest(
					FPaths::Combine(UE::UnrealCanvasBridge::GetInstallRoot(), LocalModule->GetInstaller().GetLastInstallVersion()));
				if (Installed.IsSet())
				{
					BeginAssetInstall(Installed.GetValue(), Installed->Version, /*bAskedFor=*/false);
				}
			}
			else if (LocalModule && LocalModule->GetServerState() == EUnrealCanvasServerState::Ready)
			{
				// A failed update leaves the running build serving, so it gets a
				// notification rather than the "failed to start" card.
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasPanel] Unreal Canvas could not be updated: %ls", *Reason.ToString());

				// A failed bootstrap run appends its output, which has no blank lines, after
				// one; the log has all of it. An immediate rejection appends nothing, so its
				// whole text stays, such as the missing zip's path and sync command.
				FString Summary = Reason.ToString();
				FString WithoutOutput;
				if (bWasInstalling
					&& Summary.Split(TEXT("\n\n"), &WithoutOutput, nullptr, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
				{
					Summary = MoveTemp(WithoutOutput);
				}
				FNotificationInfo Info(FText::Format(
					LOCTEXT("UnrealCanvasUpdateFailed", "Unreal Canvas could not be updated: {0}\nThe Output Log has the details."),
					FText::FromString(Summary.Left(600))));
				Info.ExpireDuration = 10.0f;
				Info.bUseSuccessFailIcons = true;
				const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
				if (Item.IsValid())
				{
					Item->SetCompletionState(SNotificationItem::CS_Fail);
				}
			}
			else
			{
				ShowErrorState(Reason);
			}
		});

		// The components banner goes away once their download finishes, and stays for
		// whatever a failed one left missing.
		OnAssetInstallFinishedHandle = Module->GetAssetInstaller().OnAssetInstallFinished().AddLambda(
			[this](bool /*bSuccess*/, FText /*Reason*/)
			{
				RefreshComponentsOffer();
			});

		RefreshUpdateOffer();
		RefreshComponentsOffer();
	}
}

SUnrealCanvasPanel::~SUnrealCanvasPanel()
{
	if (HolePunchBinding.IsValid())
	{
		HolePunchBinding->MarkLive(false);
	}

	// If the tab is closed while fullscreen, tear down the borderless window so
	// it doesn't leak as an orphaned topmost window. The browser widget dies
	// with the panel either way; we just need the window gone.
	if (FullscreenWindow.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().RequestDestroyWindow(FullscreenWindow.ToSharedRef());
		FullscreenWindow.Reset();
	}

	// Unbind from server state-changed delegate
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (Module && OnServerStateChangedHandle.IsValid())
	{
		Module->OnServerStateChanged().Remove(OnServerStateChangedHandle);
	}

	if (Module && OnInstallFinishedHandle.IsValid())
	{
		Module->GetInstaller().OnInstallFinished().Remove(OnInstallFinishedHandle);
	}

	if (Module && OnAssetInstallFinishedHandle.IsValid())
	{
		Module->GetAssetInstaller().OnAssetInstallFinished().Remove(OnAssetInstallFinishedHandle);
	}

	if (Module && OnRemoteVersionsChangedHandle.IsValid())
	{
		Module->OnRemoteVersionsChanged().Remove(OnRemoteVersionsChangedHandle);
	}
}

FReply SUnrealCanvasPanel::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	return FReply::Handled();
}

FReply SUnrealCanvasPanel::OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	return FReply::Handled();
}

FReply SUnrealCanvasPanel::OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& InCharacterEvent)
{
	return FReply::Handled();
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildToolbar()
{
	auto DevModeVisibilityFunc = []()
	{
		if (const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>())
		{
			return Settings->bUseDeveloperMode ? EVisibility::Collapsed : EVisibility::Visible;
		}
		
		return EVisibility::Visible;
	};

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(FMargin(4.0f, 2.0f))
		[
			SNew(SHorizontalBox)

			// Current version label
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("VersionLabel", "Version:"))
				.Font(FAppStyle::GetFontStyle("NormalFont"))
			]

			// Current version value (updates dynamically)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SAssignNew(CurrentVersionTextBlock, STextBlock)
				.Text(this, &SUnrealCanvasPanel::GetCurrentVersionText)
				.Font(FAppStyle::GetFontStyle("BoldFont"))
				.ColorAndOpacity_Lambda([]()
				{
					const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					return Module && Module->FindNewerBuildThanActive().IsSet()
						? FAppStyle::Get().GetSlateColor("Colors.Warning")
						: FSlateColor::UseForeground();
				})
				.ToolTipText_Lambda([]()
				{
					const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					const TOptional<FUnrealCanvasVersionInfo> Newer = Module ? Module->FindNewerBuildThanActive() : TOptional<FUnrealCanvasVersionInfo>();
					return Newer.IsSet()
						? FText::Format(LOCTEXT("OlderBuildTooltip", "A newer build is available: {0}"), Newer->GetDisplayText())
						: FText::GetEmpty();
				})
			]

			// Spacer
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]

			// Shown whenever the running build is older than the newest release or main
			// build: a held update, a pin on an older build, or a newer build not fetched yet.
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Visibility_Lambda([]()
				{
					const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					return Module && Module->FindNewerBuildThanActive().IsSet() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.IsEnabled_Lambda([]()
				{
					FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					return Module && !Module->GetInstaller().IsInstalling();
				})
				.Text_Lambda([]()
				{
					FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					const TOptional<FUnrealCanvasVersionInfo> Newer = Module ? Module->FindNewerBuildThanActive() : TOptional<FUnrealCanvasVersionInfo>();
					if (!Module || !Newer.IsSet())
					{
						return FText::GetEmpty();
					}
					if (Module->GetInstaller().IsInstalling() && Module->GetInstaller().GetLastInstallVersion() == Newer->FolderName)
					{
						return FText::Format(LOCTEXT("DownloadingNewer", "Downloading {0}..."), FText::FromString(Newer->FolderName));
					}
					return FText::Format(LOCTEXT("ApplyUpdate", "Update to {0}"), FText::FromString(Newer->FolderName));
				})
				.ToolTipText_Lambda([]()
				{
					const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					const TOptional<FUnrealCanvasVersionInfo> Newer = Module ? Module->FindNewerBuildThanActive() : TOptional<FUnrealCanvasVersionInfo>();
					if (!Module || !Newer.IsSet())
					{
						return FText::GetEmpty();
					}
					const bool bPinned = GetDefault<UUnrealCanvasBridgeSettings>()->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned;
					const FText Download = Newer->bIsRemote
						? LOCTEXT("UpdateTooltipDownload", " It is downloaded from the build server first.")
						: FText::GetEmpty();
					return bPinned
						? FText::Format(LOCTEXT("UpdateTooltipPinned",
							"You are pinned to {0}, and {1} is newer. Click to move the pin to {1} and restart Unreal Canvas on it.{2} Save your graph changes first."),
							FText::FromString(Module->GetActiveVersionFolder()), FText::FromString(Newer->FolderName), Download)
						: FText::Format(LOCTEXT("UpdateTooltipLatest",
							"{0} is newer than the build running. Click to restart Unreal Canvas on it.{1} Save your graph changes first."),
							FText::FromString(Newer->FolderName), Download);
				})
				.OnClicked(this, &SUnrealCanvasPanel::OnApplyUpdateClicked)
			]

			// Refresh button (only show if not in developer mode)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SBox)
				.Visibility_Lambda(DevModeVisibilityFunc)
				[
					SNew(SButton)
					.Text_Lambda([this]()
					{
						return bIsRefreshing ? LOCTEXT("Refreshing", "Refreshing...") : LOCTEXT("Refresh", "Refresh");
					})
					.IsEnabled_Lambda([this]() { return !bIsRefreshing; })
					.ToolTipText(LOCTEXT("RefreshTooltip", "Refresh the version list from the builds folders"))
					.OnClicked(this, &SUnrealCanvasPanel::OnRefreshClicked)
				]
			]

			// Version dropdown (only show if not in developer mode)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SBox)
				.Visibility_Lambda(DevModeVisibilityFunc)
				.IsEnabled_Lambda([this]() { return !bIsRefreshing; })
				[
					FUnrealCanvasVersionDropdown::Make(
						&VersionOptions,
						FOnUnrealCanvasVersionPicked::CreateSP(this, &SUnrealCanvasPanel::OnVersionPicked),
						LOCTEXT("SelectVersion", "Switch Version..."),
						FString(),
						&VersionComboBox)
				]
			]
		];
}

FString SUnrealCanvasPanel::GetServerURL() const
{
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	FString URL = Settings ? Settings->UnrealCanvasServerURL : FString();
	if (URL.IsEmpty())
	{
		URL = TEXT("http://localhost:7777");
	}
	return URL;
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildWaitingWidget()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SCircularThrobber)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("WaitingForUnrealCanvas", "Waiting for Unreal Canvas to start"))
				.Font(FAppStyle::GetFontStyle("NormalFont"))
			]
		];
}

void SUnrealCanvasPanel::CreateBrowser(const FString& URL)
{
	// Capture a weak self (not raw `this`) in the console handler: it outlives
	// nothing here today, but a weak pin keeps it safe if a console message ever
	// arrives once the panel is torn down — no dependence on Slate's teardown
	// ordering staying synchronous.
	TWeakPtr<SUnrealCanvasPanel> WeakSelf = SharedThis(this);
	SAssignNew(WebBrowser, SWebBrowser)
		.InitialURL(URL)
		.ShowControls(false)
		.ShowAddressBar(false)
		.ShowErrorMessage(true)
		.SupportsTransparency(false)
		// Frames the page embeds, such as extension panels, get no window.ue.
		.JSBindingsInMainFrameOnly(true)
		.OnSuppressContextMenu_Lambda([]() -> bool { return true; })
		.OnConsoleMessage_Lambda([WeakSelf](const FString& Message, const FString& Source, int32 Line, EWebBrowserConsoleLogSeverity Severity)
			{
				// LEGACY true-fullscreen sentinel from older web builds (newer ones
				// call window.ue.<PageBindingName>.setfullscreen). Consume it here so it never
				// reaches the log forwarder below.
				if (TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin(); Self.IsValid() && Self->HandleFullscreenSentinel(Message)) { return; }
				if (TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin(); Self.IsValid() && Self->SceneReview.IsValid() && Self->SceneReview->HandleConsoleMessage(Message)) { return; }

				// Suppress harmless ResizeObserver noise from React/ReactFlow
				if (Message.Contains(TEXT("ResizeObserver"))) { return; }

				switch (Severity)
				{
				case EWebBrowserConsoleLogSeverity::Error:
				case EWebBrowserConsoleLogSeverity::Fatal:
					UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvas JS] %ls  (%ls:%d)", *Message, *Source, Line);
					break;
				case EWebBrowserConsoleLogSeverity::Warning:
					UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvas JS] %ls  (%ls:%d)", *Message, *Source, Line);
					break;
				default:
					UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvas JS] %ls", *Message);
					break;
				}
			});

	// Hole-punch spike: receive per-frame rect updates from the web probe.
	// bIsPermanent so the binding survives page reloads (server restarts).
	if (!HolePunchBinding.IsValid())
	{
		HolePunchBinding = TStrongObjectPtr<UUnrealCanvasHolePunchBinding>(NewObject<UUnrealCanvasHolePunchBinding>());
	}
	HolePunchBinding->MarkLive(true);
	HolePunchBinding->SetBrowserWidget(WebBrowser);
	WebBrowser->BindUObject(TEXT("holepunch"), HolePunchBinding.Get(), /*bIsPermanent*/ true);

	SceneReview = MakeShared<FUnrealCanvasSceneReview>(WebBrowser);
	if (!SceneReviewBinding.IsValid())
	{
		SceneReviewBinding = TStrongObjectPtr<UUnrealCanvasSceneReviewBinding>(NewObject<UUnrealCanvasSceneReviewBinding>());
		SceneReviewBinding->Handler = [WeakSelf](const FString& Json)
		{
			if (TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin(); Self.IsValid() && Self->SceneReview.IsValid())
			{
				Self->SceneReview->HandleJson(Json);
			}
		};
	}
	WebBrowser->BindUObject(TEXT("scenereview"), SceneReviewBinding.Get(), /*bIsPermanent*/ true);

	// Typed page->host requests. Delegates bind once, alongside the object's
	// creation, so a re-created browser cannot stack a second subscriber.
	if (!HostBinding.IsValid())
	{
		HostBinding = TStrongObjectPtr<UUnrealCanvasHostBinding>(NewObject<UUnrealCanvasHostBinding>());
		HostBinding->OnRestartRequested.AddLambda([WeakSelf]()
		{
			if (TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin()) { Self->OnHostRestartRequested(); }
		});
		HostBinding->OnFullscreenRequested.AddLambda([WeakSelf](bool bEnabled)
		{
			if (TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin()) { Self->SetFullscreen(bEnabled); }
		});
	}
	WebBrowser->BindUObject(UE::UnrealCanvas::ExternalNames::PageBindingName, HostBinding.Get(), /*bIsPermanent*/ true);

	if (!DropBinding.IsValid())
	{
		DropBinding = TStrongObjectPtr<UUnrealCanvasDropBinding>(NewObject<UUnrealCanvasDropBinding>());
	}
	WebBrowser->BindUObject(TEXT("drop"), DropBinding.Get(), /*bIsPermanent*/ true);
}

/** Which of the punch overlay's two content tiers draws the current view kind.
 *  One predicate, read from both slots, so they can never both show or both hide. */
static EVisibility UnrealCanvasPunchTierVisibility(
	const TWeakObjectPtr<UUnrealCanvasHolePunchBinding>& WeakBinding, bool bMediaTier)
{
	const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
	const bool bMediaOwns = Binding && FUnrealCanvasPunchMediaKinds::Contains(Binding->GetLatest().View);
	return (bMediaOwns == bMediaTier) ? EVisibility::Visible : EVisibility::Collapsed;
}

/** A wipe's widgets: `Shown` while the latest rect is a wipe, else collapsed. */
static EVisibility UnrealCanvasPunchWipeVisibility(const TWeakObjectPtr<UUnrealCanvasHolePunchBinding>& WeakBinding, EVisibility Shown)
{
	const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
	return Binding && Binding->ShowsWipe() ? Shown : EVisibility::Collapsed;
}

/** Slate local units per CSS pixel of the page. CEF lays the page out at the browser's
 *  local size times its geometry scale over devicePixelRatio (the window's DPI), so the
 *  two units differ by the editor's Application Scale. */
static float UnrealCanvasPunchCssToLocal(const TWeakPtr<SWidget>& WeakBrowser, float Dpr)
{
	const TSharedPtr<SWidget> Browser = WeakBrowser.Pin();
	const float Scale = Browser.IsValid() ? Browser->GetTickSpaceGeometry().Scale : 0.0f;
	return (Scale > 0.0f && Dpr > 0.0f) ? Dpr / Scale : 1.0f;
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildBrowserContent()
{
	// WEAK capture for every attribute lambda below: this overlay tree moves
	// into the top-level fullscreen SWindow on F11, whose deferred destroy
	// (RequestDestroyWindow) can outlive the panel by a tick — attribute
	// evaluation on a raw `this` in that gap is a use-after-free. The binding
	// is a UObject, so a weak object ptr degrades safely to null.
	const TWeakObjectPtr<UUnrealCanvasHolePunchBinding> WeakBinding(HolePunchBinding.Get());
	const TWeakPtr<SWidget> WeakBrowser = WebBrowser;
	// Where this panel's slot 0 renders inside the punch, below its toolbar (a
	// mesh wipe). Filled once the tree below is built.
	const TSharedRef<TWeakPtr<SUnrealCanvasHolePunchViewport>> Leader = MakeShared<TWeakPtr<SUnrealCanvasHolePunchViewport>>();
	const auto LeaderRenderInsets = [Leader]() -> FMargin
	{
		const TSharedPtr<SUnrealCanvasHolePunchViewport> Viewport = Leader->Pin();
		return Viewport.IsValid() ? Viewport->GetRenderInsets() : FMargin(0.0f);
	};
	TSharedPtr<SUnrealCanvasHolePunchViewport> LeaderViewport;
	// Hole-punch spike: browser with the rect-tracked native preview overlaid.
	// The overlay is hit-testable, so input INSIDE the punched rect drives the
	// editor viewport (orbit/zoom/pan) while everything outside stays with the
	// browser; the probe only punches already-selected mesh/splat surfaces, so
	// the selecting click always lands on the DOM first. The probe's CSS px are
	// converted to Slate local units (UnrealCanvasPunchCssToLocal). Clipped to the
	// browser's box: a surface the page scrolled partly out of view would draw
	// over the panel's own chrome.
	const TSharedRef<SWidget> Layers = SNew(SOverlay)
		.Clipping(EWidgetClipping::ClipToBounds)
		+ SOverlay::Slot()
		[
			WebBrowser.ToSharedRef()
		]
		+ SOverlay::Slot()
		[
			SNew(SConstraintCanvas)
			+ SConstraintCanvas::Slot()
			.Anchors(FAnchors(0.f, 0.f, 0.f, 0.f))
			.Alignment(FVector2D::ZeroVector)
			.AutoSize(false)
			// Point anchors: Offset = (Left, Top, Width, Height). Rect geometry
			// is applied a small WALL-CLOCK delay late (UnrealCanvas.HolePunch.DelaySeconds
			// — seconds, not frames, so it stays correct under t.MaxFPS caps),
			// keeping the overlay in phase with CEF's slower paint→texture path
			// instead of leading it during zoom.
			.Offset(TAttribute<FMargin>::CreateLambda([WeakBinding, WeakBrowser]() -> FMargin
			{
				const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
				if (!Binding)
				{
					return FMargin(0.f, 0.f, 0.f, 0.f);
				}
				const FUnrealCanvasHolePunchRect R =
					Binding->GetDelayed(UUnrealCanvasHolePunchBinding::GetConfiguredDelay());
				const float CssToLocal = UnrealCanvasPunchCssToLocal(WeakBrowser, R.Dpr);
				return FMargin(R.Pos.X * CssToLocal, R.Pos.Y * CssToLocal, R.Size.X * CssToLocal, R.Size.Y * CssToLocal);
			}))
			[
				SNew(SUnrealCanvasPunchCutout)
				// The page's boxes over the surface, delayed with its geometry so a menu's cut lands with the menu.
				.Covers_Lambda([WeakBinding]() -> TArray<FBox2f>
				{
					const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
					return Binding ? Binding->GetDelayedCovers(0, UUnrealCanvasHolePunchBinding::GetConfiguredDelay()) : TArray<FBox2f>();
				})
				.Visibility_Lambda([WeakBinding]() -> EVisibility
				{
					const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
					if (!Binding)
					{
						return EVisibility::Collapsed;
					}
					const FUnrealCanvasHolePunchRect R =
						Binding->GetDelayed(UUnrealCanvasHolePunchBinding::GetConfiguredDelay());
					// Staleness guard: if the probe stops (page reload, tab
					// gone), hide rather than freeze on the last rect. Frames
					// as well as wall-clock: a >1s synchronous game-thread task
					// (urgent conversion) starves CEF dispatch and Slate paint
					// TOGETHER, so on resume the wall clock alone would collapse
					// the punch mid-maximize for the frames until the queued
					// rects drain.
					const bool bFresh = (FPlatformTime::Seconds() - R.ReceivedAt) < 1.0
						|| (GFrameCounter - R.ReceivedFrame) <= 5;
					// Hit-testable whenever punched: the viewport behaves like
					// any UE viewport (RMB+WASD fly, Alt+LMB orbit, wheel).
					// Selection stays coherent — only already-selected
					// surfaces punch, so the selecting click lands on the DOM.
					// Maximized targets mount IMMEDIATELY (before the settle
					// gate lifts) so the black curtain covers the transition.
					// Graph punches additionally wait for CONTENT-READY (the
					// async conversion cache means visible ≠ loaded) — the
					// web thumbnail beneath covers the conversion window.
					const bool bReady = Binding->IsContentReadyForLatest();
					// A failure DROPS the maximized arm: that arm mounts the
					// (hit-testable) punch behind an opaque curtain before content
					// is ready, and a signature whose attempt failed would
					// otherwise trap the mouse over a grey rectangle that stays.
					const bool bFailed = Binding->IsContentFailedForLatest();
					const bool bShow = (R.bVisible && bReady) || (R.bMaximized && !bFailed && R.Size.X > 1.0f);
					if (!bShow || !bFresh)
					{
						return EVisibility::Collapsed;
					}
					// The 2D media tier takes no input: the page under it handles
					// a click (play), a drag (the node, or a wipe's divider), the
					// wheel and the context menu, as it does over a DOM video. Only
					// the 3D tier uses the pointer itself, for the camera.
					return FUnrealCanvasPunchMediaKinds::Contains(R.View) ? EVisibility::HitTestInvisible : EVisibility::Visible;
				})
				[
					SNew(SOverlay)
					// Two content tiers, exactly one visible: the 3D preview
					// scene (mesh, splat, uasset) and the 2D media surface
					// (video). Which one owns a view kind is
					// FUnrealCanvasPunchMediaKinds, the same predicate the viewport
					// client uses to stay out of the media tier's way.
					// Visibility lives on wrapper boxes rather than on the tier
					// widgets: SEditorViewport::Construct does not forward the
					// named Visibility argument, so setting it on the viewport
					// itself would silently do nothing.
					+ SOverlay::Slot()
					[
						SNew(SBox)
						.Visibility_Lambda([WeakBinding]() -> EVisibility
						{
							return UnrealCanvasPunchTierVisibility(WeakBinding, /*bMediaTier*/ false);
						})
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SAssignNew(LeaderViewport, SUnrealCanvasHolePunchViewport)
								.Binding(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>(HolePunchBinding.Get()))
								// Non-navigation keystrokes forward here: the web owns
								// shortcuts like spacebar-maximize even when the punch
								// has keyboard focus.
								.KeyForwardTarget(WebBrowser)
							]
							// A mesh wipe's second mesh, right of the divider, seen
							// through slot 0's camera. Input goes to slot 0. The wipe sits in
							// slot 0's render rect (its toolbar takes a band above the image),
							// so both sides render the same rect and the divider, labels and
							// grip stay below the toolbar.
							+ SOverlay::Slot()
							[
								SNew(SBox)
								.Visibility(EVisibility::SelfHitTestInvisible)
								.Padding_Lambda(LeaderRenderInsets)
								[
									SNew(SUnrealCanvasHolePunchWipe)
									.Visibility_Lambda([WeakBinding]()
									{
										return UnrealCanvasPunchWipeVisibility(WeakBinding, EVisibility::HitTestInvisible);
									})
									.Fraction_Lambda([WeakBinding]() -> float
									{
										const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
										return Binding ? Binding->GetWipeFraction() : 0.5f;
									})
									[
										SNew(SOverlay)
										+ SOverlay::Slot()
										[
											SNew(SUnrealCanvasHolePunchViewport)
											.Binding(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>(HolePunchBinding.Get()))
											.Slot(1)
										]
										// The B side's own wait: the punch background until
										// its mesh is ready, not whatever the viewport held last.
										+ SOverlay::Slot()
										[
											SNew(SBorder)
											.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
											.BorderBackgroundColor(UUnrealCanvasHolePunchBinding::PunchBackgroundColor())
											.Visibility_Lambda([WeakBinding]() -> EVisibility
											{
												const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
												return Binding && !Binding->IsWipeContentReady()
													? EVisibility::HitTestInvisible
													: EVisibility::Collapsed;
											})
										]
									]
								]
							]
							// Its divider drags here: the punch takes the pointer to
							// orbit, so the page's divider beneath cannot be reached.
							+ SOverlay::Slot()
							[
								SNew(SBox)
								.Visibility(EVisibility::SelfHitTestInvisible)
								.Padding_Lambda(LeaderRenderInsets)
								[
									SNew(SUnrealCanvasHolePunchWipeGrip)
									.Visibility_Lambda([WeakBinding]()
									{
										return UnrealCanvasPunchWipeVisibility(WeakBinding, EVisibility::SelfHitTestInvisible);
									})
									.Fraction_Lambda([WeakBinding]() -> float
									{
										const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
										return Binding ? Binding->GetWipeFraction() : 0.5f;
									})
									.KeyFocusTarget(WebBrowser)
									.OnDrag_Lambda([WeakBinding](float Fraction)
									{
										if (UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get())
										{
											Binding->SetDraggedWipeFraction(Fraction);
										}
									})
								]
							]
						]
					]
					+ SOverlay::Slot()
					[
						SNew(SBox)
						.Visibility_Lambda([WeakBinding]() -> EVisibility
						{
							return UnrealCanvasPunchTierVisibility(WeakBinding, /*bMediaTier*/ true);
						})
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SNew(SUnrealCanvasHolePunchMedia)
								.Binding(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>(HolePunchBinding.Get()))
							]
							// A wipe's second clip, right of the divider.
							+ SOverlay::Slot()
							[
								SNew(SUnrealCanvasHolePunchWipe)
								.Visibility_Lambda([WeakBinding]()
								{
									return UnrealCanvasPunchWipeVisibility(WeakBinding, EVisibility::HitTestInvisible);
								})
								.Fraction_Lambda([WeakBinding]() -> float
								{
									const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
									return Binding ? Binding->GetWipeFraction() : 0.5f;
								})
								[
									SNew(SUnrealCanvasHolePunchMedia)
									.Binding(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>(HolePunchBinding.Get()))
									.Slot(1)
								]
							]
						]
					]
					// Black curtain for maximized targets: opaque while the
					// content prepares (settle window, splat import), fading
					// out ~120ms after the punch goes live — which also
					// swallows the viewport's first frame, sampled from a
					// stale render target after a collapsed period.
					+ SOverlay::Slot()
					[
						SNew(SBorder)
						.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
						.Visibility(EVisibility::HitTestInvisible)
						.BorderBackgroundColor_Lambda([WeakBinding]() -> FSlateColor
						{
							const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
							if (!Binding)
							{
								return FLinearColor::Transparent;
							}
							const FUnrealCanvasHolePunchRect R =
								Binding->GetDelayed(UUnrealCanvasHolePunchBinding::GetConfiguredDelay());
							float Alpha = 0.f;
							if (R.bMaximized)
							{
								// Opaque until visible AND content-ready (the
								// conversion cache loads asynchronously), then
								// fade from whichever happened last.
								const bool bReady = Binding->IsContentReadyForLatest();
								if (R.bVisible && bReady)
								{
									const double RevealAt = FMath::Max(
										Binding->GetVisibleSinceAt(), Binding->GetContentReadyAt());
									Alpha = FMath::Clamp(1.0f - float((FPlatformTime::Seconds() - RevealAt) / 0.12), 0.0f, 1.0f);
								}
								else
								{
									Alpha = 1.0f;
								}
							}
							// Same grey as the punch viewport's void, so the
							// curtain-to-content reveal is a fade, not a color pop.
							FLinearColor Curtain = UUnrealCanvasHolePunchBinding::PunchBackgroundColor();
							Curtain.A = Alpha;
							return Curtain;
						})
					]
					// Capture flash: parity with the mesh viewer's whole-image
					// feedback. The web side can't provide it (its flash would
					// render UNDER the punch), so it lives here, driven by the
					// binding's last-capture timestamp.
					+ SOverlay::Slot()
					[
						SNew(SBorder)
						.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
						.Visibility(EVisibility::HitTestInvisible)
						.BorderBackgroundColor_Lambda([WeakBinding]() -> FSlateColor
						{
							const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
							const double T = Binding ? Binding->GetLastCaptureAt() : 0.0;
							const float Alpha = T > 0.0
								? FMath::Clamp(1.0f - float((FPlatformTime::Seconds() - T) / 0.35), 0.0f, 1.0f)
								: 0.0f;
							return FLinearColor(1.f, 1.f, 1.f, Alpha * 0.85f);
						})
					]
					// The surface's caption (a compare grid's tile name): the
					// page's own is under the punch.
					+ SOverlay::Slot()
					.HAlign(HAlign_Left)
					.VAlign(VAlign_Bottom)
					.Padding(6.0f)
					[
						SUnrealCanvasHolePunchSurfaces::MakeCaption(TAttribute<FString>::CreateLambda([WeakBinding]() -> FString
						{
							const UUnrealCanvasHolePunchBinding* Binding = WeakBinding.Get();
							return Binding ? Binding->GetLatest().Label : FString();
						}))
					]
				]
			]
		]
		// The punched surfaces after the first: a compare grid's other
		// mesh tiles, a split's other pane. One 3D viewport each.
		+ SOverlay::Slot()
		[
			SNew(SUnrealCanvasHolePunchSurfaces)
			.Visibility(EVisibility::SelfHitTestInvisible)
			.Binding(WeakBinding)
			.KeyForwardTarget(WebBrowser)
			.RectToOffset_Lambda([WeakBrowser](const FUnrealCanvasHolePunchRect& R) -> FMargin
			{
				const float CssToLocal = UnrealCanvasPunchCssToLocal(WeakBrowser, R.Dpr);
				return FMargin(R.Pos.X * CssToLocal, R.Pos.Y * CssToLocal, R.Size.X * CssToLocal, R.Size.Y * CssToLocal);
			})
		];
	*Leader = LeaderViewport;
	// Around the previews too: a 3D preview takes the pointer for its camera, so a drag over one reaches no widget
	// inside the browser's branch. The browser still takes the drop of an OS drag.
	return SNew(SUnrealCanvasDropPathTap)
		.Binding(TWeakObjectPtr<UUnrealCanvasDropBinding>(DropBinding.Get()))
		.Browser(WebBrowser)
		[
			Layers
		];
}

void SUnrealCanvasPanel::EnterWaitingState()
{
	bServerReady = false;

	// Invalidate any readiness probe still in flight from a prior wait so its
	// completion (against a now-stale URL) is ignored.
	++PollGeneration;

	// While fullscreen the browser lives in the fullscreen window and the host
	// shows the restore hint; leave both untouched and just poll+reload.
	if (BrowserHost.IsValid() && !FullscreenWindow.IsValid())
	{
		BrowserHost->SetContent(BuildWaitingWidget());
	}

	if (!PollTimerHandle.IsValid())
	{
		PollTimerHandle = RegisterActiveTimer(
			0.5f, FWidgetActiveTimerDelegate::CreateSP(this, &SUnrealCanvasPanel::PollServerReady));
	}

	// Probe immediately so an already-running server (the common case when the
	// tab is opened after startup) loads without a half-second placeholder flash.
	PollServerReady(0.0, 0.0f);
}

void SUnrealCanvasPanel::ShowReadyServer()
{
	// The ready event comes once the server has bound with every route live, so
	// there is nothing to confirm. A poll would go through UE's HTTP client, whose
	// completion waits for an editor frame: slow while the editor starts up.
	bServerReady = true;
	++PollGeneration; // ignore any poll still in flight
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasPanel] Server ready at %ls — loading browser.", *GetServerURL());
	ShowBrowser();
}

EActiveTimerReturnType SUnrealCanvasPanel::PollServerReady(double /*InCurrentTime*/, float /*InDeltaTime*/)
{
	if (bServerReady)
	{
		PollTimerHandle.Reset();
		return EActiveTimerReturnType::Stop;
	}

	if (bPollInFlight)
	{
		return EActiveTimerReturnType::Continue;
	}

	// A server the module launches reports Ready through OnServerStateChanged
	// (ShowReadyServer), and until then GetServerURL() still names the previous
	// session's address, where another server can answer. So probe only an
	// external developer-mode server, or one already ready when the panel opened.
	// The timer keeps running either way: it also keeps install progress painting.
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!GetDefault<UUnrealCanvasBridgeSettings>()->bUseDeveloperMode
		&& !(Module && Module->GetServerState() == EUnrealCanvasServerState::Ready))
	{
		return EActiveTimerReturnType::Continue;
	}

	bPollInFlight = true;
	const uint64 ThisGeneration = PollGeneration;
	const FString URL = GetServerURL();
	TWeakPtr<SUnrealCanvasPanel> WeakSelf = SharedThis(this);

	TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(URL);
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(5.0);
	Request->OnProcessRequestComplete().BindLambda(
		[WeakSelf, ThisGeneration, URL](FHttpRequestPtr, FHttpResponsePtr Resp, bool bSuccess)
	{
		TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		// Release the in-flight guard unconditionally, even on a superseded
		// generation. If we skip this on a stale probe, bPollInFlight stays
		// true forever and every subsequent PollServerReady tick short-circuits
		// — the panel then spins on the waiting spinner across the URL change
		// (server restart / version switch) even after the new server is Ready.
		// The generation guard below only needs to gate *state mutations* from
		// a stale probe, not this bookkeeping flag.
		Self->bPollInFlight = false;

		if (Self->PollGeneration != ThisGeneration)
		{
			return;
		}

		// 4xx/5xx (including the pre-ready 404) mean the app isn't serving yet;
		// a connection failure surfaces as bSuccess == false. Keep waiting until
		// the server answers with a success/redirect code.
		const int32 Code = Resp.IsValid() ? Resp->GetResponseCode() : 0;
		if (bSuccess && Code >= 200 && Code < 400)
		{
			Self->bServerReady = true;
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasPanel] Server ready at %ls (HTTP %d) — loading browser.", *URL, Code);
			Self->ShowBrowser();
		}
	});
	Request->ProcessRequest();

	return EActiveTimerReturnType::Continue;
}

void SUnrealCanvasPanel::ShowBrowser()
{
	const FString URL = GetServerURL();

	if (WebBrowser.IsValid())
	{
		WebBrowser->LoadURL(URL);
	}
	else
	{
		CreateBrowser(URL);
	}

	// Don't yank the browser out of the fullscreen window if a restart completed
	// while fullscreen; the host is showing the restore hint in that case.
	if (BrowserHost.IsValid() && !FullscreenWindow.IsValid())
	{
		BrowserHost->SetContent(BuildBrowserContent());
	}
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildErrorWidget(const FText& Reason)
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(24.0f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("UnrealCanvasFailedTitle", "Unreal Canvas failed to start"))
				.Font(FAppStyle::GetFontStyle("BoldFont"))
				.ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.4f, 0.4f)))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 16.0f)
			[
				SNew(STextBlock)
				.Text(Reason)
				.Font(FAppStyle::GetFontStyle("NormalFont"))
				.Justification(ETextJustify::Center)
				.WrapTextAt(560.0f)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(SButton)
				.Text(LOCTEXT("UnrealCanvasRetry", "Retry"))
				.ToolTipText(LOCTEXT("UnrealCanvasRetryTooltip", "Restart the Unreal Canvas server"))
				.OnClicked(this, &SUnrealCanvasPanel::OnRetryClicked)
			]
		];
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildInstallWidget(const FText& Headline)
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(24.0f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("UnrealCanvasInstallTitle", "Unreal Canvas is not installed"))
				.Font(FAppStyle::GetFontStyle("BoldFont"))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 16.0f)
			[
				SNew(STextBlock)
				.Text(Headline)
				.Font(FAppStyle::GetFontStyle("NormalFont"))
				.Justification(ETextJustify::Center)
				.WrapTextAt(560.0f)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(SButton)
				.Text(LOCTEXT("UnrealCanvasInstall", "Install Unreal Canvas"))
				.ToolTipText(LOCTEXT("UnrealCanvasInstallTooltip",
					"Extract the Unreal Canvas server included with the plugin into your user folder"))
				.OnClicked(this, &SUnrealCanvasPanel::OnInstallClicked)
			]
		];
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildInstallingWidget()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(24.0f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(STextBlock)
				.Font(FAppStyle::GetFontStyle("BoldFont"))
				.Text_Lambda([]()
				{
					// Re-fetch every tick instead of capturing the module pointer: this
					// lambda runs for as long as the card is on screen, and a captured
					// pointer would go dangling (not null) if the module unloads in the
					// meantime, turning GetInstaller() into a use-after-free. Matches the
					// OnInstallFinished handler in Construct().
					FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					return Module ? Module->GetInstaller().GetProgressMessage()
					              : LOCTEXT("UnrealCanvasInstalling", "Installing Unreal Canvas");
				})
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(320.0f)
				[
					SNew(SProgressBar)
					.Percent_Lambda([]()
					{
						// See the Text_Lambda above: re-fetch rather than capture, for the
						// same use-after-free reason.
						FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
						return Module ? Module->GetInstaller().GetProgress() : 0.0f;
					})
				]
			]
		];
}

FReply SUnrealCanvasPanel::OnInstallClicked()
{
	using namespace UE::UnrealCanvasBridge;

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module)
	{
		return FReply::Handled();
	}

	// An install already running was started from another panel, so adopt it rather
	// than starting another: BeginInstall's only false-without-broadcast path is
	// exactly this case, which would leave the click with no feedback whatsoever.
	// Reachable whenever this panel was opened after an install began, since the
	// installer outlives the panel by design.
	if (Module->GetInstaller().IsInstalling())
	{
		bInstalling = true;
		if (BrowserHost.IsValid() && !FullscreenWindow.IsValid())
		{
			BrowserHost->SetContent(BuildInstallingWidget());
		}
		return FReply::Handled();
	}

	const TOptional<FUnrealCanvasReleaseInfo> Manifest = LoadReleaseManifest();
	if (!Manifest.IsSet())
	{
		return FReply::Handled();
	}

	// The click is the consent: extraction reads the Perforce workspace and downloads
	// nothing, so a confirmation would only repeat the button. The models ask on their
	// own, and only for what has to be downloaded.
	FUnrealCanvasInstallState State = LoadInstallState();
	State.RecordConsent(Manifest->Version, /*bModelsTier=*/false);
	SaveInstallState(State);

	// The user is trying again; let a subsequent failure paint the error card
	// rather than being suppressed by the previous attempt's flag.
	bInstallAttemptFailed = false;

	// NOTE: BeginInstall may broadcast OnInstallFinished SYNCHRONOUSLY, before it
	// returns, for immediate rejections (missing zip, missing bootstrap, lock held
	// by another editor). Our handler therefore runs inside this call and has
	// already painted the failure card by the time we test the bool. Do not add
	// work here that assumes the delegate fires later.
	if (Module->GetInstaller().BeginInstall(Manifest.GetValue(), Module->GetActiveVersionFolder()))
	{
		bInstalling = true;
		if (BrowserHost.IsValid() && !FullscreenWindow.IsValid())
		{
			BrowserHost->SetContent(BuildInstallingWidget());
		}
	}
	return FReply::Handled();
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildUpdateBanner()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(FMargin(8.0f, 4.0f))
		.Visibility_Lambda([this]() -> EVisibility
		{
			const bool bOffered = !OfferedUpdateVersion.IsEmpty() && OfferedUpdateVersion != DismissedUpdateVersion;
			return bOffered && !bInstalling ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					return FText::Format(LOCTEXT("UnrealCanvasUpdateAvailable",
						"Unreal Canvas {0} is available. Updating restarts Unreal Canvas on it."),
						FText::FromString(OfferedUpdateVersion));
				})
				.Font(FAppStyle::GetFontStyle("NormalFont"))
				.AutoWrapText(true)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("UnrealCanvasUpdate", "Update"))
				.ToolTipText(LOCTEXT("UnrealCanvasUpdateTooltip",
					"Extract the newer Unreal Canvas server included with the plugin into your user folder, then restart Unreal Canvas on it"))
				.OnClicked(this, &SUnrealCanvasPanel::OnInstallClicked)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("UnrealCanvasUpdateDismiss", "Dismiss"))
				.ToolTipText(LOCTEXT("UnrealCanvasUpdateDismissTooltip", "Keep running the installed version"))
				.OnClicked(this, &SUnrealCanvasPanel::OnDismissUpdateClicked)
			]
		];
}

void SUnrealCanvasPanel::RefreshUpdateOffer()
{
	using namespace UE::UnrealCanvasBridge;

	OfferedUpdateVersion.Reset();

	// A panel opened while an install runs only learns of it from the installer.
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module || Module->GetInstaller().IsInstalling())
	{
		return;
	}

	const TOptional<FUnrealCanvasReleaseInfo> Manifest = Module->FindPerforceUpdate();
	if (!Manifest.IsSet())
	{
		return;
	}

	OfferedUpdateVersion = Manifest->Version;
}

FReply SUnrealCanvasPanel::OnDismissUpdateClicked()
{
	DismissedUpdateVersion = OfferedUpdateVersion;
	return FReply::Handled();
}

namespace
{
	/**
	 * The release's optional components this machine would have to download. Everything
	 * the manifest carries goes through FilterSelection, so nothing this platform has no
	 * descriptor for is listed, then SelectAssetsToDownload, so only what is missing is.
	 */
	TArray<FString> MissingComponentIds(
		const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
		const UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams& Params)
	{
		using namespace UE::UnrealCanvasBridge;

		// The editor's media jobs do the video work, and installing ffmpeg would still put patented codecs on the machine.
		const TCHAR* const SkippedAssetId = TEXT("ffmpeg");

		TArray<FString> AllIds;
		AllIds.Reserve(Manifest.Assets.Num());
		for (const FUnrealCanvasAssetItem& Item : Manifest.Assets)
		{
			if (Item.Id != SkippedAssetId)
			{
				AllIds.Add(Item.Id);
			}
		}
		return SelectAssetsToDownload(Manifest, FilterSelection(Manifest, AllIds, Params.PlatformKey), Params);
	}

	/** Re-fetched by every row, like the installing card's lambdas: a new run replaces
	 *  the items under an open list, so an index can go stale. */
	const UE::UnrealCanvasBridge::FUnrealCanvasAssetDownloadItem* FindDownloadItem(int32 Index)
	{
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		if (!Module)
		{
			return nullptr;
		}
		const TArray<UE::UnrealCanvasBridge::FUnrealCanvasAssetDownloadItem>& Items = Module->GetAssetInstaller().GetDownloadItems();
		return Items.IsValidIndex(Index) ? &Items[Index] : nullptr;
	}

	FText DescribeDownloadState(const UE::UnrealCanvasBridge::FUnrealCanvasAssetDownloadItem& Item)
	{
		using EState = UE::UnrealCanvasBridge::FUnrealCanvasAssetDownloadItem::EState;

		switch (Item.State)
		{
		case EState::Waiting:
			return LOCTEXT("UnrealCanvasComponentWaiting", "Waiting");
		case EState::Downloading:
			return FText::AsPercent(Item.Progress);
		case EState::Installed:
			return LOCTEXT("UnrealCanvasComponentInstalled", "Installed");
		case EState::Skipped:
			return LOCTEXT("UnrealCanvasComponentSkipped", "Skipped");
		case EState::Failed:
			return LOCTEXT("UnrealCanvasComponentFailed", "Failed");
		}
		return FText::GetEmpty();
	}

	/** The components banner's Details list: each item of the current or last download.
	 *  Built when it opens, with rows that read the installer live. */
	TSharedRef<SWidget> BuildDownloadList()
	{
		using namespace UE::UnrealCanvasBridge;
		using EState = FUnrealCanvasAssetDownloadItem::EState;

		TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
		for (int32 Index = 0; FindDownloadItem(Index); ++Index)
		{
			Rows->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 2.0f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([Index]()
					{
						const FUnrealCanvasAssetDownloadItem* Live = FindDownloadItem(Index);
						return Live ? FText::FromString(Live->Label) : FText::GetEmpty();
					})
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(16.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text_Lambda([Index]()
					{
						const FUnrealCanvasAssetDownloadItem* Live = FindDownloadItem(Index);
						return Live ? FText::AsMemory(static_cast<uint64>(Live->Size)) : FText::GetEmpty();
					})
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(120.0f)
					.Visibility_Lambda([Index]()
					{
						const FUnrealCanvasAssetDownloadItem* Live = FindDownloadItem(Index);
						return Live && Live->State == EState::Downloading ? EVisibility::Visible : EVisibility::Hidden;
					})
					[
						SNew(SProgressBar)
						.Percent_Lambda([Index]()
						{
							const FUnrealCanvasAssetDownloadItem* Live = FindDownloadItem(Index);
							return Live ? Live->Progress : 0.0f;
						})
					]
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBox)
					.MinDesiredWidth(64.0f)
					[
						SNew(STextBlock)
						.Text_Lambda([Index]()
						{
							const FUnrealCanvasAssetDownloadItem* Live = FindDownloadItem(Index);
							return Live ? DescribeDownloadState(*Live) : FText::GetEmpty();
						})
						.ToolTipText_Lambda([Index]()
						{
							const FUnrealCanvasAssetDownloadItem* Live = FindDownloadItem(Index);
							return Live && Live->State == EState::Skipped
								? LOCTEXT("UnrealCanvasComponentSkippedTooltip",
									"Not downloaded: already on disk, a file the installer did not write, or being downloaded by another editor")
								: FText::GetEmpty();
						})
					]
				]
			];
		}

		return SNew(SBox)
			.Padding(8.0f)
			.MinDesiredWidth(420.0f)
			[
				Rows
			];
	}
}

TSharedRef<SWidget> SUnrealCanvasPanel::BuildComponentsBanner()
{
	// The lambdas re-fetch the module rather than capture it, like the installing card's.
	auto IsDownloading = []()
	{
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		return Module && Module->GetAssetInstaller().IsInstalling();
	};

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(FMargin(8.0f, 4.0f))
		.Visibility_Lambda([this, IsDownloading]() -> EVisibility
		{
			// A download in progress shows here too: the notification that announces it
			// is the only other sign of it, and it fades.
			const bool bOffered = bComponentsOffered && !bComponentsDismissed && !bInstalling;
			return bOffered || IsDownloading() ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([IsDownloading]()
				{
					if (!IsDownloading())
					{
						return LOCTEXT("UnrealCanvasComponentsMissing",
							"Some of Unreal Canvas's optional components are not installed, so the nodes that need them may not run.");
					}
					FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
					const FText Message = Module->GetAssetInstaller().GetProgressMessage();
					if (Message.IsEmpty())
					{
						return LOCTEXT("UnrealCanvasComponentsStarting", "Starting the download of Unreal Canvas's optional components");
					}
					return FText::Format(LOCTEXT("UnrealCanvasComponentsDownloading", "{0}  ({1})"),
						Message, FText::AsPercent(Module->GetAssetInstaller().GetProgress()));
				})
				.Font(FAppStyle::GetFontStyle("NormalFont"))
				.AutoWrapText(true)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(240.0f)
				.Visibility_Lambda([IsDownloading]()
				{
					return IsDownloading() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					SNew(SProgressBar)
					.Percent_Lambda([]()
					{
						FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
						return Module ? Module->GetAssetInstaller().GetProgress() : 0.0f;
					})
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SComboButton)
				.Visibility_Lambda([]()
				{
					return FindDownloadItem(0) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.ButtonContent()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("UnrealCanvasComponentsDetails", "Details"))
				]
				.ToolTipText(LOCTEXT("UnrealCanvasComponentsDetailsTooltip", "Each component of the download, and how far along it is"))
				.OnGetMenuContent_Static(&BuildDownloadList)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Visibility_Lambda([IsDownloading]()
				{
					return IsDownloading() ? EVisibility::Collapsed : EVisibility::Visible;
				})
				.Text(LOCTEXT("UnrealCanvasComponentsDownload", "Download"))
				.ToolTipText(LOCTEXT("UnrealCanvasComponentsDownloadTooltip",
					"See which optional components are missing and download them"))
				.OnClicked(this, &SUnrealCanvasPanel::OnDownloadComponentsClicked)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f)
			[
				SNew(SButton)
				.Visibility_Lambda([IsDownloading]()
				{
					return IsDownloading() ? EVisibility::Collapsed : EVisibility::Visible;
				})
				.Text(LOCTEXT("UnrealCanvasComponentsDismiss", "Dismiss"))
				.ToolTipText(LOCTEXT("UnrealCanvasComponentsDismissTooltip", "Hide this until the Unreal Canvas panel is opened again"))
				.OnClicked(this, &SUnrealCanvasPanel::OnDismissComponentsClicked)
			]
		];
}

void SUnrealCanvasPanel::RefreshComponentsOffer()
{
	using namespace UE::UnrealCanvasBridge;

	bComponentsOffered = false;

	// Developer mode launches no server to hand these to.
	if (GetDefault<UUnrealCanvasBridgeSettings>()->bUseDeveloperMode)
	{
		return;
	}

	// During a server install the build that would run the download is being replaced;
	// the install's own offer follows it.
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module || Module->GetInstaller().IsInstalling())
	{
		return;
	}

	// The running build's own manifest when it has one (every build-server install
	// does), else the Binaries one, so the offer matches the components that build uses.
	const FString ActiveVersionFolder = Module->GetActiveVersionFolder();
	const FUnrealCanvasVersionInfo* Active = Module->VersionManager.FindVersion(ActiveVersionFolder);
	const TOptional<FUnrealCanvasReleaseInfo> Manifest = LoadBuildManifest(Active ? Active->FolderPath : FString());
	if (!Manifest.IsSet() || ActiveVersionFolder.IsEmpty())
	{
		return;
	}

	bComponentsOffered =
		MissingComponentIds(*Manifest, Module->BuildAssetInvocationParams(ActiveVersionFolder)).Num() > 0;
}

FReply SUnrealCanvasPanel::OnDownloadComponentsClicked()
{
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	const FUnrealCanvasVersionInfo* Active = Module ? Module->VersionManager.FindVersion(Module->GetActiveVersionFolder()) : nullptr;
	const TOptional<UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo> Manifest = UE::UnrealCanvasBridge::LoadBuildManifest(Active ? Active->FolderPath : FString());
	if (Module && Manifest.IsSet())
	{
		// The active build's runner, since the release itself may not be installed.
		BeginAssetInstall(Manifest.GetValue(), Module->GetActiveVersionFolder(), /*bAskedFor=*/true);
	}

	// Another editor may have installed them since the offer was made, in which case
	// the click found nothing to download and the banner has nothing left to offer.
	RefreshComponentsOffer();
	return FReply::Handled();
}

FReply SUnrealCanvasPanel::OnDismissComponentsClicked()
{
	bComponentsDismissed = true;
	return FReply::Handled();
}

TOptional<TArray<FString>> SUnrealCanvasPanel::PromptForAssetConsent(
	const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
	const TArray<FString>& OfferedIds,
	const UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams& Params,
	bool bAskedFor)
{
	using namespace UE::UnrealCanvasBridge;

	// Nobody is there to answer, and unlike FMessageDialog, which answers for itself
	// when unattended, a modal window would hold the editor until someone does. Nothing
	// is recorded, as for Not Now.
	if (FApp::IsUnattended())
	{
		return {};
	}

	// Asked every time, never skipped on an earlier agreement for this version: that
	// agreement covered the list shown then, and OfferedIds holds only what is
	// missing now, which can be more.
	const TArray<FUnrealCanvasAssetChoice> Choices = MakeAssetChoices(Manifest, OfferedIds, Params.PlatformKey);
	if (Choices.Num() == 0)
	{
		return {};
	}

	// Each update would otherwise reopen the dialog on rows the user already turned
	// down. The components banner's Download still shows them.
	const TArray<FString> DeclinedIds = LoadInstallState().DeclinedAssetIds;
	if (!bAskedFor && Algo::AllOf(Choices,
		[&DeclinedIds](const FUnrealCanvasAssetChoice& Choice) { return WasChoiceDeclined(Choice, DeclinedIds); }))
	{
		return {};
	}

	// A fullscreen panel is a topmost window of its own, which would cover a modal
	// parented to the docked one and leave the editor blocked behind it.
	const TSharedPtr<const SWidget> DialogParent = FullscreenWindow.IsValid()
		? TSharedPtr<const SWidget>(FullscreenWindow)
		: TSharedPtr<const SWidget>(AsShared());
	FUnrealCanvasComponentsAnswer Answer = SUnrealCanvasComponentsDialog::Ask(Manifest, Choices, DeclinedIds, Params, DialogParent);
	if (!Answer.bAnswered)
	{
		// The checkboxes still hold their defaults, which are not an answer to save.
		return {};
	}

	// The checkboxes are kept however the dialog closed, since unticking every row and
	// closing is how a user turns them all down. Only Download is consent.
	// Loaded again: every editor on the machine shares the file, and the dialog can
	// stay open a long time.
	FUnrealCanvasInstallState State = LoadInstallState();
	UpdateDeclinedAssetIds(State.DeclinedAssetIds, Choices, Answer.SelectedIds);
	if (Answer.bDownload)
	{
		State.RecordConsent(Manifest.Version, /*bModelsTier=*/true);
	}
	SaveInstallState(State);

	if (!Answer.bDownload)
	{
		return {};
	}
	return MoveTemp(Answer.SelectedIds);
}

void SUnrealCanvasPanel::BeginAssetInstall(
	const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
	const FString& RunnerVersionFolder,
	bool bAskedFor)
{
	using namespace UE::UnrealCanvasBridge;

	// One download at a time, and asking about items already on their way would only
	// end in a refusal. Whatever the running one does not cover is offered when it ends.
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module || Module->GetAssetInstaller().IsInstalling())
	{
		return;
	}

	const FUnrealCanvasAssetInvocationParams Params = Module->BuildAssetInvocationParams(RunnerVersionFolder);

	// With nothing to download there is nothing to agree to, so no dialog and no runner.
	const TArray<FString> ToDownload = MissingComponentIds(Manifest, Params);
	if (ToDownload.Num() == 0)
	{
		return;
	}

	const TOptional<TArray<FString>> SelectedIds = PromptForAssetConsent(Manifest, ToDownload, Params, bAskedFor);
	if (!SelectedIds.IsSet())
	{
		return;
	}

	if (!Module->GetAssetInstaller().BeginInstall(Manifest, SelectedIds.GetValue(), Params))
	{
		return;
	}

	// The module restarts the server onto the new build without waiting for this, so
	// the panel is about to show a working Unreal Canvas while the download is still running.
	// Say where it went, or a user watching for the models has nothing to watch.
	FNotificationInfo Info(LOCTEXT("UnrealCanvasAssetInstallStarted",
		"Downloading Unreal Canvas's optional components in the background. Unreal Canvas is ready to use now; progress shows at the top of the Unreal Canvas panel."));
	Info.ExpireDuration = 8.0f;
	Info.bFireAndForget = true;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void SUnrealCanvasPanel::ShowErrorState(const FText& Reason)
{
	// Halt the readiness poll: invalidate any in-flight probe and drop the timer
	// so we stop hammering a server that has failed.
	++PollGeneration;
	bServerReady = false;
	if (PollTimerHandle.IsValid())
	{
		UnRegisterActiveTimer(PollTimerHandle.ToSharedRef());
		PollTimerHandle.Reset();
	}

	if (!BrowserHost.IsValid() || FullscreenWindow.IsValid())
	{
		return;
	}

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");

	// The installer is module-owned precisely so an install survives the panel being
	// closed and reopened, but bInstalling is per-panel and constructs false. Without
	// adopting the module's view, a panel reopened mid-install sees a still-Failed
	// server, paints the install card, and offers a button whose BeginInstall is
	// guaranteed to return false — the one rejection that does NOT broadcast, so the
	// click does nothing at all.
	if (Module && Module->GetInstaller().IsInstalling())
	{
		bInstalling = true;
	}

	if (bInstalling)
	{
		BrowserHost->SetContent(BuildInstallingWidget());
		return;
	}

	// A failure that an install would fix gets the install card, not a dead end —
	// UNLESS an install was just tried and failed. In that case the module still
	// reports InstallRequired (nothing got installed), and offering the same
	// button again would swallow the reason the attempt failed.
	if (Module && !bInstallAttemptFailed)
	{
		FText InstallReason;
		if (Module->EvaluateInstallAction(InstallReason) == UE::UnrealCanvasBridge::EUnrealCanvasInstallAction::InstallRequired)
		{
			BrowserHost->SetContent(BuildInstallWidget(LOCTEXT("UnrealCanvasInstallPrompt",
				"An Unreal Canvas server build is included with the plugin. "
				"Install it to start using Unreal Canvas.")));
			return;
		}
	}

	BrowserHost->SetContent(BuildErrorWidget(Reason));
}

FReply SUnrealCanvasPanel::OnRetryClicked()
{
	// Retry is the user's "I fixed it, look again" affordance. Clearing this lets
	// ShowErrorState offer the install card once more; leaving it set would make
	// the first failed install permanent for this panel's lifetime.
	bInstallAttemptFailed = false;

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (Module)
	{
		// A build-server download that failed is retried by the refetch this starts.
		Module->RefreshRemoteCatalog(/*bUserInitiated=*/true);

		// Restart drives the state back to Starting (or Failed on an early launch
		// error), which our OnServerStateChanged handler turns into the waiting or
		// error UI — so no direct view change here.
		Module->RestartServer();
	}
	return FReply::Handled();
}

void SUnrealCanvasPanel::OnHostRestartRequested()
{
	// Same path as the error card's Retry button: the module flips the server
	// state to Starting, our OnServerStateChanged handler shows the waiting
	// card, and the page reloads once the new server serves.
	if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge"))
	{
		Module->RestartServer();
	}
}

bool SUnrealCanvasPanel::HandleFullscreenSentinel(const FString& Message)
{
	static const FString Sentinel = UE::UnrealCanvas::ExternalNames::PageFullscreenSentinel;
	if (!Message.StartsWith(Sentinel))
	{
		return false;
	}

	const FString Payload = Message.RightChop(Sentinel.Len());
	bool bEnabled = false;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
	TSharedPtr<FJsonObject> Obj;
	if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
	{
		Obj->TryGetBoolField(TEXT("enabled"), bEnabled);
	}
	else
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasPanel] Malformed fullscreen sentinel payload: %ls", *Payload);
		return true; // still consume it — it was clearly our sentinel
	}

	// OnConsoleMessage may arrive off the game thread; all Slate window
	// manipulation must run on it. Hop with a weak ref so a panel torn down
	// mid-hop is a safe no-op.
	TWeakPtr<SUnrealCanvasPanel> WeakSelf = SharedThis(this);
	AsyncTask(ENamedThreads::GameThread, [WeakSelf, bEnabled]()
	{
		if (TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin())
		{
			Self->SetFullscreen(bEnabled);
		}
	});
	return true;
}

void SUnrealCanvasPanel::SetFullscreen(bool bEnable)
{
	if (!WebBrowser.IsValid() || !BrowserHost.IsValid())
	{
		return;
	}

	// Idempotent — repeated same-state sentinels (e.g. the unmount cleanup
	// firing after an F11 exit) must not double-create or double-destroy.
	const bool bCurrentlyFullscreen = FullscreenWindow.IsValid();
	if (bEnable == bCurrentlyFullscreen)
	{
		return;
	}

	if (bEnable)
	{
		// Size to the monitor the editor's active window currently sits on, so
		// multi-monitor setups fullscreen on the right display. Use the full
		// DisplayRect (not WorkArea) so we cover the OS taskbar too — the user
		// asked for "all the pixels."
		FDisplayMetrics Metrics;
		FDisplayMetrics::RebuildDisplayMetrics(Metrics);

		FVector2D Anchor(0, 0);
		if (TSharedPtr<SWindow> EditorWin = FSlateApplication::Get().GetActiveTopLevelWindow())
		{
			Anchor = FVector2D(EditorWin->GetPositionInScreen());
		}

		// Pick the monitor whose DisplayRect contains the anchor; fall back to
		// the full primary display (NOT the work area — we want all the pixels,
		// taskbar included, same contract as the per-monitor hit path below).
		FPlatformRect Rect(0, 0, Metrics.PrimaryDisplayWidth, Metrics.PrimaryDisplayHeight);
		for (const FMonitorInfo& Mon : Metrics.MonitorInfo)
		{
			if (Anchor.X >= Mon.DisplayRect.Left && Anchor.X < Mon.DisplayRect.Right &&
				Anchor.Y >= Mon.DisplayRect.Top  && Anchor.Y < Mon.DisplayRect.Bottom)
			{
				Rect = Mon.DisplayRect;
				break;
			}
		}

		const FVector2f Position(static_cast<float>(Rect.Left), static_cast<float>(Rect.Top));
		const FVector2f Size(static_cast<float>(Rect.Right - Rect.Left), static_cast<float>(Rect.Bottom - Rect.Top));

		TSharedRef<SWindow> Window = SNew(SWindow)
			.Type(EWindowType::Normal)
			.CreateTitleBar(false)
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.HasCloseButton(false)
			.IsTopmostWindow(true)
			.SizingRule(ESizingRule::FixedSize)
			.ScreenPosition(Position)
			.ClientSize(Size)
			.AutoCenter(EAutoCenter::None)
			.FocusWhenFirstShown(true)
			// Already in screen-space pixels from DisplayRect; don't let Slate
			// re-apply DPI scaling on top.
			.AdjustInitialSizeAndPositionForDPIScale(false);

		FullscreenWindow = Window;

		// Move the live browser into the fullscreen window and leave a
		// restore-hint placeholder in the dock slot. Rebuild the full overlay
		// (browser + hole-punch viewport + curtain), not the bare browser —
		// fullscreen with a punched 3D view otherwise shows a flat grey rect
		// where the page punches its hole.
		Window->SetContent(BuildBrowserContent());
		BrowserHost->SetContent(
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("FullscreenPlaceholder", "Unreal Canvas is fullscreen — press F11 to restore"))
				.Font(FAppStyle::GetFontStyle("NormalFont"))
			]);

		FSlateApplication::Get().AddWindow(Window);

		// Route keyboard focus into the CEF browser. Window activation alone
		// doesn't do it: SWebBrowser only forwards focus into CEF when the cause
		// is EFocusCause::SetDirectly (see SWebBrowser::OnFocusReceived), so
		// without this the page never sees the F11 keydown and the user has to
		// click the window once before F11 can toggle back out. Defer one tick —
		// the widget needs a completed layout pass after AddWindow before focus
		// reliably lands on it.
		TWeakPtr<SWidget> WeakBrowser = WebBrowser;
		AsyncTask(ENamedThreads::GameThread, [WeakBrowser]()
		{
			if (TSharedPtr<SWidget> Browser = WeakBrowser.Pin(); Browser.IsValid() && FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().SetKeyboardFocus(Browser, EFocusCause::SetDirectly);
			}
		});
	}
	else
	{
		// Reparent the live browser back into the dock slot, then destroy the
		// fullscreen window. Order matters: pull the browser out first so the
		// window teardown doesn't take the shared widget down with it.
		BrowserHost->SetContent(BuildBrowserContent());

		if (FullscreenWindow.IsValid())
		{
			FSlateApplication::Get().RequestDestroyWindow(FullscreenWindow.ToSharedRef());
			FullscreenWindow.Reset();
		}

		// Mirror of the enter path: hand keyboard focus back to the docked
		// browser (deferred a tick, post-reparent layout) so F11 keeps toggling
		// without the user having to click the dock panel first.
		TWeakPtr<SWidget> WeakBrowser = WebBrowser;
		AsyncTask(ENamedThreads::GameThread, [WeakBrowser]()
		{
			if (TSharedPtr<SWidget> Browser = WeakBrowser.Pin(); Browser.IsValid() && FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().SetKeyboardFocus(Browser, EFocusCause::SetDirectly);
			}
		});
	}
}

FText SUnrealCanvasPanel::GetCurrentVersionText() const
{
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();

	if (Settings->bUseDeveloperMode)
	{
		return FText::FromString(Settings->DeveloperModeURL);
	}

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module)
	{
		return LOCTEXT("NoVersionSelected", "No Version");
	}

	const FString& Active = Module->GetActiveVersionFolder();
	if (Active.IsEmpty())
	{
		return LOCTEXT("NoVersionSelected", "No Version");
	}

	if (const FUnrealCanvasVersionInfo* VersionInfo = Module->VersionManager.FindVersion(Active))
	{
		return VersionInfo->GetDisplayText();
	}
	return FText::FromString(Active);
}

void SUnrealCanvasPanel::BuildVersionOptions()
{
	using namespace UE::UnrealCanvasBridge;

	VersionOptions.Empty();

	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	if (Settings->bUseDeveloperMode)
	{
		return;
	}

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module)
	{
		return;
	}

	FUnrealCanvasVersionDropdown::BuildOptions(Module->VersionManager.GetVersions(), VersionOptions);

	// The Perforce release is listed before it is installed too: with a shared-folder build
	// running nothing else offers it, and picking it is how to run what partners get.
	const TOptional<FUnrealCanvasReleaseInfo> Manifest = LoadReleaseManifest();
	const FUnrealCanvasPlatformAsset* Asset = Manifest.IsSet() ? Manifest->FindPlatform(GetRunningPlatformKey()) : nullptr;
	const bool bZipPresent = Asset && FPaths::FileExists(FUnrealCanvasInstaller::GetPackageZipPath(*Asset));
	FUnrealCanvasVersionInfo Release;
	if (TryMakeUninstalledReleaseOption(
		Manifest, Module->VersionManager.GetVersions(), GetInstallRoot(), bZipPresent, Release))
	{
		VersionOptions.Add(MakeShared<FUnrealCanvasVersionInfo>(MoveTemp(Release)));
	}

	// Build-server entries come last, under their group headers.
	for (const FUnrealCanvasVersionInfo& RemoteVersion : Module->VersionManager.GetRemoteVersions())
	{
		VersionOptions.Add(MakeShared<FUnrealCanvasVersionInfo>(RemoteVersion));
	}
}

void SUnrealCanvasPanel::RefreshVersionOptionsIfChanged()
{
	TArray<TSharedPtr<FUnrealCanvasVersionInfo>> PreviousOptions = VersionOptions;
	BuildVersionOptions();
	bool bOptionsChanged = PreviousOptions.Num() != VersionOptions.Num();
	for (int32 Index = 0; !bOptionsChanged && Index < VersionOptions.Num(); ++Index)
	{
		bOptionsChanged = !PreviousOptions[Index].IsValid() || !VersionOptions[Index].IsValid()
			|| PreviousOptions[Index]->FolderName != VersionOptions[Index]->FolderName
			|| PreviousOptions[Index]->FolderPath != VersionOptions[Index]->FolderPath
			|| PreviousOptions[Index]->bIsRemote != VersionOptions[Index]->bIsRemote
			|| PreviousOptions[Index]->GetDisplayText().ToString() != VersionOptions[Index]->GetDisplayText().ToString();
	}
	if (!bOptionsChanged)
	{
		VersionOptions = MoveTemp(PreviousOptions);
	}
	else if (VersionComboBox.IsValid())
	{
		VersionComboBox->RefreshOptions();
	}
}

void SUnrealCanvasPanel::OnVersionPicked(TSharedPtr<FUnrealCanvasVersionInfo> NewVersion)
{
	if (!NewVersion.IsValid() || NewVersion->bIsGroupHeader)
	{
		return;
	}

	// Not installed yet: install it, and pin it once the install succeeds.
	if (NewVersion->bNotInstalled)
	{
		// An install already running is adopted rather than replaced, and pinning what it
		// produces would run a build that was not picked.
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		if (!Module || !Module->GetInstaller().IsInstalling())
		{
			PendingReleasePick = NewVersion->FolderName;
		}
		OnInstallClicked();

		// Neither started nor rejected (the manifest went away): no install will finish
		// to consume the pick, so it must not wait for a later one.
		if (!bInstalling)
		{
			PendingReleasePick.Reset();
		}
		return;
	}

	// A pick made while a picked release still installs replaces it as the choice, so
	// that install must not pin its release over this one when it finishes.
	PendingReleasePick.Reset();

	if (NewVersion->bIsRemote)
	{
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		if (!Module || !FUnrealCanvasVersionDropdown::ConfirmRemoteDownload(*NewVersion))
		{
			return;
		}
		if (!Module->InstallRemoteVersion(NewVersion->FolderName, /*bPinWhenInstalled=*/true))
		{
			FNotificationInfo Info(LOCTEXT("RemoteInstallBusy",
				"The download could not start: another install is running, or the build is no longer listed. Refresh and try again."));
			Info.ExpireDuration = 5.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
		return;
	}

	UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();
	const bool bSamePin =
		Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned &&
		Settings->SelectedVersionFolder == NewVersion->FolderName;
	if (bSamePin)
	{
		return;
	}

	FNotificationInfo Info(FText::Format(
		LOCTEXT("SwitchVersionWarning", "Switching to {0}.\n\nThe Unreal Canvas server will restart.\nSave any unsaved graph changes before continuing."),
		NewVersion->GetDisplayText()));
	Info.ExpireDuration = 5.0f;
	Info.bUseSuccessFailIcons = false;
	FSlateNotificationManager::Get().AddNotification(Info);

	Settings->VersionSelectionMode = EUnrealCanvasVersionSelectionMode::Pinned;
	Settings->SelectedVersionFolder = NewVersion->FolderName;
	Settings->SaveConfig();

	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (Module)
	{
		// RestartServer transitions the server state (Starting), which our
		// OnServerStateChanged handler turns back into the waiting state and
		// reloads once the new server serves — so no direct LoadURL here (it
		// would flash a 404).
		Module->RestartServer();
	}

	if (CurrentVersionTextBlock.IsValid())
	{
		CurrentVersionTextBlock->SetText(GetCurrentVersionText());
	}
}

FReply SUnrealCanvasPanel::OnApplyUpdateClicked()
{
	if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge"))
	{
		Module->SwitchToNewerBuild();
	}
	return FReply::Handled();
}

FReply SUnrealCanvasPanel::OnRefreshClicked()
{
	FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
	if (!Module)
	{
		return FReply::Handled();
	}

	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	const TArray<FString> BuildsPaths = Settings->GetDiscoveryBuildsPaths();
	Module->RefreshRemoteCatalog(/*bUserInitiated=*/true);
	if (BuildsPaths.Num() == 0)
	{
		FNotificationInfo Info(LOCTEXT("NoValidBuildsPath", "No valid builds path found"));
		Info.ExpireDuration = 5.0f;
		Info.bUseSuccessFailIcons = true;
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	bIsRefreshing = true;
	
	// Weak pointer in case the user closes the Unreal Canvas panel mid refresh
	TWeakPtr<SUnrealCanvasPanel> WeakSelf = StaticCastSharedRef<SUnrealCanvasPanel>(AsShared());
	Module->RefreshAndResolve_Async([WeakSelf, BuildsPaths](bool bChanged)
	{
		TSharedPtr<SUnrealCanvasPanel> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		Self->bIsRefreshing = false;
		Self->BuildVersionOptions();
		if (Self->VersionComboBox.IsValid())
		{
			Self->VersionComboBox->RefreshOptions();
		}
		if (Self->CurrentVersionTextBlock.IsValid())
		{
			Self->CurrentVersionTextBlock->SetText(Self->GetCurrentVersionText());
		}
		// A p4 sync since the panel opened may have brought a newer release.
		Self->RefreshUpdateOffer();
		Self->RefreshComponentsOffer();

		// List every builds path so the user can confirm aggregation across
		// Shared folders + any local test folders.
		FNotificationInfo Info(FText::Format(
			bChanged
				? LOCTEXT("VersionsRefreshedAndChanged", "Version list refreshed from {0}. Active version updated.")
				: LOCTEXT("VersionsRefreshedUnchanged",  "Version list refreshed from {0}."),
			FText::FromString(FString::Join(BuildsPaths, TEXT(", ")))));
		Info.ExpireDuration = 3.0f;
		Info.bUseSuccessFailIcons = true;
		FSlateNotificationManager::Get().AddNotification(Info);
	});

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
