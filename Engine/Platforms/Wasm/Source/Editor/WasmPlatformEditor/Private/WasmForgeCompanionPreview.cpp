// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// WasmForge Editor Companion WebGPU Preview & Live Viewport Camera Sync implementation.

#include "WasmForgeCompanionPreview.h"

#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "LevelEditorViewport.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Widgets/Notifications/SNotificationList.h"

DEFINE_LOG_CATEGORY_STATIC(LogWasmForgePreview, Log, All);

#define LOCTEXT_NAMESPACE "WasmForgeCompanionPreview"

namespace UE::WasmPlatformEditor
{
	namespace
	{
		FString TryParseBoundPortFromOutput(const FString& Text, int32 FallbackPort)
		{
			// Both wasmforge-cli serve and serve.py print "http://127.0.0.1:<port>/"
			int32 Idx = Text.Find(TEXT("http://127.0.0.1:"), ESearchCase::IgnoreCase);
			if (Idx == INDEX_NONE)
			{
				Idx = Text.Find(TEXT("http://localhost:"), ESearchCase::IgnoreCase);
			}
			if (Idx == INDEX_NONE)
			{
				return FString();
			}
			const int32 ColonIdx = Text.Find(TEXT(":"), ESearchCase::IgnoreCase, ESearchDir::FromStart, Idx + 7);
			if (ColonIdx == INDEX_NONE)
			{
				return FString();
			}
			FString Digits;
			for (int32 i = ColonIdx + 1; i < Text.Len(); ++i)
			{
				if (FChar::IsDigit(Text[i]))
				{
					Digits.AppendChar(Text[i]);
				}
				else
				{
					break;
				}
			}
			return Digits.IsEmpty() ? FString::FromInt(FallbackPort) : Digits;
		}

		FLevelEditorViewportClient* FindActivePerspectiveViewport()
		{
			if (!GEditor)
			{
				return nullptr;
			}
			FViewport* ActiveViewport = GEditor->GetActiveViewport();
			FLevelEditorViewportClient* FallbackPerspective = nullptr;
			for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
			{
				if (!Client || !Client->IsPerspective())
				{
					continue;
				}
				if (ActiveViewport && Client->Viewport == ActiveViewport)
				{
					return Client;
				}
				if (!FallbackPerspective)
				{
					FallbackPerspective = Client;
				}
			}
			return FallbackPerspective;
		}
	}

