// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Wasm.LaunchOn, the editor's own "Launch on Wasm" (Platforms > Wasm / the Launch drop-down) as a console
// command, so scripts and agents can run it headless and read the result:
//
//   Wasm.LaunchOn [Wasm@<device>] [-ServeSeconds=N] [-NoBrowser] [-Exit]
//
// It logs whether the Platforms menu offers Wasm (the same tests as TurnkeySupport's platform list), the devices, then
// calls UEditorEngine::RequestPlaySession with the device as the launcher target: the editor builds its launcher profile and
// runs UAT BuildCookRun (build, cook, stage, -run: RunClient serves the stage and opens the browser), exactly as the menu
// does. -ServeSeconds and -NoBrowser reach UAT's RunClient as UE59_WASM_SERVE_SECONDS / UE59_WASM_NO_BROWSER (UAT inherits
// the editor's environment; the launcher has no field for platform switches). The end is logged as
// "Wasm LAUNCH DONE <ok|failed|canceled> code=<n> seconds=<s>"; -Exit then closes the editor with that code.
//
// Wasm.PlatformsMenu [-Out=<file>] [-Delay=<s>] [-Exit] logs the menu's entries as the editor builds them, each with whether
// it is enabled and its tooltip, so scripts can check what a project is offered (-Delay waits for the device proxies, which
// the message bus finds a few seconds after start-up).

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Misc/DataDrivenPlatformInfoRegistry.h"
#include "Misc/Parse.h"
#include "Interfaces/IProjectManager.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Interfaces/TargetDeviceId.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "PlayInEditorDataTypes.h"
#include "ILauncherWorker.h"
#include "ITargetDeviceProxy.h"
#include "ITargetDeviceProxyManager.h"
#include "ITargetDeviceServicesModule.h"
#include "Misc/Optional.h"
#include "Async/Async.h"
#include "Interfaces/ITurnkeySupportModule.h"
#include "ToolMenus.h"
#include "Misc/FileHelper.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/MultiBox/MultiBox.h"
#include "WasmForgeCompanionPreview.h"

DEFINE_LOG_CATEGORY_STATIC(LogWasmLaunch, Log, All);

