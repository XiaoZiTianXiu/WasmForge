// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAppMainFrame.h"

#include "CoreGlobals.h"
#include "Features/IModularFeatures.h"
#include "Framework/Docking/LayoutService.h"
#include "Framework/Docking/TabManager.h"
#include "GenericPlatform/GenericApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Interfaces/IMainFrameModule.h"
#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WINDOWS
#include "GenericPlatform/GenericWindow.h"
#include "HAL/PlatformProcess.h"
#include "Windows/WindowsHWrapper.h"

#include "Windows/AllowWindowsPlatformTypes.h"
	#include <ShObjIdl.h>
	#include <propkey.h>
	#include <shellapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogEditorAppFrame, Log, All);

namespace UE::EditorApp::Private
{

/**
 * The layout the app ships when no saved one is found: its required tabs in one stack, then the two
 * placeholders FAssetEditorToolkit docks an opened asset into, so it lands in the main window.
 * The app's own layout normally comes from its Config/DefaultEditorLayout.ini under the same name.
 */
static TSharedRef<FTabManager::FLayout> MakeFallbackLayout(const FName LayoutName, const TArray<FString>& RequiredTabs)
{
	static const FName StandaloneToolkitTabId("StandaloneToolkit");
	static const FName DockedToolkitTabId("DockedToolkit");

	const TSharedRef<FTabManager::FStack> Stack = FTabManager::NewStack()->SetSizeCoefficient(1.0f);
	for (const FString& TabId : RequiredTabs)
	{
		Stack->AddTab(FName(*TabId), ETabState::OpenedTab);
	}
	Stack->AddTab(StandaloneToolkitTabId, ETabState::ClosedTab);
	Stack->AddTab(DockedToolkitTabId, ETabState::ClosedTab);
	if (RequiredTabs.Num() > 0)
	{
		Stack->SetForegroundTab(FName(*RequiredTabs[0]));
	}

	return FTabManager::NewLayout(LayoutName)
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Horizontal)
			->Split(Stack)
		);
}

#if PLATFORM_WINDOWS
static void SetStringProperty(IPropertyStore& PropertyStore, const PROPERTYKEY& Key, const FString& Value)
{
	// SetValue copies the string.
	PROPVARIANT Variant = {};
	Variant.vt = VT_LPWSTR;
	Variant.pwszVal = const_cast<LPWSTR>(*Value);
	PropertyStore.SetValue(Key, Variant);
}
#endif

/**
 * Gives the main window the app's name on the Windows taskbar: its button's menu and a pinned app. The entry point sets
 * the process's app ID, so a shortcut to the executable no longer lends its own name and icon. This puts the same ID
 * on the window with the app's name, the executable's icon (the app's own, from its launch module) and the command a
 * pinned app relaunches. Windows only.
 */
static void ApplyTaskbarIdentity(const SWindow& Window, const FString& AppName)
{
#if PLATFORM_WINDOWS
	const TSharedPtr<const FGenericWindow> NativeWindow = Window.GetNativeWindow();
	const HWND WindowHandle = NativeWindow.IsValid() ? static_cast<HWND>(NativeWindow->GetOSWindowHandle()) : nullptr;
	PWSTR AppUserModelId = nullptr;
	if (WindowHandle == nullptr || FAILED(::GetCurrentProcessExplicitAppUserModelID(&AppUserModelId)))
	{
		return;
	}

	IPropertyStore* PropertyStore = nullptr;
	if (SUCCEEDED(::SHGetPropertyStoreForWindow(WindowHandle, IID_PPV_ARGS(&PropertyStore))))
	{
		// The SDK's INIT_PKEY_* initializers list the GUID's Data4 bytes without braces, which clang flags as -Wmissing-braces.
#if defined(PRAGMA_DISABLE_MISSING_BRACES_WARNINGS)
		PRAGMA_DISABLE_MISSING_BRACES_WARNINGS
#endif
		static const PROPERTYKEY AppUserModelIdKey = INIT_PKEY_AppUserModel_ID;
		static const PROPERTYKEY RelaunchCommandKey = INIT_PKEY_AppUserModel_RelaunchCommand;
		static const PROPERTYKEY RelaunchDisplayNameKey = INIT_PKEY_AppUserModel_RelaunchDisplayNameResource;
		static const PROPERTYKEY RelaunchIconKey = INIT_PKEY_AppUserModel_RelaunchIconResource;
#if defined(PRAGMA_ENABLE_MISSING_BRACES_WARNINGS)
		PRAGMA_ENABLE_MISSING_BRACES_WARNINGS
#endif

		const FString ExecutablePath = FPlatformProcess::ExecutablePath();
		SetStringProperty(*PropertyStore, AppUserModelIdKey, FString(AppUserModelId));
		SetStringProperty(*PropertyStore, RelaunchCommandKey, FString::Printf(TEXT("\"%ls\""), *ExecutablePath));
		SetStringProperty(*PropertyStore, RelaunchDisplayNameKey, AppName);
		SetStringProperty(*PropertyStore, RelaunchIconKey, ExecutablePath + TEXT(",0"));
		PropertyStore->Commit();
		PropertyStore->Release();
	}
	else
	{
		UE_LOGF(LogEditorAppFrame, Warning, "Could not reach the main window's properties; the taskbar keeps the executable's name.");
	}
	::CoTaskMemFree(AppUserModelId);
#endif
}

} // namespace UE::EditorApp::Private