	void FWasmForgeCompanionPreview::RegisterMenus()
	{
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FWasmForgeCompanionPreview::ExtendMenus));
	}

	void FWasmForgeCompanionPreview::ExtendMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		UToolMenus* ToolMenus = UToolMenus::Get();
		if (!ToolMenus)
		{
			return;
		}

		auto PopulateSubmenu = [this](UToolMenu* SubMenu)
		{
			FToolMenuSection& LaunchSection = SubMenu->AddSection(TEXT("WasmForgeLaunch"), LOCTEXT("LaunchHeading", "Companion WebGPU Browser Preview"));

			LaunchSection.AddMenuEntry(
				TEXT("LaunchDesktopSM5"),
				LOCTEXT("LaunchDesktopSM5Label", "Preview Packaged Wasm — Desktop SM5 (Lumen)"),
				LOCTEXT("LaunchDesktopSM5Tip", "Serves Saved/StagedBuilds/Wasm via wasmforge-cli (COOP/COEP) and opens a borderless Chrome/Edge WebGPU companion window (?tier=desktop&wf-sync=1)."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Play")),
				FUIAction(FExecuteAction::CreateLambda([this]() { Launch(TEXT("desktop")); }))
			);

			LaunchSection.AddMenuEntry(
				TEXT("LaunchMobileDeferred"),
				LOCTEXT("LaunchMobileDeferredLabel", "Preview Packaged Wasm — Mobile Deferred"),
				LOCTEXT("LaunchMobileDeferredTip", "Opens the companion WebGPU preview window in Mobile Deferred tier (?tier=deferred&wf-sync=1)."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Play")),
				FUIAction(FExecuteAction::CreateLambda([this]() { Launch(TEXT("deferred")); }))
			);

			LaunchSection.AddMenuEntry(
				TEXT("LaunchMobileForward"),
				LOCTEXT("LaunchMobileForwardLabel", "Preview Packaged Wasm — Mobile Forward"),
				LOCTEXT("LaunchMobileForwardTip", "Opens the companion WebGPU preview window in Mobile Forward tier (?tier=forward&wf-sync=1)."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Play")),
				FUIAction(FExecuteAction::CreateLambda([this]() { Launch(TEXT("forward")); }))
			);

			LaunchSection.AddMenuEntry(
				TEXT("LaunchCompat"),
				LOCTEXT("LaunchCompatLabel", "Open WebGPU & Domestic GPU Diagnostics (?compat=1)"),
				LOCTEXT("LaunchCompatTip", "Opens the packaged build's live WebGPU compatibility & GPU benchmark diagnostics report."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Info")),
				FUIAction(FExecuteAction::CreateLambda([this]() { Launch(TEXT("compat"), FString(), 8910, false, true); }))
			);

			FToolMenuSection& ControlSection = SubMenu->AddSection(TEXT("WasmForgeControl"), LOCTEXT("ControlHeading", "Live Sync & Server"));

			ControlSection.AddMenuEntry(
				TEXT("ToggleCameraSync"),
				LOCTEXT("ToggleCameraSyncLabel", "Sync Editor Viewport Camera to Browser (20 Hz)"),
				LOCTEXT("ToggleCameraSyncTip", "Streams the active Editor perspective viewport location, rotation, and FOV into the companion WebGPU window via WasmWebBridge."),
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateLambda([this]() { SetCameraSyncEnabled(!bCameraSyncEnabled); }),
					FCanExecuteAction::CreateLambda([this]() { return IsServerRunning(); }),
					FIsActionChecked::CreateLambda([this]() { return bCameraSyncEnabled; })
				),
				EUserInterfaceActionType::ToggleButton
			);

			ControlSection.AddMenuEntry(
				TEXT("StopPreviewServer"),
				LOCTEXT("StopPreviewServerLabel", "Stop Companion Preview Server"),
				LOCTEXT("StopPreviewServerTip", "Stops the local WasmForge preview HTTP server and releases browser camera sync."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.X")),
				FUIAction(
					FExecuteAction::CreateLambda([this]() { Stop(); }),
					FCanExecuteAction::CreateLambda([this]() { return IsServerRunning(); })
				)
			);
		};

		if (UToolMenu* ToolsMenu = ToolMenus->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools")))
		{
			FToolMenuSection& Section = ToolsMenu->FindOrAddSection(TEXT("WasmForge"));
			Section.Label = LOCTEXT("WasmForgeToolsSection", "WasmForge");
			Section.AddSubMenu(
				TEXT("WasmForgeCompanionPreview"),
				LOCTEXT("WasmForgeMenuLabel", "WasmForge WebGPU Preview"),
				LOCTEXT("WasmForgeMenuTip", "Side-by-side real Chrome/Edge WebGPU preview of packaged Wasm builds with live Editor viewport camera sync."),
				FNewToolMenuDelegate::CreateLambda(PopulateSubmenu),
				false,
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Viewports"))
			);
		}
	}

	void FWasmForgeCompanionPreview::Shutdown()
	{
		UToolMenus::UnRegisterStartupCallback(this);
		if (UToolMenus* ToolMenus = UToolMenus::TryGet())
		{
			ToolMenus->UnregisterOwner(this);
		}
		Stop();
	}

	bool FWasmForgeCompanionPreview::IsServerRunning() const
	{
		FProcHandle HandleCopy = ServerProc;
		return HandleCopy.IsValid() && FPlatformProcess::IsProcRunning(HandleCopy);
	}

	FString FWasmForgeCompanionPreview::ResolveStageDirectory(const FString& StageOverride) const
	{
		if (!StageOverride.IsEmpty())
		{
			return FPaths::ConvertRelativePathToFull(StageOverride);
		}
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("StagedBuilds"), TEXT("Wasm")));
	}

	bool FWasmForgeCompanionPreview::FindServerExecutable(FString& OutExe, FString& OutArgsPrefix) const
	{
		const FString WasmRoot = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::EngineDir(), TEXT("Platforms"), TEXT("Wasm")));

#if PLATFORM_WINDOWS
		const TCHAR* CliName = TEXT("wasmforge-cli.exe");
		const TCHAR* PlatformBin = TEXT("Win64");
#elif PLATFORM_MAC
		const TCHAR* CliName = TEXT("wasmforge-cli");
		const TCHAR* PlatformBin = TEXT("Mac");
#else
		const TCHAR* CliName = TEXT("wasmforge-cli");
		const TCHAR* PlatformBin = TEXT("Linux");
#endif

		const TArray<FString> CliCandidates = {
			FPaths::Combine(WasmRoot, TEXT("Programs"), TEXT("wasmforge-cli"), TEXT("target"), TEXT("release"), CliName),
			FPaths::Combine(WasmRoot, TEXT("Binaries"), PlatformBin, CliName),
		};

		for (const FString& Candidate : CliCandidates)
		{
			if (FPaths::FileExists(Candidate))
			{
				OutExe = Candidate;
				OutArgsPrefix = TEXT("serve");
				return true;
			}
		}

		// Fallback to Python serve.py (which also implements /__wasmforge/editor-camera SSE relay)
		const FString ServePy = FPaths::Combine(WasmRoot, TEXT("Build"), TEXT("Tools"), TEXT("web"), TEXT("serve.py"));
		if (!FPaths::FileExists(ServePy))
		{
			return false;
		}

		FString PythonExe;
		const FString EmsdkRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("WASM_EMSDK_ROOT"));
		if (!EmsdkRoot.IsEmpty())
		{
			TArray<FString> FoundPy;
#if PLATFORM_WINDOWS
			IFileManager::Get().FindFilesRecursive(FoundPy, *FPaths::Combine(EmsdkRoot, TEXT("python")), TEXT("python.exe"), true, false);
#else
			IFileManager::Get().FindFilesRecursive(FoundPy, *FPaths::Combine(EmsdkRoot, TEXT("python")), TEXT("python3"), true, false);
#endif
			if (FoundPy.Num() > 0)
			{
				PythonExe = FoundPy[0];
			}
		}
		if (PythonExe.IsEmpty())
		{
#if PLATFORM_WINDOWS
			PythonExe = TEXT("python.exe");
#else
			PythonExe = TEXT("python3");
#endif
		}
		OutExe = PythonExe;
		OutArgsPrefix = FString::Printf(TEXT("\"%s\""), *ServePy);
		return true;
	}

	FString FWasmForgeCompanionPreview::FindCompanionBrowserExecutable() const
	{
#if PLATFORM_WINDOWS
		struct FBrowserLoc { const TCHAR* Exe; const TCHAR* EnvVar; const TCHAR* SubPath; };
		static const FBrowserLoc Candidates[] = {
			{ TEXT("chrome.exe"), TEXT("ProgramFiles"), TEXT("Google/Chrome/Application") },
			{ TEXT("chrome.exe"), TEXT("ProgramFiles(x86)"), TEXT("Google/Chrome/Application") },
			{ TEXT("chrome.exe"), TEXT("LOCALAPPDATA"), TEXT("Google/Chrome/Application") },
			{ TEXT("msedge.exe"), TEXT("ProgramFiles(x86)"), TEXT("Microsoft/Edge/Application") },
			{ TEXT("msedge.exe"), TEXT("ProgramFiles"), TEXT("Microsoft/Edge/Application") },
		};
		for (const FBrowserLoc& C : Candidates)
		{
			const FString Base = FPlatformMisc::GetEnvironmentVariable(C.EnvVar);
			if (!Base.IsEmpty())
			{
				const FString Exe = FPaths::Combine(Base, C.SubPath, C.Exe);
				if (FPaths::FileExists(Exe))
				{
					return Exe;
				}
			}
		}
#elif PLATFORM_MAC
		const TArray<FString> Candidates = {
			TEXT("/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"),
			TEXT("/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge"),
		};
		for (const FString& Exe : Candidates)
		{
			if (FPaths::FileExists(Exe))
			{
				return Exe;
			}
		}
#else
		const TArray<FString> Candidates = {
			TEXT("/usr/bin/google-chrome"),
			TEXT("/usr/bin/chromium"),
			TEXT("/usr/bin/microsoft-edge"),
		};
		for (const FString& Exe : Candidates)
		{
			if (FPaths::FileExists(Exe))
			{
				return Exe;
			}
		}
#endif
		return FString();
	}

	void FWasmForgeCompanionPreview::OpenCompanionBrowser(const FString& Url) const
	{
		const FString BrowserExe = FindCompanionBrowserExecutable();
		if (!BrowserExe.IsEmpty())
		{
			const FString ProfileDir = FPaths::ConvertRelativePathToFull(
				FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Wasm"), TEXT("CompanionPreviewProfile")));
			IFileManager::Get().MakeDirectory(*ProfileDir, true);

			// Borderless companion app window sitting cleanly beside Unreal Editor
			const FString Args = FString::Printf(
				TEXT("--app=\"%s\" --window-size=1280,720 --user-data-dir=\"%s\" --no-first-run --no-default-browser-check"),
				*Url, *ProfileDir);
			FProcHandle BrowserProc = FPlatformProcess::CreateProc(
				*BrowserExe, *Args, true, false, false, nullptr, 0, nullptr, nullptr);
			if (BrowserProc.IsValid())
			{
				FPlatformProcess::CloseProc(BrowserProc);
				return;
			}
		}

		// Fallback to OS default browser
		FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
	}

	void FWasmForgeCompanionPreview::NotifyUser(const FText& Message, bool bIsError) const
	{
		if (bIsError)
		{
			UE_LOG(LogWasmForgePreview, Error, TEXT("%s"), *Message.ToString());
		}
		else
		{
			UE_LOG(LogWasmForgePreview, Display, TEXT("%s"), *Message.ToString());
		}
		if (FSlateApplication::IsInitialized())
		{
			FNotificationInfo Info(Message);
			Info.ExpireDuration = bIsError ? 6.0f : 3.5f;
			Info.bFireAndForget = true;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}

	bool FWasmForgeCompanionPreview::EnsureServerStarted(const FString& StageDir, int32 PreferredPort)
	{
		if (IsServerRunning() && ActiveStageDir.Equals(StageDir, ESearchCase::IgnoreCase))
		{
			return true;
		}

		StopServerProcessOnly();

		FString Exe, ArgsPrefix;
		if (!FindServerExecutable(Exe, ArgsPrefix))
		{
			NotifyUser(LOCTEXT("NoServerTool", "WasmForge Preview: neither wasmforge-cli nor serve.py was found under Engine/Platforms/Wasm."), true);
			return false;
		}

		const FString Args = FString::Printf(
			TEXT("%s --root \"%s\" --bind 127.0.0.1 --port %d --port-tries 10"),
			*ArgsPrefix, *StageDir, PreferredPort);

		FPlatformProcess::CreatePipe(ServerReadPipe, ServerWritePipe);
		ServerProc = FPlatformProcess::CreateProc(
			*Exe, *Args, false, true, true, nullptr, 0, *StageDir, ServerWritePipe, nullptr);
		if (!ServerProc.IsValid())
		{
			StopServerProcessOnly();
			NotifyUser(FText::Format(LOCTEXT("LaunchServerFailed", "WasmForge Preview: failed to start preview server ({0})."), FText::FromString(Exe)), true);
			return false;
		}

		ActiveStageDir = StageDir;
		ActivePort = PreferredPort;

		// Briefly read server startup banner (up to 1.5s) to discover the exact bound port if --port-tries bumped it
		FString Collected;
		const double Deadline = FPlatformTime::Seconds() + 1.5;
		while (FPlatformTime::Seconds() < Deadline && FPlatformProcess::IsProcRunning(ServerProc))
		{
			const FString Chunk = FPlatformProcess::ReadPipe(ServerReadPipe);
			if (!Chunk.IsEmpty())
			{
				Collected += Chunk;
				const FString ParsedPort = TryParseBoundPortFromOutput(Collected, PreferredPort);
				if (!ParsedPort.IsEmpty())
				{
					ActivePort = FCString::Atoi(*ParsedPort);
					break;
				}
			}
			FPlatformProcess::Sleep(0.05f);
		}

		if (!FPlatformProcess::IsProcRunning(ServerProc))
		{
			StopServerProcessOnly();
			NotifyUser(FText::Format(LOCTEXT("ServerExitedEarly", "WasmForge Preview: server exited unexpectedly: {0}"), FText::FromString(Collected.Left(240))), true);
			return false;
		}

		UE_LOG(LogWasmForgePreview, Display, TEXT("WasmForge Companion Preview server listening at http://127.0.0.1:%d/ (root=%s, tool=%s)"),
			ActivePort, *StageDir, *Exe);
		return true;
	}

	bool FWasmForgeCompanionPreview::Launch(const FString& Tier, const FString& StageOverride, int32 PreferredPort, bool bEnableCameraSync, bool bOpenBrowser)
	{
		const FString StageDir = ResolveStageDirectory(StageOverride);
		const FString IndexHtml = FPaths::Combine(StageDir, TEXT("index.html"));
		if (!FPaths::FileExists(IndexHtml))
		{
			NotifyUser(
				FText::Format(
					LOCTEXT("MissingStagedBuild", "WasmForge Preview: no packaged Wasm build found at '{0}'. Run Platforms -> Package Project -> Wasm (or Wasm.LaunchOn) first."),
					FText::FromString(StageDir)),
				true);
			return false;
		}

		if (!EnsureServerStarted(StageDir, PreferredPort))
		{
			return false;
		}

		FString Query;
		const FString LowerTier = Tier.ToLower();
		if (LowerTier == TEXT("compat"))
		{
			Query = TEXT("compat=1");
		}
		else if (LowerTier == TEXT("deferred") || LowerTier == TEXT("forward") || LowerTier == TEXT("desktop"))
		{
			Query = FString::Printf(TEXT("tier=%s"), *LowerTier);
		}
		if (bEnableCameraSync && LowerTier != TEXT("compat"))
		{
			if (!Query.IsEmpty())
			{
				Query += TEXT("&");
			}
			Query += TEXT("wf-sync=1");
		}

		const FString Url = Query.IsEmpty()
			? FString::Printf(TEXT("http://127.0.0.1:%d/index.html"), ActivePort)
			: FString::Printf(TEXT("http://127.0.0.1:%d/index.html?%s"), ActivePort, *Query);

		SetCameraSyncEnabled(bEnableCameraSync && LowerTier != TEXT("compat"));

		if (bOpenBrowser)
		{
			OpenCompanionBrowser(Url);
		}

		NotifyUser(FText::Format(
			LOCTEXT("PreviewStarted", "WasmForge Companion Preview ready at {0} (Camera Sync: {1})"),
			FText::FromString(Url),
			bCameraSyncEnabled ? LOCTEXT("On", "ON") : LOCTEXT("Off", "OFF")));
		return true;
	}

	void FWasmForgeCompanionPreview::SetCameraSyncEnabled(bool bEnabled)
	{
		if (bEnabled == bCameraSyncEnabled)
		{
			return;
		}
		bCameraSyncEnabled = bEnabled;
		bHasLastCamera = false;

		if (bCameraSyncEnabled)
		{
			if (!CameraTicker.IsValid())
			{
				CameraTicker = FTSTicker::GetCoreTicker().AddTicker(
					FTickerDelegate::CreateRaw(this, &FWasmForgeCompanionPreview::TickCameraSync),
					0.05f); // 20 Hz
			}
			UE_LOG(LogWasmForgePreview, Display, TEXT("WasmForge Companion Preview: live Editor viewport camera sync ENABLED (20 Hz)."));
		}
		else
		{
			if (CameraTicker.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(CameraTicker);
				CameraTicker.Reset();
			}
			if (IsServerRunning())
			{
				PostCameraPayload(TEXT("{\"release\":true}"));
			}
			UE_LOG(LogWasmForgePreview, Display, TEXT("WasmForge Companion Preview: live Editor viewport camera sync DISABLED."));
		}
	}

	bool FWasmForgeCompanionPreview::TickCameraSync(float DeltaTime)
	{
		if (!bCameraSyncEnabled || !IsServerRunning())
		{
			bCameraSyncEnabled = false;
			CameraTicker.Reset();
			return false;
		}
		if (bPostInFlight)
		{
			return true;
		}

		FLevelEditorViewportClient* Client = FindActivePerspectiveViewport();
		if (!Client)
		{
			return true;
		}

		const FVector Loc = Client->GetViewLocation();
		const FRotator Rot = Client->GetViewRotation();
		const float Fov = Client->ViewFOV;

		if (bHasLastCamera)
		{
			const bool bLocSame = FVector::DistSquared(Loc, LastCamLocation) < 0.01f; // < 0.1 cm
			const bool bRotSame = Rot.Equals(LastCamRotation, 0.05f);
			const bool bFovSame = FMath::IsNearlyEqual(Fov, LastCamFov, 0.1f);
			if (bLocSame && bRotSame && bFovSame)
			{
				return true;
			}
		}

		LastCamLocation = Loc;
		LastCamRotation = Rot;
		LastCamFov = Fov;
		bHasLastCamera = true;

		const FString Json = FString::Printf(
			TEXT("{\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"pitch\":%.3f,\"yaw\":%.3f,\"roll\":%.3f,\"fov\":%.2f}"),
			Loc.X, Loc.Y, Loc.Z, Rot.Pitch, Rot.Yaw, Rot.Roll, Fov);
		PostCameraPayload(Json);
		return true;
	}

	void FWasmForgeCompanionPreview::PostCameraPayload(const FString& JsonBody)
	{
		bPostInFlight = true;
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
		Req->SetURL(FString::Printf(TEXT("http://127.0.0.1:%d/__wasmforge/editor-camera"), ActivePort));
		Req->SetVerb(TEXT("POST"));
		Req->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Req->SetContentAsString(JsonBody);
		Req->SetTimeout(1.0f);
		Req->OnProcessRequestComplete().BindLambda([this](FHttpRequestPtr, FHttpResponsePtr, bool)
		{
			bPostInFlight = false;
			ActiveHttpRequest.Reset();
		});
		ActiveHttpRequest = Req;
		if (!Req->ProcessRequest())
		{
			bPostInFlight = false;
			ActiveHttpRequest.Reset();
		}
	}

	void FWasmForgeCompanionPreview::StopServerProcessOnly()
	{
		if (ActiveHttpRequest.IsValid())
		{
			ActiveHttpRequest->CancelRequest();
			ActiveHttpRequest.Reset();
		}
		bPostInFlight = false;

		if (ServerProc.IsValid())
		{
			if (FPlatformProcess::IsProcRunning(ServerProc))
			{
				FPlatformProcess::TerminateProc(ServerProc, true);
			}
			FPlatformProcess::CloseProc(ServerProc);
			ServerProc.Reset();
		}
		if (ServerReadPipe || ServerWritePipe)
		{
			FPlatformProcess::ClosePipe(ServerReadPipe, ServerWritePipe);
			ServerReadPipe = nullptr;
			ServerWritePipe = nullptr;
		}
		ActiveStageDir.Reset();
	}

	void FWasmForgeCompanionPreview::Stop()
	{
		if (bCameraSyncEnabled)
		{
			SetCameraSyncEnabled(false);
		}
		if (CameraTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(CameraTicker);
			CameraTicker.Reset();
		}
		if (IsServerRunning())
		{
			UE_LOG(LogWasmForgePreview, Display, TEXT("WasmForge Companion Preview server stopped."));
		}
		StopServerProcessOnly();
	}

	void FWasmForgeCompanionPreview::ExecPreview(const TArray<FString>& Args)
	{
		FString Tier = TEXT("desktop");
		FString StageOverride;
		int32 Port = 8910;
		bool bSync = true;
		bool bOpenBrowser = true;

		for (const FString& Arg : Args)
		{
			if (FParse::Value(*Arg, TEXT("-Stage="), StageOverride))
			{
			}
			else if (FParse::Value(*Arg, TEXT("-Port="), Port))
			{
			}
			else if (Arg.Equals(TEXT("-NoCameraSync"), ESearchCase::IgnoreCase))
			{
				bSync = false;
			}
			else if (Arg.Equals(TEXT("-NoBrowser"), ESearchCase::IgnoreCase))
			{
				bOpenBrowser = false;
			}
			else if (Arg.Equals(TEXT("desktop"), ESearchCase::IgnoreCase) ||
				Arg.Equals(TEXT("deferred"), ESearchCase::IgnoreCase) ||
				Arg.Equals(TEXT("forward"), ESearchCase::IgnoreCase) ||
				Arg.Equals(TEXT("compat"), ESearchCase::IgnoreCase))
			{
				Tier = Arg.ToLower();
			}
		}

		Launch(Tier, StageOverride, Port, bSync, bOpenBrowser);
	}

	void FWasmForgeCompanionPreview::ExecPreviewStop(const TArray<FString>& Args)
	{
		Stop();
	}

	void FWasmForgeCompanionPreview::ExecCameraSync(const TArray<FString>& Args)
	{
		if (Args.Num() > 0)
		{
			const bool bEnable = Args[0] != TEXT("0") && !Args[0].Equals(TEXT("false"), ESearchCase::IgnoreCase) && !Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase);
			SetCameraSyncEnabled(bEnable);
		}
		else
		{
			SetCameraSyncEnabled(!bCameraSyncEnabled);
		}
	}
}

#undef LOCTEXT_NAMESPACE