namespace UE::WasmPlatformEditor
{
	/** Logs the Platforms menu's verdict for Wasm (TurnkeySupportModule.cpp's platform list tests) and the launch devices */
	static bool LogMenuAndDevices()
	{
		const FName Name(TEXT("Wasm"));
		const FDataDrivenPlatformInfo* Info = FDataDrivenPlatformInfoRegistry::GetAllPlatformInfos().Find(Name);
		const bool bKnown = Info != nullptr;
		const bool bEnabled = bKnown && !Info->bIsFakePlatform && Info->bEnabledForUse;
		const bool bHidden = FDataDrivenPlatformInfoRegistry::IsPlatformHiddenFromUI(Name);
		const bool bCompiled = FDataDrivenPlatformInfoRegistry::HasCompiledSupportForPlatform(Name, FDataDrivenPlatformInfoRegistry::EPlatformNameType::Ini);
		FProjectStatus Status;
		const bool bProject = !IProjectManager::Get().QueryStatusForCurrentProject(Status) || Status.IsTargetPlatformSupported(Name);
		const bool bShown = bEnabled && !bHidden && bCompiled && bProject;
		UE_LOGF(LogWasmLaunch, Display, "Wasm MENU: %ls (ddpi=%d enabled=%d hidden=%d compiled=%d project=%d)", bShown ? TEXT("shown") : TEXT("not shown"),
			bKnown, bEnabled, bHidden, bCompiled, bProject);
		if (ITargetPlatform* Platform = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Wasm")))
		{
			TArray<ITargetDevicePtr> Devices;
			Platform->GetAllDevices(Devices);
			const ITargetDevicePtr DefaultDevice = Platform->GetDefaultDevice();
			for (const ITargetDevicePtr& Device : Devices)
			{
				if (Device.IsValid())
				{
					UE_LOGF(LogWasmLaunch, Display, "Wasm DEVICE: %ls (%ls)%ls", *Device->GetId().ToString(), *Device->GetName(), Device == DefaultDevice ? TEXT(" default") : TEXT(""));
				}
			}
		}
		else
		{
			UE_LOGF(LogWasmLaunch, Error, "Wasm DEVICE: the Wasm target platform is not loaded");
		}
		return bShown;
	}

	class FLaunch
	{
	public:
		bool bExit = false;
		double Start = 0;
		bool bBound = false;
		bool bDone = false;
		// this launch set UE59_WASM_SERVE_SECONDS / UE59_WASM_NO_BROWSER for its UAT: only then does its end clear them (a launch
		// that fails before it sets them leaves another's alone)
		bool bSetEnvironment = false;
		FTSTicker::FDelegateHandle Ticker;
		// the worker that existed before this launch (a menu Launch On earlier in the session): never bound
		const ILauncherWorker* Previous = nullptr;
		// each LaunchOn call; a worker's late callbacks from an earlier call are ignored
		int32 Generation = 0;
		// The play session, sent once the device has a proxy: the launcher passes UAT -device= only for a device whose proxy it
		// finds, and proxies are discovered over the message bus a few seconds after start-up, so a launch from -ExecCmds
		// would otherwise run on the default browser
		TOptional<FRequestPlaySessionParams> PendingRequest;
		FString PendingDeviceId;

		void Reset()
		{
			if (Ticker.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
				Ticker.Reset();
			}
			bExit = false;
			bSetEnvironment = false;
			bBound = false;
			bDone = false;
			PendingRequest.Reset();
			PendingDeviceId.Reset();
			++Generation;
			Previous = GEditor ? GEditor->LauncherWorker.Get() : nullptr;
		}

		// the worker broadcasts from its own thread: finish on the game thread
		void FinishOnGameThread(int32 Gen, const TCHAR* What, int32 Code)
		{
			AsyncTask(ENamedThreads::GameThread, [this, Gen, What, Code]()
			{
				if (Gen == Generation)
				{
					Finish(What, Code);
				}
			});
		}

		void Finish(const TCHAR* What, int32 Code)
		{
			if (bDone)
			{
				return;
			}
			bDone = true;
			// the switches of this scripted launch reached its UAT through the environment: cleared now, so a later Launch On from
			// the menu (which sets neither) is not served without a browser or for a fixed time
			if (bSetEnvironment)
			{
				bSetEnvironment = false;
				FPlatformMisc::SetEnvironmentVar(TEXT("UE59_WASM_SERVE_SECONDS"), TEXT(""));
				FPlatformMisc::SetEnvironmentVar(TEXT("UE59_WASM_NO_BROWSER"), TEXT(""));
			}
			UE_LOGF(LogWasmLaunch, Display, "Wasm LAUNCH DONE %ls code=%d seconds=%.1f", What, Code, FPlatformTime::Seconds() - Start);
			if (bExit)
			{
				// forced, so the process exit code is the launch's (a normal editor shutdown returns 0)
				GLog->Flush();
				FPlatformMisc::RequestExitWithStatus(true, (uint8)FMath::Clamp(Code, 0, 255), TEXT("Wasm.LaunchOn"));
			}
		}

		bool Tick(float)
		{
			if (bDone)
			{
				return false;
			}
			if (PendingRequest.IsSet())
			{
				const double Waited = FPlatformTime::Seconds() - Start;
				const bool bHasProxy = FModuleManager::LoadModuleChecked<ITargetDeviceServicesModule>(TEXT("TargetDeviceServices"))
					.GetDeviceProxyManager()->FindProxyDeviceForTargetDevice(PendingDeviceId).IsValid();
				if (!bHasProxy && Waited < 30.0)
				{
					return true;
				}
				if (bHasProxy)
				{
					UE_LOGF(LogWasmLaunch, Display, "Wasm LAUNCH DEVICE %ls found after %.1f s", *PendingDeviceId, Waited);
				}
				else
				{
					UE_LOGF(LogWasmLaunch, Warning, "Wasm LAUNCH: no device proxy for %ls after 30 s; UAT gets no -device= and opens the default browser", *PendingDeviceId);
				}
				if (GEditor)
				{
					GEditor->CancelPlayingViaLauncher();
					GEditor->RequestPlaySession(PendingRequest.GetValue());
				}
				PendingRequest.Reset();
				Start = FPlatformTime::Seconds();
				return true;
			}
			if (!bBound && GEditor && GEditor->LauncherWorker.IsValid() && GEditor->LauncherWorker.Get() != Previous)
			{
				bBound = true;
				TSharedPtr<ILauncherWorker> Worker = GEditor->LauncherWorker;
				const int32 Gen = Generation;
				Worker->OnStageCompleted().AddLambda([](const FString& Stage, double Seconds)
				{
					UE_LOGF(LogWasmLaunch, Display, "Wasm LAUNCH STAGE %ls %.1f s", *Stage, Seconds);
				});
				Worker->OnCompleted().AddLambda([this, Gen](bool bSucceeded, double, int32 ErrorCode)
				{
					FinishOnGameThread(Gen, bSucceeded ? TEXT("ok") : TEXT("failed"), bSucceeded ? 0 : (ErrorCode ? ErrorCode : 1));
				});
				Worker->OnCanceled().AddLambda([this, Gen](double)
				{
					FinishOnGameThread(Gen, TEXT("canceled"), 130);
				});
				const ELauncherWorkerStatus::Type Status = Worker->GetStatus();
				if (Status == ELauncherWorkerStatus::Completed || Status == ELauncherWorkerStatus::Canceled)
				{
					// it ended between two ticks, before the callbacks were bound: the result is unknown, so report a failure
					UE_LOGF(LogWasmLaunch, Error, "Wasm LAUNCH: the launcher session ended before it could be watched");
					Finish(Status == ELauncherWorkerStatus::Canceled ? TEXT("canceled") : TEXT("failed"), Status == ELauncherWorkerStatus::Canceled ? 130 : 1);
					return false;
				}
				UE_LOGF(LogWasmLaunch, Display, "Wasm LAUNCH STARTED (launcher worker running)");
			}
			if (!bBound && FPlatformTime::Seconds() - Start > 120)
			{
				UE_LOGF(LogWasmLaunch, Error, "Wasm LAUNCH: the editor started no launcher session within 120 s");
				Finish(TEXT("failed"), 1);
				return false;
			}
			return !bDone;
		}
	};

	static FLaunch GLaunch;

	/** A Wasm.PlatformsMenu dump waiting for its -Delay= */
	static FTSTicker::FDelegateHandle GMenuDumpTicker;

	static void LaunchOn(const TArray<FString>& Args)
	{
		// a second call starts clean: bDone/bBound/bExit from an earlier launch would end it at once
		GLaunch.Reset();
		FString DeviceId = TEXT("Wasm@LocalBrowser");
		FString Serve, Line;
		bool bNoBrowser = false;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("Wasm@")))
			{
				DeviceId = Arg;
			}
			else if (FParse::Value(*Arg, TEXT("-ServeSeconds="), Serve))
			{
			}
			else if (Arg.Equals(TEXT("-NoBrowser"), ESearchCase::IgnoreCase))
			{
				bNoBrowser = true;
			}
			else if (Arg.Equals(TEXT("-Exit"), ESearchCase::IgnoreCase))
			{
				GLaunch.bExit = true;
			}
			else
			{
				UE_LOGF(LogWasmLaunch, Warning, "Wasm.LaunchOn: unknown argument %ls", *Arg);
			}
		}
		GLaunch.Start = FPlatformTime::Seconds();
		const bool bShown = LogMenuAndDevices();
		// Refuse before any play session when the target platform is not loaded (no SDK found) or lacks the device: the
		// launcher would otherwise cook in the editor for a platform it cannot launch on
		const ITargetPlatform* Platform = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Wasm"));
		if (!Platform)
		{
			UE_LOGF(LogWasmLaunch, Error, "Wasm.LaunchOn: the Wasm target platform is not loaded: install emscripten 6.0.10 and set WASM_EMSDK_ROOT");
			GLaunch.Finish(TEXT("failed"), 1);
			return;
		}
		{
			TArray<ITargetDevicePtr> Devices;
			Platform->GetAllDevices(Devices);
			const bool bHasDevice = Devices.ContainsByPredicate([&DeviceId](const ITargetDevicePtr& Device)
			{
				return Device.IsValid() && Device->GetId().ToString().Equals(DeviceId, ESearchCase::IgnoreCase);
			});
			if (!bHasDevice)
			{
				UE_LOGF(LogWasmLaunch, Error, "Wasm.LaunchOn: the Wasm target platform has no device %ls", *DeviceId);
				GLaunch.Finish(TEXT("failed"), 1);
				return;
			}
		}
		if (!GEditor || !bShown)
		{
			UE_LOGF(LogWasmLaunch, Error, "Wasm.LaunchOn: %ls", !GEditor ? TEXT("needs the editor (not a commandlet)") : TEXT("the Platforms menu would not offer Wasm"));
			GLaunch.Finish(TEXT("failed"), 1);
			return;
		}
		// set or cleared on every call, so one scripted launch's switches do not stick to later ones (
		// RunClient reads an empty value as absent)
		FPlatformMisc::SetEnvironmentVar(TEXT("UE59_WASM_SERVE_SECONDS"), *Serve);
		FPlatformMisc::SetEnvironmentVar(TEXT("UE59_WASM_NO_BROWSER"), bNoBrowser ? TEXT("1") : TEXT(""));
		GLaunch.bSetEnvironment = true;
		// As the Launch menu does (TurnkeyEditorSupport.cpp LaunchRunningMap without the Turnkey SDK pre-check): a launcher
		// session on the device; the editor starts it on its next tick
		FRequestPlaySessionParams::FLauncherDeviceInfo Device;
		Device.DeviceId = DeviceId;
		Device.DeviceName = DeviceId.Mid(DeviceId.Find(TEXT("@")) + 1);
		Device.bUpdateDeviceFlash = false;
		FRequestPlaySessionParams Params;
		Params.SessionDestination = EPlaySessionDestinationType::Launcher;
		Params.LauncherTargetDevice = Device;
		UE_LOGF(LogWasmLaunch, Display, "Wasm LAUNCH ON %ls (the editor's Launch On: RequestPlaySession with a launcher device)", *DeviceId);
		GLaunch.PendingRequest = Params;
		GLaunch.PendingDeviceId = DeviceId;
		GLaunch.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(&GLaunch, &FLaunch::Tick), 0.5f);
	}

	/** The first text of a widget's tree (a menu entry's label) */
	static FString FirstText(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("STextBlock"))
		{
			return StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
		{
			const FString Text = FirstText(Children->GetChildAt(Index));
			if (!Text.IsEmpty())
			{
				return Text;
			}
		}
		return FString();
	}

	/** Whether each entry of a menu's widget is enabled (its action can execute), by label */
	static void CollectEnabled(const TSharedRef<SWidget>& Widget, TMap<FString, bool>& OutEnabled)
	{
		if (Widget->GetType() == TEXT("SMenuEntryBlock"))
		{
			// as SMenuEntryBlock::IsEnabled, which its enabled attribute calls only when the widget is painted
			const TSharedPtr<const FMultiBlock> Block = StaticCastSharedRef<SMultiBlockBaseWidget>(Widget)->GetBlock();
			const TSharedPtr<const FUICommandList> ActionList = Block->GetActionList();
			const TSharedPtr<const FUICommandInfo> Action = Block->GetAction();
			OutEnabled.Add(FirstText(Widget), ActionList.IsValid() && Action.IsValid() ? ActionList->CanExecuteAction(Action.ToSharedRef()) : Block->GetDirectActions().CanExecute());
			return;
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
		{
			CollectEnabled(Children->GetChildAt(Index), OutEnabled);
		}
	}

	/** One line per entry: its path, whether it is enabled (greyed out when not) and its tooltip; then its submenu. The
	 *  enabled state is the menu widget's, as the user sees it */
	static void DumpMenu(UToolMenu* Menu, const FString& Path, int32 Depth, TArray<FString>& OutLines)
	{
		TMap<FString, bool> Enabled;
		CollectEnabled(UToolMenus::Get()->GenerateWidget(Menu), Enabled);
		for (const FToolMenuSection& Section : Menu->Sections)
		{
			for (const FToolMenuEntry& Entry : Section.Blocks)
			{
				const FString Label = Entry.Label.Get().ToString();
				if (Label.IsEmpty())
				{
					continue;
				}
				const bool* bEnabled = Enabled.Find(Label);
				const FString EntryPath = Path + TEXT(" > ") + Label;
				OutLines.Add(FString::Printf(TEXT("%ls\tenabled=%ls\ttooltip=%ls"), *EntryPath, bEnabled ? (*bEnabled ? TEXT("1") : TEXT("0")) : TEXT("?"),
					*Entry.ToolTip.Get().ToString().ReplaceCharWithEscapedChar()));
				if (!Entry.IsSubMenu() || Depth >= 3)
				{
					continue;
				}
				UToolMenu* SubMenu = nullptr;
				if (Entry.Name != NAME_None)
				{
					SubMenu = UToolMenus::Get()->GenerateSubMenu(Menu, Entry.Name);
				}
				else if (Entry.SubMenuData.ConstructMenu.NewToolMenu.IsBound())
				{
					// an unnamed submenu (a platform's flavors, a platform's devices): built from its delegate, as the menu does
					SubMenu = NewObject<UToolMenu>();
					SubMenu->Context = Menu->Context;
					Entry.SubMenuData.ConstructMenu.NewToolMenu.Execute(SubMenu);
				}
				if (SubMenu != nullptr)
				{
					DumpMenu(SubMenu, EntryPath, Depth + 1, OutLines);
				}
			}
		}
	}

	static void DumpPlatformsMenuNow(const FString& OutFile, bool bExit);

	/** Wasm.PlatformsMenu [-Out=<file>] [-Delay=<s>] [-Exit]: the Platforms menu as the editor builds it when opened */
	static void DumpPlatformsMenu(const TArray<FString>& Args)
	{
		FString OutFile;
		float Delay = 0.0f;
		bool bExit = false;
		for (const FString& Arg : Args)
		{
			if (!FParse::Value(*Arg, TEXT("-Out="), OutFile) && !FParse::Value(*Arg, TEXT("-Delay="), Delay) && Arg.Equals(TEXT("-Exit"), ESearchCase::IgnoreCase))
			{
				bExit = true;
			}
		}
		// the handle is kept so ShutdownModule removes a dump still waiting (the module can unload before -Delay= passes)
		if (GMenuDumpTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(GMenuDumpTicker);
		}
		GMenuDumpTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([OutFile, bExit](float)
		{
			GMenuDumpTicker.Reset();
			DumpPlatformsMenuNow(OutFile, bExit);
			return false;
		}), Delay);
	}

	static void DumpPlatformsMenuNow(const FString& OutFile, bool bExit)
	{
		LogMenuAndDevices();
		static const FName MenuName(TEXT("LevelEditor.MainMenu.Platforms"));
		if (!UToolMenus::Get()->IsMenuRegistered(MenuName))
		{
			// the Platforms entry registers its menu when it is opened (TurnkeySupportModule.cpp MakeTurnkeyMenuWidget)
			UToolMenu* Owner = NewObject<UToolMenu>();
			FToolMenuSection& Section = Owner->AddSection(TEXT("Platforms"));
			ITurnkeySupportModule::Get().MakeTurnkeyMenu(Section, FToolMenuInsert());
			for (const FToolMenuEntry& Entry : Section.Blocks)
			{
				if (Entry.SubMenuData.ConstructMenu.OnGetContent.IsBound())
				{
					Entry.SubMenuData.ConstructMenu.OnGetContent.Execute();
				}
			}
		}
		TArray<FString> Lines;
		if (UToolMenu* Menu = UToolMenus::Get()->GenerateMenu(MenuName, FToolMenuContext()))
		{
			DumpMenu(Menu, TEXT("Platforms"), 0, Lines);
		}
		for (const FString& Line : Lines)
		{
			UE_LOGF(LogWasmLaunch, Display, "Wasm PLATFORMSMENU %ls", *Line);
		}
		UE_LOGF(LogWasmLaunch, Display, "Wasm PLATFORMSMENU DONE entries=%d", Lines.Num());
		// A list that was asked for but not written fails the dump: a script reading -Out= would otherwise read a stale or missing file
		bool bWritten = true;
		if (!OutFile.IsEmpty())
		{
			bWritten = FFileHelper::SaveStringArrayToFile(Lines, *OutFile);
			if (!bWritten)
			{
				UE_LOGF(LogWasmLaunch, Error, "Wasm PLATFORMSMENU could not write %ls", *OutFile);
			}
		}
		if (bExit)
		{
			GLog->Flush();
			FPlatformMisc::RequestExitWithStatus(true, Lines.Num() > 0 && bWritten ? 0 : 1, TEXT("Wasm.PlatformsMenu"));
		}
	}
}