FEditorAppMainFrame::FEditorAppMainFrame(const FText& InWindowTitle, FName InLayoutName, const TArray<FString>& InRequiredTabs, FName InMainMenu, const FString& InAppName)
	: WindowTitle(InWindowTitle)
	, LayoutName(InLayoutName)
	, RequiredTabs(InRequiredTabs)
	, MainMenu(InMainMenu)
	, AppName(InAppName)
{
	IModularFeatures::Get().RegisterModularFeature(IEditorMainFrameProvider::GetModularFeatureName(), this);
}

FEditorAppMainFrame::~FEditorAppMainFrame()
{
	if (MainFrameCreatedHandle.IsValid())
	{
		if (IMainFrameModule* MainFrameModule = FModuleManager::GetModulePtr<IMainFrameModule>("MainFrame"))
		{
			MainFrameModule->OnMainFrameCreationFinished().Remove(MainFrameCreatedHandle);
		}
	}
	IModularFeatures::Get().UnregisterModularFeature(IEditorMainFrameProvider::GetModularFeatureName(), this);
}

TSharedPtr<SWindow> FEditorAppMainFrame::InstallLayout()
{
	using namespace UE::EditorApp::Private;

	const TSharedPtr<SWindow> RootWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (!RootWindow.IsValid())
	{
		UE_LOGF(LogEditorAppFrame, Error, "EditorInit produced no root window.");
		return nullptr;
	}

	// A missing spawner restores, and even invokes, as an 'unrecognized tab' placeholder, so ask for the spawner itself.
	for (const FString& TabId : RequiredTabs)
	{
		if (!FGlobalTabmanager::Get()->HasTabSpawner(FName(*TabId)))
		{
			UE_LOGF(LogEditorAppFrame, Error, "Required tab '%ls' has no registered spawner; is the plugin that owns it enabled in the target?", *TabId);
			return nullptr;
		}
	}

	const TSharedRef<FTabManager::FLayout> FallbackLayout = MakeFallbackLayout(LayoutName, RequiredTabs);

	// Looks in the user's saved layouts, then the app's own DefaultEditorLayout.ini, then takes the fallback.
	TArray<FString> RemovedOlderLayoutVersions;
	const TSharedRef<FTabManager::FLayout> LoadedLayout =
		FLayoutSaveRestore::LoadFromConfig(GEditorLayoutIni, FallbackLayout, EOutputCanBeNullptr::Never, RemovedOlderLayoutVersions);
	UE_LOGF(LogEditorAppFrame, Display, "Layout '%ls' from %ls.", *LayoutName.ToString(),
		LoadedLayout == FallbackLayout ? TEXT("the built-in fallback") : TEXT("config"));

	// The menu bar has to be built before the restore: RestoreFrom creates the tab well that renders it. MakeMainMenu
	// also puts MainFrame's commands (Editor Preferences, Project Settings) in the menu's context.
	const bool bHasAppMenu = !MainMenu.IsNone() && UToolMenus::Get()->IsMenuRegistered(MainMenu);
	if (!MainMenu.IsNone() && !bHasAppMenu)
	{
		UE_LOGF(LogEditorAppFrame, Warning, "Main menu '%ls' is not registered; is the plugin that owns it enabled in the target?", *MainMenu.ToString());
	}
	FToolMenuContext MenuContext;
	TSharedPtr<SWidget> AppMenuBar = IMainFrameModule::Get().MakeMainMenu(FGlobalTabmanager::Get(), bHasAppMenu ? MainMenu : FName("MainFrame.NomadMainMenu"), MenuContext);
	if (bHasAppMenu)
	{
		// A title bar shows a menu only while its window holds a major tab, which an app's nomad tabs are not, so the
		// app's menu gets a row of its own above the tabs. The tab manager lets go of it, so it never moves to a title bar.
		FGlobalTabmanager::Get()->SetMenuMultiBox(nullptr, nullptr);
	}
	else
	{
		// Without a menu of the app's own, the stock nomad menu is built as before but never shown.
		AppMenuBar.Reset();
	}

	// A layout with no primary area (every area floats) restores to nothing even with Never. Fall back to the
	// built-in layout, as MainFrame does with its default.
	TSharedPtr<SWidget> Content =
		FGlobalTabmanager::Get()->RestoreFrom(LoadedLayout, RootWindow, /*bEmbedTitleAreaContent=*/false, EOutputCanBeNullptr::Never);
	if (!Content.IsValid() && LoadedLayout != FallbackLayout)
	{
		UE_LOGF(LogEditorAppFrame, Warning, "Layout '%ls' restored no main window content; using the built-in fallback.", *LayoutName.ToString());

		// The failed restore still opened its floating windows and registered its dock areas. Drop them first, as
		// MainFrame does, or they stay on screen and hold copies of the required tabs.
		FGlobalTabmanager::Get()->CloseAllAreas();
		Content = FGlobalTabmanager::Get()->RestoreFrom(FallbackLayout, RootWindow, /*bEmbedTitleAreaContent=*/false, EOutputCanBeNullptr::Never);
	}
	if (!Content.IsValid())
	{
		UE_LOGF(LogEditorAppFrame, Error, "Main frame layout restore produced no content.");
		return nullptr;
	}

	// A saved layout can carry a required tab closed -- a headless run persists one -- and without it the app is
	// useless. Reopening beats honouring the saved layout.
	for (const FString& TabId : RequiredTabs)
	{
		if (FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(FName(*TabId))).IsValid())
		{
			continue;
		}

		if (!FGlobalTabmanager::Get()->TryInvokeTab(FTabId(FName(*TabId))).IsValid())
		{
			UE_LOGF(LogEditorAppFrame, Error, "Required tab '%ls' could not be opened.", *TabId);
			return nullptr;
		}

		UE_LOGF(LogEditorAppFrame, Display, "Reopened required tab '%ls'; the saved layout had it closed.", *TabId);
	}

	if (AppMenuBar.IsValid())
	{
		RootWindow->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("Brushes.Title"))
				.Padding(FMargin(4.0f, 0.0f))
				[
					AppMenuBar.ToSharedRef()
				]
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				Content.ToSharedRef()
			]);
	}
	else
	{
		RootWindow->SetContent(Content.ToSharedRef());
	}

	// The first required tab becomes the window's main tab, which cannot be closed or dragged out: closing it would
	// leave the app an empty window.
	if (RequiredTabs.Num() > 0)
	{
		FGlobalTabmanager::Get()->SetMainTab(FTabId(FName(*RequiredTabs[0])));
	}

	ApplyTaskbarIdentity(*RootWindow, AppName);

	// The splash spent the process's one foreground grant, so signal readiness instead of stealing focus back.
	if (!FPlatformApplicationMisc::IsThisApplicationForeground())
	{
		RootWindow->DrawAttention(FWindowDrawAttentionParameters(EWindowDrawAttentionRequestType::UntilActivated));
	}

	if (!MainFrameCreatedHandle.IsValid())
	{
		MainFrameCreatedHandle = IMainFrameModule::Get().OnMainFrameCreationFinished().AddRaw(this, &FEditorAppMainFrame::HandleMainFrameCreated);
	}

	return RootWindow;
}