class FWasmPlatformEditorModule : public IModuleInterface
{
	IConsoleObject* Command = nullptr;
	IConsoleObject* MenuCommand = nullptr;
	IConsoleObject* PreviewCommand = nullptr;
	IConsoleObject* PreviewStopCommand = nullptr;
	IConsoleObject* CameraSyncCommand = nullptr;
	UE::WasmPlatformEditor::FWasmForgeCompanionPreview CompanionPreview;

public:
	virtual void StartupModule() override
	{
		Command = IConsoleManager::Get().RegisterConsoleCommand(TEXT("Wasm.LaunchOn"),
			TEXT("The editor's Launch On for Wasm, scriptable: Wasm.LaunchOn [Wasm@<device>] [-ServeSeconds=N] [-NoBrowser] [-Exit]"),
			FConsoleCommandWithArgsDelegate::CreateStatic(&UE::WasmPlatformEditor::LaunchOn), ECVF_Default);
		MenuCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("Wasm.PlatformsMenu"),
			TEXT("Logs the Platforms menu's entries, whether each is enabled and its tooltip: Wasm.PlatformsMenu [-Out=<file>] [-Delay=<s>] [-Exit]"),
			FConsoleCommandWithArgsDelegate::CreateStatic(&UE::WasmPlatformEditor::DumpPlatformsMenu), ECVF_Default);
		PreviewCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("Wasm.Preview"),
			TEXT("Launch side-by-side borderless WebGPU Companion Preview with live Editor camera sync: Wasm.Preview [desktop|deferred|forward|compat] [-Stage=<dir>] [-Port=8910] [-NoCameraSync] [-NoBrowser]"),
			FConsoleCommandWithArgsDelegate::CreateRaw(&CompanionPreview, &UE::WasmPlatformEditor::FWasmForgeCompanionPreview::ExecPreview), ECVF_Default);
		PreviewStopCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("Wasm.PreviewStop"),
			TEXT("Stops the WasmForge Companion WebGPU Preview server and releases browser camera sync."),
			FConsoleCommandWithArgsDelegate::CreateRaw(&CompanionPreview, &UE::WasmPlatformEditor::FWasmForgeCompanionPreview::ExecPreviewStop), ECVF_Default);
		CameraSyncCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("Wasm.CameraSync"),
			TEXT("Toggles or sets live Editor viewport camera sync to the companion WebGPU browser: Wasm.CameraSync [0|1]"),
			FConsoleCommandWithArgsDelegate::CreateRaw(&CompanionPreview, &UE::WasmPlatformEditor::FWasmForgeCompanionPreview::ExecCameraSync), ECVF_Default);

		CompanionPreview.RegisterMenus();
	}

	virtual void ShutdownModule() override
	{
		CompanionPreview.Shutdown();

		if (UE::WasmPlatformEditor::GMenuDumpTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(UE::WasmPlatformEditor::GMenuDumpTicker);
			UE::WasmPlatformEditor::GMenuDumpTicker.Reset();
		}
		for (IConsoleObject** Object : { &Command, &MenuCommand, &PreviewCommand, &PreviewStopCommand, &CameraSyncCommand })
		{
			if (*Object)
			{
				IConsoleManager::Get().UnregisterConsoleObject(*Object);
				*Object = nullptr;
			}
		}
	}
};

IMPLEMENT_MODULE(FWasmPlatformEditorModule, WasmPlatformEditor);

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Interfaces/ITargetDevice.h"
#include "Interfaces/ITargetPlatformControls.h"
#include "ITargetDeviceService.h"
#include "ITargetDeviceServiceManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWasmDefaultBrowserVariantTest, "System.Platforms.Wasm.DefaultBrowserVariant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * The Wasm platform, not its cook flavor Wasm_ASTC, is the default variant of every browser device. Each browser is a device
 * of both platforms under one name, so one device service holds the two as variants, and its default variant is the one
 * whose platform controls report the higher variant priority (TargetDeviceService). A launch that names no variant, such as
 * the Project Launcher's Basic Launch, cooks and runs that one. The priorities are read as the device service reads them,
 * from each platform's browser device; then each device service that holds a browser of both platforms is checked, where the
 * editor has made the device services
 */
bool FWasmDefaultBrowserVariantTest::RunTest(const FString& Parameters)
{
	static const FName NameWasm(TEXT("Wasm")), NameASTC(TEXT("Wasm_ASTC"));
	ITargetPlatform* Wasm = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Wasm"));
	ITargetPlatform* ASTC = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Wasm_ASTC"));
	if (!Wasm || !ASTC)
	{
		// The target platform manager loads them only where the Wasm SDK is found; this module is loaded either way
		AddInfo(TEXT("the Wasm target platforms are not loaded (no Wasm SDK found): not run"));
		return true;
	}
	const ITargetDevicePtr WasmDevice = Wasm->GetDefaultDevice();
	const ITargetDevicePtr ASTCDevice = ASTC->GetDefaultDevice();
	if (!TestTrue(TEXT("both platforms have a default browser device"), WasmDevice.IsValid() && ASTCDevice.IsValid()))
	{
		return false;
	}
	const float WasmPriority = WasmDevice->GetPlatformControls().GetVariantPriority();
	const float ASTCPriority = ASTCDevice->GetPlatformControls().GetVariantPriority();
	TestTrue(*FString::Printf(TEXT("Wasm's variant priority (%.2f) is above Wasm_ASTC's (%.2f)"), WasmPriority, ASTCPriority),
		WasmPriority > ASTCPriority);

	// The editor makes the device service manager when it loads DeviceManager; the test reads it only then, so it never starts
	// device services of its own
	TArray<TSharedPtr<ITargetDeviceService, ESPMode::ThreadSafe>> Services;
	if (FModuleManager::Get().IsModuleLoaded(TEXT("DeviceManager")))
	{
		if (ITargetDeviceServicesModule* ServicesModule = FModuleManager::GetModulePtr<ITargetDeviceServicesModule>(TEXT("TargetDeviceServices")))
		{
			ServicesModule->GetDeviceServiceManager()->GetServices(Services);
		}
	}
	int32 Checked = 0;
	for (const TSharedPtr<ITargetDeviceService, ESPMode::ThreadSafe>& Service : Services)
	{
		if (!Service.IsValid() || !Service->GetDevice(NameWasm).IsValid() || !Service->GetDevice(NameASTC).IsValid())
		{
			continue;
		}
		const ITargetDevicePtr Default = Service->GetDevice();
		TestEqual(*FString::Printf(TEXT("the default variant of the device service %s"), *Service->GetDeviceName()),
			Default.IsValid() ? Default->GetPlatformControls().PlatformName() : FString(), NameWasm.ToString());
		++Checked;
	}
	if (Checked == 0)
	{
		AddInfo(TEXT("no device service holds a browser device of both Wasm platforms (the editor has made no device services, or has no message bus): only the variant priorities were checked"));
	}
	return true;
}

#endif