void FEditorAppMainFrame::HandleMainFrameCreated(TSharedPtr<SWindow> RootWindow, bool bIsRunningStartupDialog)
{
	// Only rebuilds reach here: the first frame is created inside EditorInit, before InstallLayout subscribes.
	// A failure leaves the rebuilt window empty with no way back, so it ends the app as it does at boot.
	if (!InstallLayout().IsValid())
	{
		UE_LOGF(LogEditorAppFrame, Error, "Main frame layout failed to spawn after the main frame was rebuilt; exiting.");
		RequestEngineExit(TEXT("EditorApp layout failed"));
	}
}

bool FEditorAppMainFrame::IsRequestingMainFrameControl() const
{
	return true;
}

FMainFrameWindowOverrides FEditorAppMainFrame::GetDesiredWindowConfiguration() const
{
	FMainFrameWindowOverrides Overrides;
	Overrides.WindowTitle = WindowTitle;
	Overrides.bEmbedTitleAreaContent = false;
	Overrides.bInitiallyMaximized = false;

	// An unset position falls back to the editor's saved window placement, which was saved for a different window size.
	Overrides.CenterRules = EAutoCenter::PreferredWorkArea;

	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	// The window size is in Slate units and the platform scales it by DPI, so a fixed size overflows scaled displays.
	// 16:10 at 80% of the work area's height, narrowed to fit a portrait work area.
	const FPlatformRect& WorkArea = DisplayMetrics.PrimaryDisplayWorkAreaRect;
	const float DPIScale = FPlatformApplicationMisc::GetDPIScaleFactorAtPoint(static_cast<float>(WorkArea.Left), static_cast<float>(WorkArea.Top));
	const float WindowHeight = ((WorkArea.Bottom - WorkArea.Top) / DPIScale) * 0.8f;
	const float MaxWindowWidth = ((WorkArea.Right - WorkArea.Left) / DPIScale) * 0.9f;
	Overrides.WindowSize = FVector2D(FMath::Min(WindowHeight * 1.6f, MaxWindowWidth), WindowHeight);

	return Overrides;
}

TSharedRef<SWidget> FEditorAppMainFrame::CreateMainFrameContentWidget() const
{
	// Content lands after the frame exists; the layout needs the seeded root window to dock into.
	return SNullWidget::NullWidget;
}
