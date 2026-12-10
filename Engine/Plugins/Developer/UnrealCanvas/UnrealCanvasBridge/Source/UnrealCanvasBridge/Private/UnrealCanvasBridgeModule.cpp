// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeModule.h"
#include "CoreMinimal.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasRenderCommon.h"
#include "UnrealCanvasServerClient.h"
#include "UnrealCanvasProjectScanner.h"
#include "UnrealCanvasProcessLaunch.h"
#include "UnrealCanvasBridgeSettingsCustomization.h"
#include "UnrealCanvasProjectSettings.h"
#include "UnrealCanvasProjectSettingsCustomization.h"
#include "UnrealCanvasBridgeTools.h"
#include "UnrealCanvasToolList.h"
#include "UnrealCanvasConsoleCommandTool.h"
#include "UnrealCanvasConsoleVariableTools.h"
#include "UnrealCanvasPromoteAssets.h"
#include "UnrealCanvasViewportCameraTools.h"
#include "UnrealCanvasBridgeTelemetry.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Cache/UnrealCanvasCacheTools.h"
#include "Media/UnrealCanvasMediaTools.h"
#include "Cutout/UnrealCanvasCutoutTools.h"
#include "Gsplat/UnrealCanvasGsplatTools.h"
#include "Reflection/UnrealCanvasReflectionTools.h"
#include "MeshOps/UnrealCanvasMeshIO.h"
#include "MeshOps/UnrealCanvasMeshOpsTools.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "Install/UnrealCanvasInstallState.h"
#include "Install/UnrealCanvasInstallDecision.h"
#include "Install/UnrealCanvasInstaller.h"
#include "Install/UnrealCanvasAssetInstaller.h"
#include "Install/UnrealCanvasAssetPlan.h"
#include "Install/UnrealCanvasRemoteCatalog.h"
#include "WindowShare/UnrealCanvasWindowShare.h"
#include "WindowShare/UnrealCanvasWindowShareTools.h"
#include "UnrealCanvasRemoteDrag.h"
#include "UnrealCanvasAssetDragWatch.h"
#include "UnrealCanvasViewportStreamer.h"
#include "UnrealCanvasEditorRegistry.h"
#include "UnrealCanvasPanel.h"
#include "UnrealCanvasVersionManager.h"
#include "PropertyEditorModule.h"
#include "IModelContextProtocolModule.h"
#include "Modules/ModuleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "ToolMenus.h"
#include "ISettingsModule.h"
#include "Styling/AppStyle.h"
#include "Toolkits/GlobalEditorCommonCommands.h"
#include "HAL/PlatformProcess.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/CoreDelegates.h"
#include "Misc/MessageDialog.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Async/Async.h"
#include "Engine/Engine.h"
#include "HttpModule.h"
#include "HttpServerModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"
#include "UnrealCanvasBridgeStyle.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Interfaces/IMainFrameModule.h"
#include "LevelEditor.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "MCPClientToolset/MCPClientToolset.h"
#include "MCPClientToolset/MCPClientToolsetSubsystem.h"
#include "MCPClientToolset/MCPToolsetSettings.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"

DEFINE_LOG_CATEGORY(LogUnrealCanvasBridge);

// Dedicated category for verbatim forwarding from the server's stdout+stderr.
DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasServer, Display, All);

IMPLEMENT_MODULE(FUnrealCanvasBridgeModule, UnrealCanvasBridge)

#define LOCTEXT_NAMESPACE "FUnrealCanvasBridgeModule"

namespace UE::UnrealCanvasBridge::Private
{
	TArray<TSharedRef<IModelContextProtocolTool>> MakeAllTools(bool bWithLevelTools)
	{
		FUnrealCanvasToolList ToolList;

		// The tools UnrealCanvasBridgeTools.cpp defines. A tool with a feature file of its own registers
		// from there instead.
		ToolList.PanelTools.Append({
			MakeShared<FUnrealCanvasStatusTool>(),
			MakeShared<FUnrealCanvasPrintToLogTool>(),
		});
		ToolList.LevelTools.Append({
			MakeShared<FUnrealCanvasPassesTool>(),
			MakeShared<FUnrealCanvasVariablesTool>(),
			MakeShared<FUnrealCanvasRenderTool>(),
			MakeShared<FUnrealCanvasSequenceRenderTool>(),
			MakeShared<FUnrealCanvasBuildAndRenderRepositionSequenceTool>(),
			MakeShared<FUnrealCanvasSaveSceneSnapshotTool>(),
			MakeShared<FUnrealCanvasStartViewportStreamTool>(),
			MakeShared<FUnrealCanvasSetViewportStreamFpsTool>(),
			MakeShared<FUnrealCanvasStopViewportStreamTool>(),
			MakeShared<FUnrealCanvasImportAssetTool>(),
			MakeShared<FUnrealCanvasExportAssetTool>(),
			MakeShared<FUnrealCanvasSpawnMeshAtTool>(),
			MakeShared<FUnrealCanvasSetSkyboxTool>(),
			MakeShared<FUnrealCanvasSetCameraTool>(),
			MakeShared<FUnrealCanvasGetAssetsByTypeTool>(),
			MakeShared<FUnrealCanvasGetSelectedAssetsTool>(),
			MakeShared<FUnrealCanvasGetActorsByTypeTool>(),
			MakeShared<FUnrealCanvasGetCameraActorsTool>(),
			MakeShared<FUnrealCanvasResolveRenderResolutionTool>(),
			MakeShared<FUnrealCanvasPickActorTool>(),
			MakeShared<FUnrealCanvasAssignStencilTool>(),
			MakeShared<FUnrealCanvasClearStencilTool>(),
			MakeShared<FUnrealCanvasClearAllStencilsTool>(),
			MakeShared<FUnrealCanvasSetStencilColorMapTool>(),
			MakeShared<FUnrealCanvasSetDepthRangeTool>(),
			MakeShared<FUnrealCanvasSetCaptureStageTool>(),
			MakeShared<FUnrealCanvasSetCaptureAnnotationsTool>(),
			MakeShared<FUnrealCanvasSetShowAnnotationsInViewportTool>(),
			MakeShared<FUnrealCanvasSetAnnotationRenderModeTool>(),
			// Ask-the-Assistant — canvas → in-editor assistant (EDA)
			MakeShared<FUnrealCanvasAskAssistantTool>(),
			MakeShared<FUnrealCanvasGetAssistantStatusTool>(),
		});

		AddCacheTools(ToolList);
		AddMediaTools(ToolList);
		AddMeshOpsTools(ToolList);
		AddPromoteAssetsTools(ToolList);
		AddViewportCameraTools(ToolList);
		AddGsplatTools(ToolList);
		AddCutoutTools(ToolList);
		AddReflectionTools(ToolList);
		AddConsoleVariableTools(ToolList);
		AddConsoleCommandTools(ToolList);
		AddWindowShareTools(ToolList);
		AddRemoteDragTools(ToolList);
		AddAssetDragWatchTools(ToolList);

		TArray<TSharedRef<IModelContextProtocolTool>> Tools = MoveTemp(ToolList.PanelTools);
		if (bWithLevelTools)
		{
			Tools.Append(MoveTemp(ToolList.LevelTools));
		}
		return Tools;
	}
}

void FUnrealCanvasBridgeModule::RegisterTools()
{
	// Callable from settings PostEditChangeProperty, which can fire before
	// LateStartup has confirmed the MCP module; the first real registration
	// happens there.
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("ModelContextProtocol")))
	{
		return;
	}

	IModelContextProtocolModule& MCP = IModelContextProtocolModule::GetChecked();

	// Remove any previously registered instances to avoid duplicates on server refresh
	for (const TSharedRef<IModelContextProtocolTool>& Tool : RegisteredTools)
	{
		MCP.RemoveTool(Tool);
	}
	RegisteredTools = UE::UnrealCanvasBridge::Private::MakeAllTools(bHasLevelEditor);

	TArray<FString> Names;
	Names.Reserve(RegisteredTools.Num());
	for (const TSharedRef<IModelContextProtocolTool>& Tool : RegisteredTools)
	{
		MCP.AddTool(Tool);
		Names.Add(Tool->GetName());
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Registered MCP tools: %ls.", *FString::Join(Names, TEXT(", ")));
}

const FName FUnrealCanvasBridgeModule::UnrealCanvasTabId(TEXT("UnrealCanvasBoard"));

void FUnrealCanvasBridgeModule::StartupModule()
{
	// Modules shut down in reverse load order, so loading HTTP here keeps it up through this
	// module's ShutdownModule and destructor, which cancel requests still in flight.
	FModuleManager::LoadModuleChecked<FHttpModule>("HTTP");

	// The mesh tools' worker tasks use UObjects: exit waits for them.
	UE::UnrealCanvasBridge::MeshOps::RegisterMeshWorkExitWait(&UE::UnrealCanvasBridge::MeshOps::StopMeshOps);

	// Log the supported range so a dev can cross-check against a separately
	// launched server's startup line without grepping.
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Supports %ls v%ls.",
		UE::UnrealCanvas::ExternalNames::ServerName, *UE::UnrealCanvasBridge::Private::SupportedServerRangeString());

	/**
	 * Hand the render module the preset the user configured.
	 *
	 * `UUnrealCanvasBridgeSettings::MrgPreset` is this module's property and stays this module's property --
	 * moving it would have changed its config section and silently discarded every preset already
	 * chosen. UnrealCanvasRender asks for it instead, which is what lets the render code live outside a
	 * plugin that drags in Python, WebBrowser and OpenCV.
	 *
	 * Read through GetDefault at CALL time, not captured now, so a preset changed in Editor
	 * Preferences takes effect on the next render rather than on the next editor launch.
	 */
	UE::UnrealCanvasBridge::Render::SetDefaultPresetProvider([]() -> TSoftObjectPtr<UMovieGraphConfig>
	{
		const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
		return Settings ? Settings->MrgPreset : TSoftObjectPtr<UMovieGraphConfig>();
	});

	// The <ConversionCacheMountRoot> conversion-cache mount is owned by
	// UUnrealCanvasAssetConversionCache: its disk backing lives under the Unreal Canvas
	// project's storage root (learned from artifact paths at first use), so
	// registration is dynamic, not a startup concern.

	// Bound here rather than at the call site so an outcome still gets reported when
	// the panel that started the run has been closed, which a download this long
	// makes likely.
	AssetInstaller.OnAssetInstallFinished().AddRaw(this, &FUnrealCanvasBridgeModule::HandleAssetInstallFinished);
	Installer.OnInstallFinished().AddRaw(this, &FUnrealCanvasBridgeModule::HandleServerInstallFinished);
	RemoteCatalog->OnChanged().AddRaw(this, &FUnrealCanvasBridgeModule::HandleRemoteCatalogChanged);
	Installer.SetActiveVersionFolderProvider([this]() { return ActiveVersionFolder; });

	OnEngineInitCompleteHandle = FCoreDelegates::OnFEngineLoopInitComplete.AddRaw(this, &FUnrealCanvasBridgeModule::LateStartup);
}

void FUnrealCanvasBridgeModule::LateStartup()
{
	// The editor registry needs no MCP server, so an editor without one still says whether it has a level.
	// A full editor creates its level editor after this point; an app without a level never does.
	FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
	if (TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor())
	{
		HandleLevelEditorCreated(LevelEditor);
	}
	else
	{
		OnLevelEditorCreatedHandle = LevelEditorModule.OnLevelEditorCreated().AddRaw(this, &FUnrealCanvasBridgeModule::HandleLevelEditorCreated);
	}
	IMainFrameModule& MainFrameModule = FModuleManager::LoadModuleChecked<IMainFrameModule>(TEXT("MainFrame"));
	if (MainFrameModule.IsWindowInitialized())
	{
		bMainFrameCreated = true;
	}
	else
	{
		OnMainFrameCreatedHandle = MainFrameModule.OnMainFrameCreationFinished().AddRaw(this, &FUnrealCanvasBridgeModule::HandleMainFrameCreated);
	}
	OnEditorPreExitHandle = FEditorDelegates::OnEditorPreExit.AddRaw(this, &FUnrealCanvasBridgeModule::HandleEditorPreExit);
	// The window stream starts with the first shared window, after the entry was first written.
	OnWindowSharePortChangedHandle = UE::UnrealCanvasBridge::WindowShare::OnStreamPortChanged().AddRaw(this, &FUnrealCanvasBridgeModule::PublishToEditorRegistry);

	if (!FModuleManager::Get().IsModuleLoaded(TEXT("ModelContextProtocol")))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] ModelContextProtocol module not available.");
		return;
	}

	IModelContextProtocolModule& MCP = IModelContextProtocolModule::GetChecked();

	// Register now (covers the case where server is already running at module load)
	RegisterTools();

	// Re-register whenever the server starts or restarts
	OnRefreshToolsHandle = MCP.OnRefreshTools().AddRaw(this, &FUnrealCanvasBridgeModule::RegisterTools);

	// Ensure the MCP HTTP server is running (GEngine is now available)
	EnsureMCPServer();
	PublishToEditorRegistry();

	// Register the UnrealCanvasBridgeSettings details customization. PropertyEditor
	// is reliably loaded by PostEngineInit.
	{
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyEditor.RegisterCustomClassLayout(
			UUnrealCanvasBridgeSettings::StaticClass()->GetFName(),
			FOnGetDetailCustomizationInstance::CreateStatic(&FUnrealCanvasBridgeSettingsCustomization::MakeInstance));
		PropertyEditor.RegisterCustomClassLayout(
			UUnrealCanvasProjectSettings::StaticClass()->GetFName(),
			FOnGetDetailCustomizationInstance::CreateStatic(&FUnrealCanvasProjectSettingsCustomization::MakeInstance));
		PropertyEditor.NotifyCustomizationModuleChanged();
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Registered settings customizations for '%ls' and '%ls'.",
			*UUnrealCanvasBridgeSettings::StaticClass()->GetName(),
			*UUnrealCanvasProjectSettings::StaticClass()->GetName());
	}

	// Scan Config/<SharedFolderName>/ once at editor open so the log shows what targets
	// exist before the first launch resolves one.
	{
		const TArray<FUnrealCanvasProjectTargetInfo> Targets = UnrealCanvasProjectScanner::ScanTargets();
		if (Targets.Num() > 0)
		{
			TArray<FString> Names;
			for (const FUnrealCanvasProjectTargetInfo& T : Targets)
			{
				Names.Add(T.FolderName);
			}
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Discovered %d Unreal Canvas project target(s): %ls",
				Targets.Num(), *FString::Join(Names, TEXT(", ")));
		}
	}

	// Launch the server sidecar process
	LaunchServer();

	// After the launch, not before: the launch's discovery is what tells the catalog
	// which builds are already installed, so the first index response cannot start a
	// download of a build this machine already has.
	RefreshRemoteCatalog(/*bUserInitiated=*/false);
	bLaunchCatalogRequested = true;
	SettleLaunchUpdateCheck();

	// Watch for server crashes and auto-restart (check every 2 seconds)
	WatchdogHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FUnrealCanvasBridgeModule::TickWatchdog), 2.0f);

	// Poll buffered stdout/stderr from server at 4 Hz.
	PipeReaderHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FUnrealCanvasBridgeModule::TickPipeReader), 0.25f);

	// Register the dockable web browser tab
	RegisterTab();
}

void FUnrealCanvasBridgeModule::HandleLevelEditorCreated(TSharedPtr<ILevelEditor> LevelEditor)
{
	if (bHasLevelEditor)
	{
		return;
	}
	bHasLevelEditor = true;
	if (OnLevelEditorCreatedHandle.IsValid())
	{
		FModuleManager::GetModuleChecked<FLevelEditorModule>(TEXT("LevelEditor")).OnLevelEditorCreated().Remove(OnLevelEditorCreatedHandle);
		OnLevelEditorCreatedHandle.Reset();
	}
	OnMapChangeHandle = FEditorDelegates::MapChange.AddRaw(this, &FUnrealCanvasBridgeModule::HandleMapChange);
	OnPostSaveWorldHandle = FEditorDelegates::PostSaveWorldWithContext.AddRaw(this, &FUnrealCanvasBridgeModule::HandlePostSaveWorld);

	RegisterTools();
	PublishToEditorRegistry();
}

void FUnrealCanvasBridgeModule::HandleMainFrameCreated(TSharedPtr<SWindow> /*RootWindow*/, bool /*bIsRunningStartupDialog*/)
{
	bMainFrameCreated = true;
	if (IMainFrameModule* MainFrameModule = FModuleManager::GetModulePtr<IMainFrameModule>(TEXT("MainFrame")))
	{
		MainFrameModule->OnMainFrameCreationFinished().Remove(OnMainFrameCreatedHandle);
	}
	OnMainFrameCreatedHandle.Reset();
	PublishToEditorRegistry();
}

void FUnrealCanvasBridgeModule::HandleMapChange(uint32 MapChangeFlags)
{
	// Rebuilds and teardowns keep the level, or are followed by the NewMap that changes it.
	if ((MapChangeFlags & MapChangeEventFlags::NewMap) != 0)
	{
		PublishToEditorRegistry();
	}
}

void FUnrealCanvasBridgeModule::HandlePostSaveWorld(UWorld* World, FObjectPostSaveContext /*Context*/)
{
	if (GEditor && World == GEditor->GetEditorWorldContext().World())
	{
		PublishToEditorRegistry();
	}
}

void FUnrealCanvasBridgeModule::HandleEditorPreExit()
{
	bEditorExiting = true;
	UE::UnrealCanvasBridge::EditorRegistry::Withdraw();
}

void FUnrealCanvasBridgeModule::PublishToEditorRegistry()
{
	// Until the main frame exists, only a level editor's arrival answers whether there is one.
	if (bEditorExiting || (!bHasLevelEditor && !bMainFrameCreated))
	{
		return;
	}

	UE::UnrealCanvasBridge::EditorRegistry::FEntry Entry;
	Entry.bHasLevelEditor = bHasLevelEditor;
	Entry.MCPServerPort = MCPServerPort;
	// 0 stays 0: readers take it, as StartViewportStream does, for the fixed port.
	Entry.ViewportStreamPort = ViewportStreamPort;
	Entry.WindowSharePort = static_cast<uint16>(UE::UnrealCanvasBridge::WindowShare::GetStreamPort());
	const UWorld* World = (bHasLevelEditor && GEditor) ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (World)
	{
		Entry.Level = World->GetOutermost()->GetName();
	}
	UE::UnrealCanvasBridge::EditorRegistry::Publish(Entry);
}

void FUnrealCanvasBridgeModule::ShutdownModule()
{
	UE::UnrealCanvasBridge::MeshOps::UnregisterMeshWorkExitWait();

	// Supersede any in-flight probe continuation and version scan before tearing down state.
	++LaunchGeneration;
	bShutDown = true;
	RemoteCatalog->Shutdown();
	if (AutoInstallRetryHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutoInstallRetryHandle);
		AutoInstallRetryHandle.Reset();
	}

	UE::UnrealCanvasBridge::EditorRegistry::Withdraw();
	UE::UnrealCanvasBridge::ShutdownAssetDragWatch();
	if (OnMapChangeHandle.IsValid())
	{
		FEditorDelegates::MapChange.Remove(OnMapChangeHandle);
		OnMapChangeHandle.Reset();
	}
	if (OnPostSaveWorldHandle.IsValid())
	{
		FEditorDelegates::PostSaveWorldWithContext.Remove(OnPostSaveWorldHandle);
		OnPostSaveWorldHandle.Reset();
	}
	if (OnEditorPreExitHandle.IsValid())
	{
		FEditorDelegates::OnEditorPreExit.Remove(OnEditorPreExitHandle);
		OnEditorPreExitHandle.Reset();
	}
	if (OnWindowSharePortChangedHandle.IsValid())
	{
		UE::UnrealCanvasBridge::WindowShare::OnStreamPortChanged().Remove(OnWindowSharePortChangedHandle);
		OnWindowSharePortChangedHandle.Reset();
	}
	if (OnMainFrameCreatedHandle.IsValid())
	{
		if (IMainFrameModule* MainFrameModule = FModuleManager::GetModulePtr<IMainFrameModule>(TEXT("MainFrame")))
		{
			MainFrameModule->OnMainFrameCreationFinished().Remove(OnMainFrameCreatedHandle);
		}
		OnMainFrameCreatedHandle.Reset();
	}
	if (OnLevelEditorCreatedHandle.IsValid())
	{
		if (FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor")))
		{
			LevelEditorModule->OnLevelEditorCreated().Remove(OnLevelEditorCreatedHandle);
		}
		OnLevelEditorCreatedHandle.Reset();
	}

	if (OnEngineInitCompleteHandle.IsValid())
	{
		FCoreDelegates::OnFEngineLoopInitComplete.Remove(OnEngineInitCompleteHandle);
		OnEngineInitCompleteHandle.Reset();
	}
	if (WatchdogHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(WatchdogHandle);
		WatchdogHandle.Reset();
	}
	if (PipeReaderHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PipeReaderHandle);
		PipeReaderHandle.Reset();
	}
	if (ToolsetRefreshHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ToolsetRefreshHandle);
		ToolsetRefreshHandle.Reset();
	}
	FUnrealCanvasViewportStreamer::Get().Stop();
	StopServer();
	UnregisterTab();

	// Unregister the MCP toolsets before the editor tears down its registry.
	UnregisterMCPClientToolsets();

	if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")) && UObjectInitialized() && !IsEngineExitRequested())
	{
		FPropertyEditorModule& PropertyEditor = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyEditor.UnregisterCustomClassLayout(UUnrealCanvasBridgeSettings::StaticClass()->GetFName());
		PropertyEditor.UnregisterCustomClassLayout(UUnrealCanvasProjectSettings::StaticClass()->GetFName());
	}

	if (!FModuleManager::Get().IsModuleLoaded(TEXT("ModelContextProtocol")))
	{
		// MCP module already unloaded — delegate and tools are gone, nothing to clean up.
		OnRefreshToolsHandle.Reset();
		return;
	}

	IModelContextProtocolModule& MCP = IModelContextProtocolModule::GetChecked();

	if (OnRefreshToolsHandle.IsValid())
	{
		MCP.OnRefreshTools().Remove(OnRefreshToolsHandle);
		OnRefreshToolsHandle.Reset();
	}

	for (const TSharedRef<IModelContextProtocolTool>& Tool : RegisteredTools)
	{
		MCP.RemoveTool(Tool);
	}
	RegisteredTools.Empty();
}

// ── Dockable web tab ─────────────────────────────────────────────────────────

namespace UE::UnrealCanvasBridge::Private
{
	/** Starts the Unreal Canvas app (the UnrealCanvasApp program), the way the Tools menu starts Live Link Hub. */
	static void LaunchUnrealCanvasApp()
	{
		const auto Notify = [](const FText& InText, const FText& InSubText, bool bInSucceeded)
		{
			FNotificationInfo Info(InText);
			Info.SubText = InSubText;
			Info.ExpireDuration = bInSucceeded ? 4.0f : 8.0f;
			Info.bFireAndForget = true;
			if (const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
			{
				Item->SetCompletionState(bInSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
			}
		};
		const FText ErrorTitle = LOCTEXT("LaunchUnrealCanvasAppErrorTitle", "Could not launch Unreal Canvas App");

		// This editor's build configuration first, else the one a plain build of the app makes.
		const FString ConfiguredPath = FPlatformProcess::GenerateApplicationPath(TEXT("UnrealCanvasApp"), FApp::GetBuildConfiguration());
		const FString DevelopmentPath = FPlatformProcess::GenerateApplicationPath(TEXT("UnrealCanvasApp"), EBuildConfiguration::Development);
		const FString AppPath = IFileManager::Get().FileExists(*ConfiguredPath) ? ConfiguredPath : DevelopmentPath;
		if (!IFileManager::Get().FileExists(*AppPath))
		{
			Notify(ErrorTitle, FApp::IsEngineInstalled()
				? LOCTEXT("LaunchUnrealCanvasAppNotInstalled", "This engine does not include Unreal Canvas App.")
				: LOCTEXT("LaunchUnrealCanvasAppNotBuilt", "Unreal Canvas App is not built: build the UnrealCanvasApp target."), false);
			return;
		}

		// Either build running is the app, whichever one this editor would start.
		if (FPlatformProcess::IsApplicationRunning(*FPaths::GetCleanFilename(ConfiguredPath))
			|| FPlatformProcess::IsApplicationRunning(*FPaths::GetCleanFilename(DevelopmentPath)))
		{
			Notify(ErrorTitle, LOCTEXT("LaunchUnrealCanvasAppRunning", "Unreal Canvas App is already running."), false);
			return;
		}

		constexpr bool bLaunchDetached = true;
		constexpr bool bLaunchHidden = false;
		constexpr bool bLaunchReallyHidden = false;
		FProcHandle ProcHandle = FPlatformProcess::CreateProc(*AppPath, TEXT(""), bLaunchDetached, bLaunchHidden, bLaunchReallyHidden, nullptr, 0, nullptr, nullptr, nullptr);
		if (!ProcHandle.IsValid())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Could not start the Unreal Canvas app at %ls.", *AppPath);
			Notify(ErrorTitle, LOCTEXT("LaunchUnrealCanvasAppFailed", "Its process could not be started."), false);
			return;
		}
		FPlatformProcess::CloseProc(ProcHandle);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Started the Unreal Canvas app: %ls", *AppPath);
		Notify(LOCTEXT("LaunchedUnrealCanvasApp", "Launched Unreal Canvas App"), FText::GetEmpty(), true);
	}
}

void FUnrealCanvasBridgeModule::RegisterTab()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		UnrealCanvasTabId,
		FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
		{
			if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
			{
				Module->ScheduleToolsetRefresh();
			}
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				[
					SNew(SUnrealCanvasPanel)
						.InitialURL(GetDefault<UUnrealCanvasBridgeSettings>()->UnrealCanvasServerURL)
				];
		}))
		.SetDisplayName(LOCTEXT("UnrealCanvasTabTitle", "Unreal Canvas"))
		.SetTooltipText(LOCTEXT("UnrealCanvasTabTooltip", "Node-graph canvas for AI asset generation"))
		.SetIcon(FSlateIcon(FUnrealCanvasBridgeStyle::Get().GetStyleSetName(), "UnrealCanvasBridge.TabIcon"))
		.SetAutoGenerateMenuEntry(false)
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());

	// Register a Tools menu entry and a Level Editor toolbar button so the user
	// can open the tab from either the menu bar or the toolbar. The toolbar
	// button is gated on the bShowToolbarButton setting (see RefreshToolbarButton).
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([this]()
	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
		FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("UnrealCanvasBridge"), LOCTEXT("UnrealCanvasMenuSection", "Unreal Canvas"));
		Section.AddMenuEntry(
			TEXT("OpenUnrealCanvasTab"),
			LOCTEXT("OpenUnrealCanvasMenu", "Unreal Canvas"),
			LOCTEXT("OpenUnrealCanvasMenuTooltip", "Open the Unreal Canvas AI asset generation canvas"),
			FSlateIcon(FUnrealCanvasBridgeStyle::Get().GetStyleSetName(), "UnrealCanvasBridge.TabIcon"),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(UnrealCanvasTabId);
			}))
		);
		Section.AddMenuEntry(
			TEXT("LaunchUnrealCanvasApp"),
			LOCTEXT("LaunchUnrealCanvasAppMenu", "Launch Unreal Canvas App"),
			LOCTEXT("LaunchUnrealCanvasAppMenuTooltip", "Start Unreal Canvas App, which runs on its own, without a project."),
			FSlateIcon(FUnrealCanvasBridgeStyle::Get().GetStyleSetName(), "UnrealCanvasBridge.TabIcon"),
			FUIAction(FExecuteAction::CreateStatic(&UE::UnrealCanvasBridge::Private::LaunchUnrealCanvasApp))
		);

		RefreshToolbarButton();
		RegisterAppMenu();
	}));

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Registered Unreal Canvas dockable tab (Tools > Unreal Canvas).");
}

namespace UE::UnrealCanvasBridge::Private
{
	static const FName AppMenuName(TEXT("UnrealCanvasBridge.MainMenu"));
	static const FName AppMenuSubMenus[] = { TEXT("Edit"), TEXT("Window"), TEXT("Help") };
}

void FUnrealCanvasBridgeModule::RegisterAppMenu()
{
	using namespace UE::UnrealCanvasBridge::Private;

	UToolMenus* ToolMenus = UToolMenus::Get();
	if (ToolMenus->IsMenuRegistered(AppMenuName))
	{
		return;
	}

	UToolMenu* MenuBar = ToolMenus->RegisterMenu(AppMenuName, NAME_None, EMultiBoxType::MenuBar);
	MenuBar->StyleName = TEXT("WindowMenuBar");

	// Unreal Canvas's own settings first, then the editor-wide pages. The two global commands resolve through MainFrame's
	// command list, which a host building this menu with IMainFrameModule::MakeMainMenu puts in the menu context.
	UToolMenu* EditMenu = MenuBar->AddSubMenu(TEXT("MainMenu"), NAME_None, AppMenuSubMenus[0], LOCTEXT("AppMenuEdit", "Edit"));
	{
		FToolMenuSection& Section = EditMenu->AddSection(TEXT("Settings"), LOCTEXT("AppMenuSettingsSection", "Settings"));
		Section.AddMenuEntry(
			TEXT("UnrealCanvasSettings"),
			LOCTEXT("AppMenuUnrealCanvasSettings", "Unreal Canvas Settings..."),
			LOCTEXT("AppMenuUnrealCanvasSettingsTooltip", "Unreal Canvas version, build and AI model folders, and developer mode."),
			FSlateIcon(FUnrealCanvasBridgeStyle::Get().GetStyleSetName(), "UnrealCanvasBridge.TabIcon"),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
				FModuleManager::LoadModuleChecked<ISettingsModule>("Settings").ShowViewer(Settings->GetContainerName(), Settings->GetCategoryName(), Settings->GetSectionName());
			})));
		Section.AddMenuEntry(FGlobalEditorCommonCommands::Get().OpenEditorPreferences);
		Section.AddMenuEntry(FGlobalEditorCommonCommands::Get().OpenProjectSettings);
		Section.AddMenuEntry(
			TEXT("Plugins"),
			LOCTEXT("AppMenuPlugins", "Plugins..."),
			LOCTEXT("AppMenuPluginsTooltip", "Open the plugin browser."),
			FSlateIcon(TEXT("PluginStyle"), "Plugins.TabIcon"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TEXT("PluginsEditor"))); })));
	}

	UToolMenu* WindowMenu = MenuBar->AddSubMenu(TEXT("MainMenu"), NAME_None, AppMenuSubMenus[1], LOCTEXT("AppMenuWindow", "Window"));
	{
		FToolMenuSection& Section = WindowMenu->AddSection(TEXT("Log"), LOCTEXT("AppMenuLogSection", "Log"));
		Section.AddMenuEntry(
			TEXT("OutputLog"),
			LOCTEXT("AppMenuOutputLog", "Output Log"),
			LOCTEXT("AppMenuOutputLogTooltip", "The editor log, the server's output included."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Log.TabIcon"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TEXT("OutputLog"))); })));
	}

	UToolMenu* HelpMenu = MenuBar->AddSubMenu(TEXT("MainMenu"), NAME_None, AppMenuSubMenus[2], LOCTEXT("AppMenuHelp", "Help"));
	{
		FToolMenuSection& Section = HelpMenu->AddSection(TEXT("Logs"), LOCTEXT("AppMenuLogsSection", "Logs"));
		Section.AddMenuEntry(
			TEXT("OpenLogsFolder"),
			LOCTEXT("AppMenuOpenLogsFolder", "Open Logs Folder"),
			LOCTEXT("AppMenuOpenLogsFolderTooltip", "The folder with this app's log files, to attach to a bug report."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.FolderOpen"),
			FUIAction(FExecuteAction::CreateLambda([]() { FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(FPaths::ProjectLogDir())); })));
	}
}

void FUnrealCanvasBridgeModule::UnregisterTab()
{
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(UnrealCanvasTabId);

	// Pull the toolbar button and Tools menu entries back out. Guarded because
	// ShutdownModule can run during engine teardown after UObjects are gone.
	if (UObjectInitialized() && !IsEngineExitRequested() && UToolMenus::IsToolMenuUIEnabled())
	{
		UToolMenus::Get()->RemoveSection(TEXT("LevelEditor.LevelEditorToolBar.User"), TEXT("UnrealCanvasBridge"));
		UToolMenus::Get()->RemoveSection(TEXT("LevelEditor.MainMenu.Tools"), TEXT("UnrealCanvasBridge"));

		using namespace UE::UnrealCanvasBridge::Private;
		for (const FName SubMenu : AppMenuSubMenus)
		{
			UToolMenus::Get()->RemoveMenu(UToolMenus::JoinMenuPaths(AppMenuName, SubMenu));
		}
		UToolMenus::Get()->RemoveMenu(AppMenuName);
	}
}

void FUnrealCanvasBridgeModule::RefreshToolbarButton()
{
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (!ToolMenus)
	{
		return;
	}

	// Always clear first so a toggle-off removes the button and a toggle-on
	// doesn't stack a duplicate entry over an existing one.
	ToolMenus->RemoveSection(TEXT("LevelEditor.LevelEditorToolBar.User"), TEXT("UnrealCanvasBridge"));

	if (!GetDefault<UUnrealCanvasBridgeSettings>()->bShowToolbarButton)
	{
		ToolMenus->RefreshAllWidgets();
		return;
	}

	UToolMenu* Toolbar = ToolMenus->ExtendMenu(TEXT("LevelEditor.LevelEditorToolBar.User"));
	FToolMenuSection& Section = Toolbar->FindOrAddSection(TEXT("UnrealCanvasBridge"));
	Section.AddEntry(FToolMenuEntry::InitToolBarButton(
		TEXT("OpenUnrealCanvasTab"),
		FUIAction(FExecuteAction::CreateLambda([]()
		{
			FGlobalTabmanager::Get()->TryInvokeTab(UnrealCanvasTabId);
		})),
		LOCTEXT("OpenUnrealCanvasToolbar", "Unreal Canvas"),
		LOCTEXT("OpenUnrealCanvasToolbarTooltip", "Open the Unreal Canvas AI asset generation canvas"),
		FSlateIcon(FUnrealCanvasBridgeStyle::Get().GetStyleSetName(), "UnrealCanvasBridge.ToolbarIcon")));

	// Rebuild any already-generated toolbar widgets so a live toggle shows immediately.
	ToolMenus->RefreshAllWidgets();
}

// ── MCP server auto-start ────────────────────────────────────────────────────

/** OS-assigned free loopback TCP port (bind 127.0.0.1:0, read it back); 0 on failure.
 *  Gives each editor its own MCP + viewport ports. */
static uint16 FindFreeLocalPort()
{
	uint16 Port = 0;
	if (ISocketSubsystem* SocketSub = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
	{
		bool bIsValid = false;
		TSharedRef<FInternetAddr> BindAddr = SocketSub->CreateInternetAddr();
		BindAddr->SetIp(TEXT("127.0.0.1"), bIsValid);
		BindAddr->SetPort(0); // 0 = let the OS assign a free ephemeral port
		if (bIsValid)
		{
			if (FSocket* Socket = SocketSub->CreateSocket(NAME_Stream, TEXT("UnrealCanvasBridgeFreePortProbe"), BindAddr->GetProtocolType()))
			{
				if (Socket->Bind(*BindAddr))
				{
					Port = static_cast<uint16>(Socket->GetPortNo());
				}
				Socket->Close();
				SocketSub->DestroySocket(Socket);
			}
		}
	}
	if (Port == 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] FindFreeLocalPort could not acquire an ephemeral port; caller uses a fixed port instead (multi-editor isolation degraded).");
	}
	return Port;
}

/** Binds a TCP socket to Address and releases it at once. True when the bind succeeded. */
static bool CanBindLocalAddress(ISocketSubsystem& SocketSub, const FInternetAddr& Address)
{
	bool bBound = false;
	if (FSocket* Socket = SocketSub.CreateSocket(NAME_Stream, TEXT("UnrealCanvasBridgePortFreeProbe"), Address.GetProtocolType()))
	{
		bBound = Socket->Bind(Address);
		Socket->Close();
		SocketSub.DestroySocket(Socket);
	}
	return bBound;
}

/** True when TCP binds of Port on both the loopback and the wildcard address succeed right now,
 *  tested by binding and releasing each immediately. Read this as "no local holder conflicts with
 *  the bind FHttpListener is about to attempt", not as a guarantee that the bind will succeed.
 *
 *  Both addresses, because neither probe covers the other. FHttpListener binds whatever its config
 *  says: "localhost" (the default) maps to the loopback address and "any" to the wildcard
 *  (HttpServerConfig.h, HttpListener.cpp). On Windows a wildcard bind succeeds while another socket,
 *  even one in this process, holds the port on loopback only, and a loopback bind succeeds while
 *  another socket holds it on the wildcard. A wildcard-only probe would call the default listener's
 *  port free while that listener serves it. Requiring both can report "not free" for a port the
 *  real listener would have got, and the cost of that is only the ephemeral fallback.
 *
 *  Also deliberately a socket probe rather than FHttpServerModule::GetHttpRouter(Port, true): that
 *  reads like a query but is not one. On a miss it constructs an FHttpListener and calls
 *  StartListening(), and when the bind SUCCEEDS it keeps the listener and returns a valid router
 *  (HttpServerModule.cpp) - so asking it "is this port free" both answers yes and makes the answer
 *  yes, leaving this process holding the well-known port even on paths where MCP never ends up
 *  served there, which would stop any later editor from adopting it.
 *
 *  Either way the answer is a point-in-time observation and something can take Port between the
 *  probe and the real bind; callers must confirm the bind afterwards rather than trust this
 *  (see ListenerIsBoundOnPort). */
static bool IsLocalPortFree(uint32 Port)
{
	ISocketSubsystem* SocketSub = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!SocketSub)
	{
		return false;
	}

	TSharedRef<FInternetAddr> LoopbackAddr = SocketSub->CreateInternetAddr();
	LoopbackAddr->SetLoopbackAddress();
	TSharedRef<FInternetAddr> AnyAddr = SocketSub->CreateInternetAddr();
	AnyAddr->SetAnyAddress();
	if (!AnyAddr->IsPortValid(Port))
	{
		return false;
	}
	LoopbackAddr->SetPort(static_cast<int32>(Port));
	AnyAddr->SetPort(static_cast<int32>(Port));

	return CanBindLocalAddress(*SocketSub, *LoopbackAddr) && CanBindLocalAddress(*SocketSub, *AnyAddr);
}

/** True when a listener in THIS process is bound and listening on Port.
 *
 *  The order of the two tests is load-bearing. The free-port probe runs FIRST and short-circuits,
 *  because the registry call below is not a query on every path. Nothing holding Port means no
 *  listener here is bound to it either, so the answer is already no - and asking anyway would let
 *  GetHttpRouter answer by TAKING the port (see IsLocalPortFree). Reaching the registry call
 *  therefore implies something holds Port, and the only question left is whether that something is
 *  this process.
 *
 *  Why GetHttpRouter(Port, bFailOnBindFailure=true) is the right discriminator for that question,
 *  since the reasoning is not local (HttpServerModule.cpp, GetHttpRouter):
 *
 *    - The existing-listener path is NOT an unconditional hand-back of that router: it returns the
 *      cached one only `if (ExistingListener->Get()->IsListening())`, true only for a listener that
 *      fully initialized and successfully bound. A healthy owner is answered from there.
 *    - A dead listener is instead evicted from the map and re-created, and this time
 *      bFailOnBindFailure=true means the re-bind has to succeed for a router to come back. Given
 *      the guard above we only reach this holding-someone-else's-port case, where the re-bind
 *      fails, nullptr comes back, and the caller is correctly told this process does not own Port.
 *    - That IsListening() branch is itself gated on bHttpListenersEnabled, and when listeners are
 *      globally disabled the cached router IS handed back unconditionally. Nothing in the editor
 *      disables them, and the callers only ask after Start() calls StartAllListeners().
 *
 *  Side effects, both confined to the dead-listener path and both wanted: it evicts a listener that
 *  was serving nothing, and logs that eviction at Error.
 *
 *  One residual race, unavoidable rather than unnoticed: if the other process releases Port inside
 *  the window between the guard and the re-bind, the re-bind succeeds and this reports true for a
 *  freshly created listener carrying none of the MCP server's routes. That window is two
 *  back-to-back calls on one thread, and closing it would need to compare the returned router
 *  against the one the MCP server holds, which is private on FModelContextProtocolServer. */
static bool ListenerIsBoundOnPort(uint32 Port)
{
	if (IsLocalPortFree(Port))
	{
		return false;
	}
	return FHttpServerModule::Get().GetHttpRouter(Port, /*bFailOnBindFailure*/ true).IsValid();
}

void FUnrealCanvasBridgeModule::EnsureMCPServer()
{
	IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
	if (!Module)
	{
		return;
	}

	// Developer mode and -ModelContextProtocolPort= pin the viewport stream port to the fixed
	// 9880. For the MCP port they only switch bUseAnyFreeMCPPort off; otherwise it is decided by
	// what is actually listening.
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	uint32 IgnoredOverridePort = 0;
	const bool bHasExplicitPort = FParse::Value(FCommandLine::Get(), TEXT("ModelContextProtocolPort="), IgnoredOverridePort);
	const bool bDevMode = Settings->bUseDeveloperMode;
	const bool bUseFixedViewportPort = bHasExplicitPort || bDevMode;

	// GetServerPortNumber() already resolves -ModelContextProtocolPort= over the project setting.
	const uint32 ConfiguredPort = UE::ModelContextProtocol::GetServerPortNumber();

	// Developer mode ignores bUseAnyFreeMCPPort because the server it points at is not
	// launched here and so is never told another port. An explicit port is a request for that port.
	const bool bUseAnyFreePort = Settings->bUseAnyFreeMCPPort && !bDevMode && !bHasExplicitPort;

	// Is the MCP plugin's own server already up here on ConfiguredPort? Confirm that its listener
	// remains live below because IsRunning() reports the routes acquired during Start().
	FModelContextProtocolServer* Server = Module->GetServer();
	const bool bServerClaimsConfiguredPort = Server && Server->IsRunning() && Server->GetPort() == ConfiguredPort;

	// Confirm the claim against the listener registry. This IS the check for the adopt branch, not a
	// preamble to a later one: adopting changes nothing about the running server, so unlike the start
	// path below there is no post-state to re-confirm. See ListenerIsBoundOnPort for why this is the
	// only way to tell "serving here" from "another editor won the bind".
	const bool bOwnsConfiguredPort = bServerClaimsConfiguredPort && ListenerIsBoundOnPort(ConfiguredPort);

	if (bOwnsConfiguredPort)
	{
		// The plugin already auto-started here. Relocating it would silently break external MCP
		// clients configured against the well-known port, so adopt it instead. Tools
		// are unaffected: RegisterTools() ran before this and re-runs on OnRefreshTools, and
		// tools/list is answered from the toolset registry per request rather than at bind time.
		MCPServerPort = static_cast<uint16>(ConfiguredPort);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Using MCP server already on configured port %u.", ConfiguredPort);
		if (bUseAnyFreePort)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Always Use a Free MCP Port is on, but the MCP server already runs on configured port %u, so it stays there. Turn off the Model Context Protocol plugin's Auto Start Server to leave that port free.", ConfiguredPort);
		}
	}
	else
	{
		// Nothing is serving MCP here. Take ConfiguredPort when it is actually free so external MCP
		// clients keep a stable well-known port, unless bUseAnyFreePort leaves it to an editor; when
		// another editor already holds it, take an ephemeral one so concurrent editors keep their own
		// servers. If FindFreeLocalPort() finds nothing, this falls through to StartServer
		// on ConfiguredPort: a port we know is taken, or with bUseAnyFreePort a free one it then takes
		// after all. StartServer(0) would be worse, since the plugin would then report GetPort()==0.
		// The post-start confirmation below is what stops a taken port becoming a bad MCPServerPort.
		uint32 DesiredPort = ConfiguredPort;
		if (bUseAnyFreePort || !IsLocalPortFree(ConfiguredPort))
		{
			if (const uint16 FreePort = FindFreeLocalPort()) { DesiredPort = FreePort; }
		}

		Module->StartServer(DesiredPort, UE::ModelContextProtocol::GetServerUrlPath());

		// Confirm the listener after StartServer so MCPServerPort never identifies a port served by a
		// different editor when this process loses a later port-ownership race.
		FModelContextProtocolServer* StartedServer = Module->GetServer();
		const bool bStarted = StartedServer && StartedServer->IsRunning()
			&& ListenerIsBoundOnPort(StartedServer->GetPort());
		if (bStarted)
		{
			MCPServerPort = StartedServer->GetPort();
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Started MCP server on port %u.", static_cast<uint32>(MCPServerPort));
		}
		else
		{
			// The in-editor MCP server didn't bind. Log it and leave MCPServerPort 0 so no
			// non-serving port is handed to the sidecar; the WebUI comes up degraded and the user restarts.
			UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] MCP server failed to start on port %u.", DesiredPort);
		}
	}

	// Claim a per-instance stream port only on the production/spawn path; dev mode and the
	// -ModelContextProtocolPort= override keep the fixed 9880 (this stays 0).
	if (!bUseFixedViewportPort && ViewportStreamPort == 0)
	{
		ViewportStreamPort = FindFreeLocalPort();
	}
}

// ── Server lifecycle ─────────────────────────────────────────────────────────

namespace UE::UnrealCanvasBridge::Private
{

FServerVersion ParseSemver(const FString& VersionStr)
{
	// Strip any pre-release suffix after '-' ("0.4.0-beta" → "0.4.0"), split
	// on '.'. Unparseable leaves {0,0,0}, which feature-gating callers treat
	// as "ancient" and the launcher gate treats as "doesn't equal required."
	FString Trimmed = VersionStr;
	Trimmed.TrimStartAndEndInline();

	int32 HyphenIdx = INDEX_NONE;
	if (Trimmed.FindChar(TEXT('-'), HyphenIdx))
	{
		Trimmed.LeftInline(HyphenIdx);
	}

	TArray<FString> Parts;
	Trimmed.ParseIntoArray(Parts, TEXT("."), /*InCullEmpty*/ true);

	FServerVersion Result;
	if (Parts.Num() >= 3)
	{
		Result.Major = static_cast<uint32>(FCString::Atoi(*Parts[0]));
		Result.Minor = static_cast<uint32>(FCString::Atoi(*Parts[1]));
		Result.Patch = static_cast<uint32>(FCString::Atoi(*Parts[2]));
	}
	return Result;
}

/** Async GET /api/version; logs a LogUnrealCanvasBridge warning on mismatch.
 *  Dev-mode only (npm run dev:server) — production uses the sidecar gate. */
static void ProbeDeveloperModeVersion(const FString& UnrealCanvasServerOrigin)
{
	TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(UnrealCanvasServerOrigin + TEXT("/api/version"));
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(5.0);
	Request->OnProcessRequestComplete().BindLambda(
		[UnrealCanvasServerOrigin](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSuccess)
	{
		if (!bSuccess || !Resp.IsValid() || Resp->GetResponseCode() != 200)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Developer mode: could not reach %ls/api/version (HTTP %d). "
				"This is fine if the route is missing on an old %ls build, but if you're "
				"on a fresh checkout, ensure `npm run dev:server` is running and the version is within "
				"the plugin's supported range v%ls.",
				*UnrealCanvasServerOrigin,
				Resp.IsValid() ? Resp->GetResponseCode() : -1,
				UE::UnrealCanvas::ExternalNames::ServerName,
				*SupportedServerRangeString());
			return;
		}

		// {"version":"X.Y.Z","buildId":"..."}
		const FString Body = Resp->GetContentAsString();
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Body);
		TSharedPtr<FJsonObject> Json;
		if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Developer mode: /api/version returned non-JSON body (%d bytes). "
				"Likely an old %ls predating the route — rebuild for plugin v%ls.",
				Body.Len(), UE::UnrealCanvas::ExternalNames::ServerName, *UNREALCANVAS_SERVER_MAX_VERSION.ToString());
			return;
		}

		FString ReportedStr;
		Json->TryGetStringField(TEXT("version"), ReportedStr);
		const FServerVersion Reported = ParseSemver(ReportedStr);
		if (IsServerVersionSupported(Reported))
		{
			UE_LOGF(LogUnrealCanvasBridge, Log,
				"[UnrealCanvasBridge] Developer mode: %ls v%ls is within the plugin's supported range. ✓",
				UE::UnrealCanvas::ExternalNames::ServerName, *ReportedStr);
		}
		else
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Developer mode: %ls is v%ls but plugin supports v%ls. "
				"Rebuild %ls (`cargo build -p %ls` then restart `npm run dev:server`) "
				"or update the plugin's supported version range.",
				UE::UnrealCanvas::ExternalNames::ServerName, *ReportedStr, *SupportedServerRangeString(), UE::UnrealCanvas::ExternalNames::ServerName, UE::UnrealCanvas::ExternalNames::ServerName);
		}
	});
	Request->ProcessRequest();
}

FServerVersion ProbeServerVersion(const FString& ServerExe)
{
	// Blocks the calling thread; invoked from a threadpool worker so the game thread
	// stays responsive. clap's --version prints one line and exits.
	int32 ReturnCode = -1;
	FString Output;
	FString StdErr;
	if (!FPlatformProcess::ExecProcess(*ServerExe, TEXT("--version"), &ReturnCode, &Output, &StdErr) || ReturnCode != 0)
	{
		return FServerVersion{};
	}

	// Expected: "<ServerName> X.Y.Z\n". Last whitespace token gets fed to the
	// shared semver parser (same grammar used by the sidecar reader, so the
	// `--version` path and the version file's line-4 path can't drift).
	Output.TrimStartAndEndInline();
	int32 LastSpace = INDEX_NONE;
	Output.FindLastChar(TEXT(' '), LastSpace);
	FString VersionStr = (LastSpace != INDEX_NONE) ? Output.RightChop(LastSpace + 1) : Output;

	return ParseSemver(VersionStr);
}

} // namespace UE::UnrealCanvasBridge::Private

void FUnrealCanvasBridgeModule::SetServerState(EUnrealCanvasServerState NewState, const FText& Reason)
{
	ServerState = NewState;
	ServerStateReason = Reason;
	OnServerStateChangedDelegate.Broadcast(NewState, Reason);
}

void FUnrealCanvasBridgeModule::LaunchServer()
{
	using namespace UE::UnrealCanvasBridge::Private;

	check(!ServerProcess.IsValid());

	UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();

	// A launch attempt begins in the Starting state; the specific failure paths
	// below flip it to Failed, and the `ready` sentinel flips it to Ready.
	SetServerState(EUnrealCanvasServerState::Starting);

	FString ServerExe;

	// ── Developer Mode ───────────────────────────────────────────────────────────
	// Connect to an externally-running server at DeveloperModeURL instead of launching
	// a bundled server binary. The external stack must be started manually; the
	// recommended flow is `npm run dev:all` (Vite HMR on 1420 + the server on 7777),
	// which pairs with the default DeveloperModeURL value.
	if (Settings->bUseDeveloperMode)
	{
		Settings->UnrealCanvasServerURL = Settings->DeveloperModeURL;
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Developer mode enabled — connecting to %ls.", *Settings->UnrealCanvasServerURL);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Skipping the bundled server launch (use 'npm run dev:all' to run a local server).");
		// DeveloperModeURL targets the embedded browser (which may be Vite on
		// 1420), but the server's MCP transport always lives on 7777 in the
		// dev-loop scripts (`npm run dev:server`, `dev:all`, `serve`).
		const FString McpOrigin = TEXT("http://localhost:7777");
		RegisterMCPClientToolset(McpOrigin);
		// Probe /api/version on the dev-launched server so a forgot-to-rebuild
		// mismatch shows up as a clear LogUnrealCanvasBridge warning — devs read
		// logs; no modal in this path (production launcher gate handles users).
		ProbeDeveloperModeVersion(McpOrigin);
		return;
	}

	// ── Version Discovery & Selection ────────────────────────────────────────────
	// Local paths: every builds path that exists on disk, so the version dropdown
	// shows shared-folder builds and any local test folders the user has prepended.
	// Artifactory: the install root, where downloaded builds land.
	const TArray<FString> BuildsPaths = Settings->GetDiscoveryBuildsPaths();

	// An empty builds list is the first-run case for a Perforce-only user: the
	// install root has not been created yet. Fall through to resolution, which
	// reports no compatible version, and let the panel offer the install.
	if (BuildsPaths.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] No builds path exists yet. Searched: %ls",
			*FString::Join(Settings->BuildsSearchPaths, TEXT(", ")));
	}

	// Discover available versions across every reachable builds folder. A pinned
	// version resolves from its own folder instead: listing every build runs here
	// on the game thread during engine init and takes seconds on a network share (2.1 s
	// for 123 builds). The full list, for the version dropdown, loads in the
	// background, and only restarts the server if the resolved version changed.
	if (VersionManager.GetVersions().Num() == 0)
	{
		if (Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned
			&& VersionManager.DiscoverPinnedVersion(BuildsPaths, Settings->SelectedVersionFolder, Settings->bShowPreviewBuilds))
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Found pinned version %ls; listing all versions in the background.",
				*Settings->SelectedVersionFolder);
			RefreshAndResolve_Async([](bool)
			{
				if (const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
				{
					UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Listed %d Unreal Canvas versions in the background.",
						Module->VersionManager.GetVersions().Num());
				}
			});
		}
		else
		{
			VersionManager.DiscoverVersions(BuildsPaths, Settings->bShowPreviewBuilds);
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Discovered %d Unreal Canvas versions across %d builds path(s): %ls",
				VersionManager.GetVersions().Num(), BuildsPaths.Num(),
				*FString::Join(BuildsPaths, TEXT(", ")));
		}
	}

	// Resolve the active version per the current selection mode.
	// This intentionally does NOT auto-write Settings->SelectedVersionFolder — the pin is
	// user-set and persists across mode changes.
	const FUnrealCanvasVersionInfo* Resolved = VersionManager.ResolveActiveVersion(
		Settings->VersionSelectionMode, Settings->SelectedVersionFolder);

	if (!Resolved && Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning,
			"[UnrealCanvasBridge] Pinned version '%ls' not found across configured builds paths — falling back to Latest for this session.",
			*Settings->SelectedVersionFolder);
		WarnIfPinOnlyOnLocalPaths();
		Resolved = VersionManager.ResolveActiveVersion(
			EUnrealCanvasVersionSelectionMode::Latest, FString());
	}

	RebuildRemoteVersions();

	if (!Resolved && Settings->DownloadsBuildsAutomatically())
	{
		// The server was stopped and nothing resolves, so no build is running; a name
		// left from before the restart would make the panel think one still is.
		ActiveVersionFolder.Empty();
		// Nothing installed yet is the normal first run in this mode, not an error:
		// fetch the newest build if the catalog has one, and say what is happening.
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] No installed build yet; Latest comes from %ls.",
			*Settings->GetEffectiveStoreUrl());
		MaybeStartAutoInstall();
		ReportNoInstalledBuild();
		return;
	}

	if (!Resolved)
	{
		FText InstallReason;
		const UE::UnrealCanvasBridge::EUnrealCanvasInstallAction Action = EvaluateInstallAction(InstallReason);

		if (Action == UE::UnrealCanvasBridge::EUnrealCanvasInstallAction::InstallRequired && MaybeStartPerforceAutoInstall())
		{
			// Failed is the state the panel turns into the installing card once it sees the installer busy.
			SetServerState(EUnrealCanvasServerState::Failed, NSLOCTEXT("UnrealCanvasBridge", "InstallingPerforceBuild",
				"Installing the Unreal Canvas server included with the plugin."));
			return;
		}

		UE_LOGF(LogUnrealCanvasBridge, Error,
			"[UnrealCanvasBridge] No versions resolved across configured builds paths — cannot launch server.");

		if (Action == UE::UnrealCanvasBridge::EUnrealCanvasInstallAction::InstallRequired)
		{
			SetServerState(EUnrealCanvasServerState::Failed, NSLOCTEXT("UnrealCanvasBridge", "InstallRequiredReason",
				"Unreal Canvas is not installed on this machine yet."));
		}
		else
		{
			SetServerState(EUnrealCanvasServerState::Failed, InstallReason.IsEmpty()
				? NSLOCTEXT("UnrealCanvasBridge", "NoVersionResolvedReason",
					"No compatible Unreal Canvas version found in the configured builds paths.")
				: InstallReason);
		}
		return;
	}

	ActiveVersionFolder = Resolved->FolderName;
	if (!PendingUpdateVersion.IsEmpty() && ActiveVersionFolder == PendingUpdateVersion)
	{
		// A restart for any other reason (a crash, a settings change) lands on the update,
		// so there is nothing left to offer.
		SetPendingUpdate(FString());
	}
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Active version: %ls (%ls)",
		*ActiveVersionFolder, *Resolved->GetDisplayText().ToString());

	// ActiveVersionFolder is set first so the install keeps the resolved build from being
	// pruned: it is the fallback should the update fail.
	if (MaybeStartPerforceLaunchUpdate())
	{
		// Failed is the state the panel turns into the installing card once it sees the installer busy.
		SetServerState(EUnrealCanvasServerState::Failed, NSLOCTEXT("UnrealCanvasBridge", "UpdatingPerforceBuild",
			"Updating Unreal Canvas to the server included with the plugin."));
		return;
	}

	// Use the absolute path captured at discovery time so the active version
	// resolves regardless of which builds-path it came from.
	ServerExe = UE::UnrealCanvasBridge::GetServerExecutablePath(Resolved->FolderPath);

	if (!FPaths::FileExists(ServerExe))
	{
		UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] Unreal Canvas server binary not found at %ls.", *ServerExe);
		SetServerState(EUnrealCanvasServerState::Failed, FText::Format(
			NSLOCTEXT("UnrealCanvasBridge", "ServerExeMissingReason", "The Unreal Canvas server binary was not found at:\n{0}"),
			FText::FromString(ServerExe)));
		return;
	}

	// Defense-in-depth: dropdown filter already drops unsupported versions, but
	// Pinned mode can still target a stale folder. The range gate currently pins
	// MIN == MAX, so only the exact paired version passes; anything else is rejected
	// (unknown compatibility). The IsAtLeast feature-flag gates below still hold if
	// MIN and MAX later diverge into a real range.
	{
		const FServerVersion Discovered = ParseSemver(Resolved->UnrealCanvasServerVersion);
		if (Resolved->UnrealCanvasServerVersion.IsEmpty() || !IsServerVersionSupported(Discovered))
		{
			const FString Got = Resolved->UnrealCanvasServerVersion.IsEmpty() ? TEXT("<unset>") : Resolved->UnrealCanvasServerVersion;
			const FString Want = SupportedServerRangeString();
			const FText Title = NSLOCTEXT("UnrealCanvasBridge", "VersionMismatchTitle",
				"Unreal Canvas: incompatible server version");
			const FText Body = FText::Format(
				NSLOCTEXT("UnrealCanvasBridge", "VersionMismatchBody",
					"This Unreal Canvas plugin supports server v{0}, but the selected build at\n"
					"  {1}\nships server v{2}.\n\n"
					"Update the plugin (and rebuild it if you build from source), "
					"then restart Unreal Editor."),
				FText::FromString(Want),
				FText::FromString(Resolved->FolderPath),
				FText::FromString(Got));
			UE_LOGF(LogUnrealCanvasBridge, Error,
				"[UnrealCanvasBridge] Refusing to launch %ls — %ls=%ls, plugin supports %ls.",
				*ActiveVersionFolder, UE::UnrealCanvas::ExternalNames::ServerName, *Got, *Want);
			FMessageDialog::Open(EAppMsgType::Ok, Body, Title);
			SetServerState(EUnrealCanvasServerState::Failed, Body);
			ActiveVersionFolder.Empty();
			return;
		}
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Launching version: %ls from %ls", *ActiveVersionFolder, *ServerExe);

	// Every dispatch bumps the generation so any probe still in flight from a prior
	// LaunchServer sees a stale value on completion and bails.
	const uint64 ThisLaunchGeneration = ++LaunchGeneration;
	const FString SelectedVersionFolder = ActiveVersionFolder;
	const FDateTime BinaryMtime = IFileManager::Get().GetTimeStamp(*ServerExe);

	// The version file (UE::UnrealCanvas::ExternalNames::VersionFileName) names the server version, written with the binary by the
	// packaging step. Launch on it now: the exe probe loads the exe once more
	// (seconds when cold on a network share), and its result waits for the game thread,
	// which can mean the editor's first frame. The file is read here, next to the
	// timestamps, not taken from the discovered list: a restart reuses that list,
	// and the folder may have been repackaged since. A binary more than a minute
	// newer than the file was replaced after packaging (a local build), so it is
	// still probed, as is a version this plugin does not take.
	const FDateTime VersionFileMtime = IFileManager::Get().GetTimeStamp(*(Resolved->FolderPath / UE::UnrealCanvas::ExternalNames::VersionFileName));
	if (VersionFileMtime != FDateTime::MinValue() && BinaryMtime <= VersionFileMtime + FTimespan::FromMinutes(1))
	{
		const FServerVersion FileVersion = ParseSemver(VersionManager.ReadServerVersion(Resolved->FolderPath));
		if (IsServerVersionSupported(FileVersion))
		{
			FinishLaunchServer(ServerExe, FileVersion);
			return;
		}
	}

	// Cache hit: known version, no need to block on a subprocess — chain directly.
	if (const FCachedServerVersion* Cached = ServerVersionCache.Find(SelectedVersionFolder))
	{
		if (Cached->BinaryMtime == BinaryMtime)
		{
			FinishLaunchServer(ServerExe, Cached->Version);
			return;
		}
		// Binary replaced under us (e.g. local `npm run build:server`). Fall through to re-probe.
	}

	// Cache miss: probe on a threadpool worker, hop back to the game thread with the result.
	// The game-thread hop re-resolves the module via FModuleManager and checks generation
	// to handle shutdown / restart mid-probe.
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Probing %ls version for '%ls' (async)...", UE::UnrealCanvas::ExternalNames::ServerName, *SelectedVersionFolder);
	Async(EAsyncExecution::ThreadPool, [ServerExe]() -> FServerVersion
	{
		return ProbeServerVersion(ServerExe);
	})
	.Next([ServerExe, SelectedVersionFolder, BinaryMtime, ThisLaunchGeneration](FServerVersion Version)
	{
		// TaskGraph doesn't guarantee FIFO across independently-dispatched AsyncTasks, so
		// two rapid LaunchServer calls could have their continuations arrive in either order.
		// Correctness relies on the generation check below, not on delivery ordering.
		AsyncTask(ENamedThreads::GameThread,
			[ServerExe, SelectedVersionFolder, BinaryMtime, Version, ThisLaunchGeneration]()
		{
			FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
			if (!Module || Module->LaunchGeneration != ThisLaunchGeneration)
			{
				// Superseded by a newer LaunchServer, or the module is gone.
				return;
			}
			Module->HandleProbeComplete(ServerExe, SelectedVersionFolder, BinaryMtime, Version);
		});
	});
}

void FUnrealCanvasBridgeModule::HandleProbeComplete(const FString& ServerExe, const FString& VersionFolder, const FDateTime& BinaryMtime, const UE::UnrealCanvasBridge::Private::FServerVersion& Version)
{
	using namespace UE::UnrealCanvasBridge::Private;

	// Don't cache {0,0,0}: a transient failure (AV lock, SmartScreen prompt,
	// filesystem hiccup) would otherwise stick until mtime change or editor restart.
	if (Version.Major != 0 || Version.Minor != 0 || Version.Patch != 0)
	{
		ServerVersionCache.Add(VersionFolder, FCachedServerVersion{Version, BinaryMtime});
	}
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Probed %ls version for '%ls': %u.%u.%u",
		UE::UnrealCanvas::ExternalNames::ServerName, *VersionFolder, Version.Major, Version.Minor, Version.Patch);
	FinishLaunchServer(ServerExe, Version);
}

/**
 * The project's pip site-packages directory, or empty when there is not one.
 *
 * Mirrors FPipInstall::GetPipSitePackagesPath, which is private to
 * PythonScriptPlugin: "Lib/site-packages" on Windows,
 * "lib/python<major>.<minor>/site-packages" elsewhere. The POSIX form is found by
 * search rather than composed, because the interpreter version is not available to
 * this module and hardcoding it would silently stop matching at the next Python
 * bump -- silently because the caller omits --pythonpath when this comes back
 * empty, which is exactly how the Windows-only path here went unnoticed.
 */
static FString ResolvePipSitePackagesPath()
{
	const FString PipInstall = FPaths::ConvertRelativePathToFull(FPaths::Combine(
		FPaths::ProjectDir(), TEXT("Intermediate"), TEXT("PipInstall")));

#if PLATFORM_WINDOWS
	const FString Candidate = FPaths::Combine(PipInstall, TEXT("Lib"), TEXT("site-packages"));
	return FPaths::DirectoryExists(Candidate) ? Candidate : FString();
#else
	const FString LibDir = FPaths::Combine(PipInstall, TEXT("lib"));

	TArray<FString> PythonDirs;
	IFileManager::Get().FindFiles(PythonDirs, *(LibDir / TEXT("python*")), /*Files=*/false, /*Directories=*/true);

	for (const FString& PythonDir : PythonDirs)
	{
		const FString Candidate = FPaths::Combine(LibDir, PythonDir, TEXT("site-packages"));
		if (FPaths::DirectoryExists(Candidate))
		{
			return Candidate;
		}
	}
	return FString();
#endif
}

void FUnrealCanvasBridgeModule::FinishLaunchServer(const FString& ServerExe, const UE::UnrealCanvasBridge::Private::FServerVersion& Version)
{
	const bool bSupportsPipeCapture = Version.IsAtLeast(0, 2, 1);
	int32 ServerPort = 7777;

	// ── Server URL + stdout/stderr pipe configuration ───────────────────────────
	CloseServerPipe();
	bool bHavePipe = false;
	if (bSupportsPipeCapture)
	{
		const bool bStdoutOk = FPlatformProcess::CreatePipe(StdoutPipe.ReadHandle, StdoutPipe.WriteHandle);
		const bool bStderrOk = FPlatformProcess::CreatePipe(StderrPipe.ReadHandle, StderrPipe.WriteHandle);
		bHavePipe = bStdoutOk && bStderrOk;
		if (!bHavePipe)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to create stdout/stderr pipes; server output (including any structured events) will be discarded, and the server will launch on fixed port 7777 instead of an OS-assigned ephemeral port.");
			CloseServerPipe();
		}
	}

	if (bHavePipe)
	{
		ServerPort = 0; // sentinel ready event will report the OS-assigned port
	}
	else
	{
		UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();
		Settings->UnrealCanvasServerURL = TEXT("http://localhost:7777");

		if (!bSupportsPipeCapture)
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Selected server build reports version %u.%u.%u, which predates 0.2.1. Launching on fixed port 7777 without stdout/stderr capture (legacy path; server logs will not appear in LogUnrealCanvasServer).",
				Version.Major, Version.Minor, Version.Patch);
		}
	}

	TArray<FString> Args = {
		TEXT("--port"), FString::FromInt(ServerPort),
		TEXT("--parent-pid"), FString::Printf(TEXT("%u"), FPlatformProcess::GetCurrentProcessId()),
	};

	// Resolved through the installer's helper rather than composed here, so the
	// launcher and the install bootstrap can never spawn different interpreters.
	// Omitted rather than guessed when absent: the server then falls back to
	// "python3" on PATH, which beats a --python pointing at nothing.
	const FString PythonExe = UE::UnrealCanvasBridge::FUnrealCanvasInstaller::GetBundledPythonPath();
	if (!PythonExe.IsEmpty())
	{
		Args.Append({ TEXT("--python"), FPaths::ConvertRelativePathToFull(PythonExe) });
	}
	else
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning,
			"[UnrealCanvasBridge] No bundled Python found under Engine/Binaries/ThirdParty/Python3; "
			"launching without --python, so %ls will look for 'python3' on PATH.",
			UE::UnrealCanvas::ExternalNames::ServerName);
	}

	const FString PipSitePackages = ResolvePipSitePackagesPath();

	// Hand this editor's per-instance ports to the sidecar. Deliberately not
	// probe-version-gated like the flags below: the launch gate already accepted only the paired
	// version, and a binary that lied about its version would reject these and crash-loop visibly
	// rather than silently mis-target.
	if (MCPServerPort != 0)      { Args.Append({ TEXT("--mcp-port"), FString::Printf(TEXT("%u"), static_cast<uint32>(MCPServerPort)) }); }
	if (ViewportStreamPort != 0) { Args.Append({ TEXT("--viewport-port"), FString::Printf(TEXT("%u"), static_cast<uint32>(ViewportStreamPort)) }); }

	// This module restarts the server when it prints `restart-requested`
	// (HandleStructuredEvent), so the page may offer a restart. Gated on
	// Version.IsAtLeast(0, 23, 0), the first server with the flag: older builds
	// use clap's strict parser and exit(2) on unknown args, which would put the
	// launcher into a respawn loop.
	if (Version.IsAtLeast(0, 23, 0))
	{
		Args.Add(TEXT("--host-handles-restart"));
	}

	if (!PipSitePackages.IsEmpty())
	{
		Args.Append({ TEXT("--pythonpath"), PipSitePackages });
	}

	// Forward API keys from UE plugin settings via a temp file so the Unreal Canvas
	// frontend can use them without separate .env configuration.
	// Keys are written to a JSON file (not CLI args) to avoid leaking secrets
	// in log output or the OS process list.
	const FString AnthropicSection = TEXT("/Script/AnthropicService.AnthropicServiceSettings");
	FString AnthropicDirectKey;
	GConfig->GetString(*AnthropicSection, TEXT("APIKey"), AnthropicDirectKey, GEditorPerProjectIni);

	FString ScenarioKey;
	const FString ScenarioSection = TEXT("/Script/ScenarioService.ScenarioServiceSettings");
	GConfig->GetString(*ScenarioSection, TEXT("APIKey"), ScenarioKey, GEditorPerProjectIni);

	FString LumaKey;
	const FString LumaSection = TEXT("/Script/LumaService.LumaServiceSettings");
	GConfig->GetString(*LumaSection, TEXT("APIKey"), LumaKey, GEditorPerProjectIni);

	const bool bHasAnyKey =
		!AnthropicDirectKey.IsEmpty()
		|| !ScenarioKey.IsEmpty()
		|| !LumaKey.IsEmpty();

	const FString KeysFile = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectIntermediateDir(), UE::UnrealCanvas::ExternalNames::KeysFileName));
	if (bHasAnyKey)
	{
		FString Json;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
		Writer->WriteObjectStart();
		if (!AnthropicDirectKey.IsEmpty())
		{
			Writer->WriteValue(TEXT("anthropicApiKey"), AnthropicDirectKey);
		}
		if (!ScenarioKey.IsEmpty())
		{
			Writer->WriteValue(TEXT("scenarioApiKey"), ScenarioKey);
		}
		if (!LumaKey.IsEmpty())
		{
			Writer->WriteValue(TEXT("lumaApiKey"), LumaKey);
		}
		Writer->WriteObjectEnd();
		Writer->Close();

		FFileHelper::SaveStringToFile(Json, *KeysFile);
		Args.Append({ TEXT("--keys-file"), KeysFile });
	}

	// AI models root: forward the first valid path from AIModelsSearchPaths,
	// else the <AssetsRoot>/AIModels tree Stage 2 installs into, so
	// the server's /api/config/paths exposes hint subpaths (SAM2,
	// DepthAnything, etc.) rooted where the models actually are.
	//
	// Gated on Version.IsAtLeast(0, 3, 0) because the --ai-models-root flag
	// landed in server 0.3.0. Older builds (the current stable release
	// is 0.2.x) use clap's strict parser and exit(2) on unknown args, which
	// would put the launcher into a respawn loop. The legacy shared-folder default
	// is baked into those builds anyway, so they're functionally equivalent
	// when no override is set; users on an older pinned build can still set
	// the AI models env var (UE::UnrealCanvas::ExternalNames::AIModelsRootEnvVar) to override.
	const UE::UnrealCanvasBridge::FUnrealCanvasAIModelsRoot ResolvedAIModelsRoot = UE::UnrealCanvasBridge::ResolveAIModelsRoot(
		GetDefault<UUnrealCanvasBridgeSettings>()->GetFirstValidAIModelsPath(), UE::UnrealCanvasBridge::GetAssetsRoot());
	const FString& AIModelsRoot = ResolvedAIModelsRoot.Path;
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] AI models root: \"%ls\" (source: %ls)",
		*AIModelsRoot, UE::UnrealCanvasBridge::LexToString(ResolvedAIModelsRoot.Source));
	if (!AIModelsRoot.IsEmpty() && Version.IsAtLeast(0, 3, 0))
	{
		Args.Append({ TEXT("--ai-models-root"), AIModelsRoot });
	}
	else if (!AIModelsRoot.IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Skipping --ai-models-root \"%ls\": server version %u.%u.%u predates 0.3.0. Falling back to the server's built-in default. Set %ls in the environment to override on this build.",
			*AIModelsRoot, Version.Major, Version.Minor, Version.Patch, UE::UnrealCanvas::ExternalNames::AIModelsRootEnvVar);
	}

	// No --ffmpeg-path: this editor's media jobs (MediaJobStart) do the server's video work, and the plugin ships and
	// installs no ffmpeg.

	// Project config: resolve the active Unreal Canvas project target (per-user
	// override, then project-wide default from DefaultEditor.ini) and forward
	// it as --project-config so the server loads the project registry tier
	// and enforces its approval policy. No target resolved = developer mode.
	//
	// Gated on Version.IsAtLeast(0, 6, 0): the server was already 0.5.0
	// before the flag landed, so 0.5.0 cannot distinguish pre/post-feature
	// binaries; clap's strict parser exit(2)s on unknown args, which would
	// put the launcher into a respawn loop.
	const FString ProjectConfigPath =
		UnrealCanvasProjectScanner::ResolveProjectConfigPath(UnrealCanvasProjectScanner::ScanTargets());
	if (!ProjectConfigPath.IsEmpty() && Version.IsAtLeast(0, 6, 0))
	{
		Args.Append({ TEXT("--project-config"), ProjectConfigPath });
	}
	else if (!ProjectConfigPath.IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] Skipping --project-config \"%ls\": server version %u.%u.%u predates 0.6.0. Launching without project restrictions (developer mode).",
			*ProjectConfigPath, Version.Major, Version.Minor, Version.Patch);
	}

	// Extension catalog: the server trusts a catalog it is launched with, and from 0.21.0 installs
	// what that catalog marks to install by default as it starts.
	//
	// Gated on Version.IsAtLeast(0, 19, 0): older builds take --plugins-catalog as a folder only,
	// so a URL would show there as a broken catalog.
	const FString& ExtensionCatalog = GetDefault<UUnrealCanvasProjectSettings>()->ExtensionCatalog;
	if (!ExtensionCatalog.IsEmpty() && Version.IsAtLeast(0, 19, 0))
	{
		Args.Append({ TEXT("--plugins-catalog"), ExtensionCatalog });
	}
	else if (!ExtensionCatalog.IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] Skipping --plugins-catalog \"%ls\": server version %u.%u.%u predates 0.19.0, which reads a catalog URL.",
			*ExtensionCatalog, Version.Major, Version.Minor, Version.Patch);
	}

	// Paths and the catalog can hold anything a folder name or URL can, so each reaches the server
	// as one argument, as written, whatever this platform's CreateProc would make of it.
	uint32 ProcessId = 0;
	ServerProcess = UE::UnrealCanvasBridge::Private::CreateProcWithArguments(
		ServerExe, Args, &ProcessId, StdoutPipe.WriteHandle, StderrPipe.WriteHandle);

	if (ServerProcess.IsValid())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Launched %ls (PID %u): %ls %ls", UE::UnrealCanvas::ExternalNames::ServerName, ProcessId, *ServerExe,
			*UE::UnrealCanvasBridge::Private::JoinCommandLine(Args));
	}
	else
	{
		UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] Failed to launch %ls: %ls", UE::UnrealCanvas::ExternalNames::ServerName, *ServerExe);
		CloseServerPipe();
		SetServerState(EUnrealCanvasServerState::Failed, FText::Format(
			NSLOCTEXT("UnrealCanvasBridge", "LaunchFailedReason", "Failed to launch the Unreal Canvas server:\n{0}"),
			FText::FromString(ServerExe)));
	}
}

bool FUnrealCanvasBridgeModule::TickWatchdog(float /*DeltaTime*/)
{
	if (ServerProcess.IsValid() && !FPlatformProcess::IsProcRunning(ServerProcess))
	{
		// Drain any last bytes the server managed to write before exiting so
		// terminal errors (bind-failed, project-config-invalid, panics) make
		// it into the UE log instead of being lost with the pipe. This may
		// set bSuppressWatchdogRespawn via HandleStructuredEvent.
		TickPipeReader(0.0f);
		FPlatformProcess::CloseProc(ServerProcess);
		CloseServerPipe();

		if (bSuppressWatchdogRespawn)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] %ls exited (invalid project config) — auto-restart suspended until settings change or manual restart.",
				UE::UnrealCanvas::ExternalNames::ServerName);
			return true;
		}

		// Crash-loop guard: if the server keeps dying shortly after launch, stop
		// respawning and surface a Failed state instead of looping forever (which
		// would leave the panel spinning with no indication anything is wrong).
		constexpr int32 CrashLoopMaxRestarts = 3;
		constexpr double CrashLoopWindowSeconds = 30.0;
		const double Now = FPlatformTime::Seconds();
		RestartTimestamps.RemoveAll([Now](double T) { return Now - T > CrashLoopWindowSeconds; });
		RestartTimestamps.Add(Now);
		if (RestartTimestamps.Num() >= CrashLoopMaxRestarts)
		{
			bSuppressWatchdogRespawn = true;
			const FText Reason = FText::Format(
				NSLOCTEXT("UnrealCanvasBridge", "CrashLoopReason",
					"Unreal Canvas keeps crashing on startup ({0} times in {1}s).\n\nLast error:\n{2}\n\nSee the Output Log (LogUnrealCanvasServer) for details."),
				FText::AsNumber(RestartTimestamps.Num()),
				FText::AsNumber(static_cast<int32>(CrashLoopWindowSeconds)),
				LastStderrLine.IsEmpty()
					? NSLOCTEXT("UnrealCanvasBridge", "CrashLoopNoStderr", "(no error output captured)")
					: FText::FromString(LastStderrLine));
			UE_LOGF(LogUnrealCanvasBridge, Error,
				"[UnrealCanvasBridge] %ls crash-looping (%d deaths within %.0fs) — giving up until manual restart. Last stderr: %ls",
				UE::UnrealCanvas::ExternalNames::ServerName, RestartTimestamps.Num(), CrashLoopWindowSeconds, LastStderrLine.IsEmpty() ? TEXT("<none>") : *LastStderrLine);
			SetServerState(EUnrealCanvasServerState::Failed, Reason);
			return true;
		}

		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] %ls died — restarting...", UE::UnrealCanvas::ExternalNames::ServerName);
		LaunchServer();
	}
	return true; // keep ticking
}

void FUnrealCanvasBridgeModule::StopServer()
{
	if (ServerProcess.IsValid())
	{
		if (FPlatformProcess::IsProcRunning(ServerProcess))
		{
			FPlatformProcess::TerminateProc(ServerProcess, /*bKillTree=*/ true);
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Terminated %ls.", UE::UnrealCanvas::ExternalNames::ServerName);
		}
		FPlatformProcess::CloseProc(ServerProcess);
	}
	CloseServerPipe();
}

void FUnrealCanvasBridgeModule::RestartServer()
{
	// Settings changed or the user explicitly restarted — give the (possibly
	// fixed) project config another chance, and clear the crash-loop history so a
	// manual restart isn't immediately re-suppressed by stale death counts.
	bSuppressWatchdogRespawn = false;
	RestartTimestamps.Reset();
	LastStderrLine.Reset();
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Restarting %ls...", UE::UnrealCanvas::ExternalNames::ServerName);

	// Bumped here as well as in LaunchServer, which only bumps once it gets as far
	// as dispatching a launch. A relaunch that fails earlier (e.g. on a version
	// mismatch) would otherwise let a queued restart-requested restart again.
	++LaunchGeneration;
	StopServer();
	LaunchServer();

	// LaunchServer sets the state to Starting (or Failed on an early launch
	// error); the panel observes that to re-enter its waiting/error UI, so no
	// separate broadcast is needed here.
}

UE::UnrealCanvasBridge::EUnrealCanvasInstallAction FUnrealCanvasBridgeModule::EvaluateInstallAction(FText& OutReason) const
{
	using namespace UE::UnrealCanvasBridge;

	FString ActivePath;
	if (const FUnrealCanvasVersionInfo* Active = VersionManager.FindVersion(ActiveVersionFolder))
	{
		ActivePath = Active->FolderPath;
	}

	return DecideInstallAction(
		LoadReleaseManifest(),
		LoadInstallState(),
		VersionManager.GetVersions(),
		ActivePath,
		GetInstallRoot(),
		OutReason);
}

TOptional<UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo> FUnrealCanvasBridgeModule::FindPerforceUpdate() const
{
	using namespace UE::UnrealCanvasBridge;

	// Developer mode runs the dev server, not the installed build an update would replace.
	FText Reason;
	if (GetDefault<UUnrealCanvasBridgeSettings>()->bUseDeveloperMode
		|| EvaluateInstallAction(Reason) != EUnrealCanvasInstallAction::UpdateAvailable)
	{
		return {};
	}

	TOptional<FUnrealCanvasReleaseInfo> Manifest = LoadReleaseManifest();
	const FUnrealCanvasVersionInfo* Active = VersionManager.FindVersion(ActiveVersionFolder);
	if (!Manifest.IsSet() || !Active)
	{
		return {};
	}

	// The manifest syncs freely but the zips are often filtered out of a client view,
	// and an update that cannot install must not claim to be in the workspace.
	const FUnrealCanvasPlatformAsset* Asset = Manifest->FindPlatform(GetRunningPlatformKey());
	if (!Asset || !FPaths::FileExists(FUnrealCanvasInstaller::GetPackageZipPath(*Asset)))
	{
		return {};
	}

	// UpdateAvailable means the Perforce build is not installed, not that it is newer:
	// a plugin synced back to an older payload must not be offered as an update.
	const Private::FServerVersion Offered = Private::ParseSemver(Manifest->ServerVersion);
	const Private::FServerVersion Running = Private::ParseSemver(Active->UnrealCanvasServerVersion);
	if (Running.IsAtLeast(Offered.Major, Offered.Minor, Offered.Patch))
	{
		return {};
	}
	return Manifest;
}

UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams FUnrealCanvasBridgeModule::BuildAssetInvocationParams(
	const FString& VersionFolder) const
{
	using namespace UE::UnrealCanvasBridge;

	FUnrealCanvasAssetInvocationParams Params;
	Params.BuildsRoot = GetInstallRoot();
	Params.VersionFolder = VersionFolder;
	FString VersionFolderPath = FPaths::Combine(GetInstallRoot(), VersionFolder);

	if (const FUnrealCanvasVersionInfo* Info = VersionManager.FindVersion(VersionFolder))
	{
		// A build discovered on a share keeps its runner beside itself, so the folder
		// containing it is the root to name. A build installed moments ago is not in
		// the list yet (the rescan follows the install), and falls through to the
		// install root, which is where it just landed.
		Params.BuildsRoot = FPaths::GetPath(Info->FolderPath);
		Params.VersionFolder = Info->FolderName;
		VersionFolderPath = Info->FolderPath;
	}

	Params.ManifestPath = GetBuildManifestPath(VersionFolderPath);
	Params.LocalRoot = GetAssetsRoot();
	Params.PlatformKey = GetRunningPlatformKey();

	// Models are shared-scope, so this is the setting that decides whether they land
	// on the team share or in the per-user tree. Left empty when no configured AI
	// models path exists, which hands the runner its own <local-root>/AIModels
	// default rather than inventing a second one here.
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	Params.SharedRoot = Settings ? Settings->GetFirstValidAIModelsPath() : FString();

	return Params;
}

void FUnrealCanvasBridgeModule::HandleAssetInstallFinished(bool bSuccess, FText Reason)
{
	if (bSuccess)
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Unreal Canvas's optional components are installed.");
		return;
	}

	UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Optional-component install did not complete: %ls",
		*Reason.ToString());

	// A notification, not the panel's error card: every DescribeAssetExitCode wording
	// ends by saying Unreal Canvas is installed and will run without these, so blocking the
	// panel on it would overstate the problem.
	FNotificationInfo Info(Reason);
	Info.ExpireDuration = 10.0f;
	Info.bFireAndForget = true;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void FUnrealCanvasBridgeModule::HandleServerInstallFinished(bool bSuccess, FText Reason)
{
	const bool bWasAutomatic = bAutoInstallInFlight;
	bAutoInstallInFlight = false;
	const bool bWasLaunchUpdate = bLaunchUpdateInFlight;
	bLaunchUpdateInFlight = false;
	const FString PinTarget = MoveTemp(PinAfterInstallVersion);
	PinAfterInstallVersion.Reset();

	if (!bSuccess)
	{
		// A Perforce launch update held back the server, so start the build it would have
		// replaced. Not while LaunchServer is still in the call that rejected the install
		// synchronously: that launch goes on to start it. Deferred a tick so the panel
		// shows the failure before the restart's state change replaces it.
		if (bWasLaunchUpdate && GetServerState() == EUnrealCanvasServerState::Failed && !ActiveVersionFolder.IsEmpty())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] The launch update failed; starting %ls instead: %ls",
				*ActiveVersionFolder, *Reason.ToString());
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
			{
				FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
				if (Module && !Module->bShutDown && Module->GetServerState() == EUnrealCanvasServerState::Failed)
				{
					Module->RestartServer();
				}
				return false;
			}));
			SettleLaunchUpdateCheck();
			return;
		}

		constexpr int32 MaxAutoInstallLockRetries = 20;
		if (bWasAutomatic && Installer.DidLastInstallFailOnLock() && !AutoInstallRetryHandle.IsValid()
			&& AutoInstallLockRetries < MaxAutoInstallLockRetries)
		{
			++AutoInstallLockRetries;
			// Another editor is installing, most likely this same build: try again once
			// it has had time to finish, at which point discovery usually finds it.
			AttemptedAutoInstallVersions.Remove(Installer.GetLastInstallVersion());
			AutoInstallRetryHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
			{
				if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
				{
					Module->AutoInstallRetryHandle.Reset();
					Module->RefreshAndResolve();
					Module->SettleLaunchUpdateCheck();
				}
				return false;
			}), 30.0f);
		}
		// With nothing running, the server state is the only place a panel opened later
		// can learn why there is still no Unreal Canvas.
		LastRemoteInstallError = Reason;
		ReportNoInstalledBuild();
		SettleLaunchUpdateCheck();
		return;
	}
	LastRemoteInstallError = FText::GetEmpty();
	AutoInstallLockRetries = 0;

	// Only an installed build is replaced, as the update decision defines it; a pin on a
	// shared-folder build stays the user's. The installed folder is named for the version.
	const FString& ReplacedVersionFolder = Installer.GetLastProtectedVersionFolder();
	const FUnrealCanvasVersionInfo* Replaced = VersionManager.FindVersion(ReplacedVersionFolder);
	const bool bReplacedAnInstalledBuild =
		Replaced && UE::UnrealCanvasBridge::IsUnderRoot(Replaced->FolderPath, UE::UnrealCanvasBridge::GetInstallRoot());
	UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();
	// A build-server install says for itself what to pin (PinTarget); following the
	// replaced build would re-pin a user who pinned it during a minutes-long download.
	if (bReplacedAnInstalledBuild && !bWasAutomatic && PinTarget.IsEmpty()
		&& Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned
		&& Settings->SelectedVersionFolder == ReplacedVersionFolder)
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Pinned version %ls was updated; the pin moves to %ls.",
			*ReplacedVersionFolder, *Installer.GetLastInstallVersion());
		Settings->SelectedVersionFolder = Installer.GetLastInstallVersion();
		Settings->SaveConfig();
	}

	const bool bSelectionUnchanged = Settings->VersionSelectionMode == PinModeAtInstallStart
		&& Settings->SelectedVersionFolder.Equals(PinFolderAtInstallStart, ESearchCase::CaseSensitive);
	if (!PinTarget.IsEmpty() && PinTarget == Installer.GetLastInstallVersion() && !bSelectionUnchanged)
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Not pinning %ls: the version selection changed during the download.", *PinTarget);
	}
	else if (!PinTarget.IsEmpty() && PinTarget == Installer.GetLastInstallVersion())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Pinning the build just downloaded, %ls.", *PinTarget);
		Settings->VersionSelectionMode = EUnrealCanvasVersionSelectionMode::Pinned;
		Settings->SelectedVersionFolder = PinTarget;
		Settings->SaveConfig();
	}

	// An automatic update that landed while a build is serving waits for the user: a
	// restart now would drop whatever they are doing in Unreal Canvas. Set before the rescan
	// below, whose resolution honours it. Nothing serving (first install, a failed
	// server), a build the user picked, or one found at launch switches at once.
	if (bWasAutomatic && !bWasLaunchUpdate && PinTarget.IsEmpty() && !ActiveVersionFolder.IsEmpty()
		&& GetServerState() != EUnrealCanvasServerState::Failed)
	{
		SetPendingUpdate(Installer.GetLastInstallVersion());
	}

	// Re-scan so the installed folder enters the version list, then run on it. A
	// rescan that moved the active version has restarted the server already; one that
	// did not restarts only a failed server, such as after a first install, and never a
	// launch another refresh started meanwhile. The continuation looks the module up
	// again, since the scan can outlive it.
	RefreshAndResolve_Async([](bool bChanged)
	{
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
		if (!Module)
		{
			return;
		}
		if (!bChanged && Module->GetServerState() == EUnrealCanvasServerState::Failed)
		{
			Module->RestartServer();
		}
		// After the resolve, which is what starts any build-server update still to come
		// at launch, such as one that waited for a Perforce launch update to finish.
		Module->SettleLaunchUpdateCheck();
	});
}

bool FUnrealCanvasBridgeModule::RefreshAndResolve()
{
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	const TArray<FString> BuildsPaths = Settings->GetDiscoveryBuildsPaths();
	if (BuildsPaths.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] RefreshAndResolve: no valid builds path.");
		return false;
	}

	// Newer than any background scan still running: that one must not publish over this list.
	++VersionScanGeneration;
	VersionManager.DiscoverVersions(BuildsPaths, Settings->bShowPreviewBuilds);
	return ResolveActiveVersionAndRestart();
}

bool FUnrealCanvasBridgeModule::ResolveActiveVersionAndRestart()
{
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();

	// Every discovery path ends here, and a newly installed build must leave the
	// "(Download)" entries the moment it lists as installed.
	RebuildRemoteVersions();
	MaybeStartAutoInstall();

	const FUnrealCanvasVersionInfo* Resolved = VersionManager.ResolveActiveVersion(
		Settings->VersionSelectionMode, Settings->SelectedVersionFolder);

	if (!Resolved && Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning,
			"[UnrealCanvasBridge] RefreshAndResolve: pinned version '%ls' missing — falling back to Latest.",
			*Settings->SelectedVersionFolder);
		WarnIfPinOnlyOnLocalPaths();
		Resolved = VersionManager.ResolveActiveVersion(
			EUnrealCanvasVersionSelectionMode::Latest, FString());
	}

	if (!Resolved)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] RefreshAndResolve: no versions discovered.");
		return false;
	}

	if (Resolved->FolderName == ActiveVersionFolder)
	{
		return false;  // No change — no server restart needed.
	}

	if (!PendingUpdateVersion.IsEmpty() && Resolved->FolderName == PendingUpdateVersion
		&& GetServerState() != EUnrealCanvasServerState::Failed && VersionManager.FindVersion(ActiveVersionFolder))
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] %ls is installed and ready; staying on %ls until the update is applied.",
			*PendingUpdateVersion, *ActiveVersionFolder);
		return false;
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] RefreshAndResolve: active version %ls -> %ls",
		*ActiveVersionFolder, *Resolved->FolderName);
	ActiveVersionFolder = Resolved->FolderName;
	RestartServer();
	return true;
}

void FUnrealCanvasBridgeModule::RefreshAndResolve_Async(TFunction<void(bool)> Callback)
{
	// GetDiscoveryBuildsPaths touches the settings CDO, so snapshot the paths and the
	// preview opt-in here on the calling (game) thread; only the filesystem scan
	// is dispatched off.
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	const TArray<FString> BuildsPaths = Settings->GetDiscoveryBuildsPaths();
	const bool bIncludePreviewBuilds = Settings->bShowPreviewBuilds;
	if (BuildsPaths.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] RefreshAndResolve_Async: no valid builds path.");
		Callback(false);
		return;
	}

	// Neither half holds `this`: the scan can outlive the module (it runs at every
	// pinned startup and takes seconds on a network share), so the worker scans with a
	// manager of its own, and the continuation looks the module up again. Nothing
	// runs once ShutdownModule has; a scan that a newer one superseded publishes
	// nothing and reports no change, so its caller still hears back.
	const uint64 ScanGeneration = ++VersionScanGeneration;
	Async(EAsyncExecution::ThreadPool, [Callback, BuildsPaths, bIncludePreviewBuilds, ScanGeneration]()
	{
		// Only the slow shared-folder scan runs on the worker thread, into a local
		// array — the module's version list is never mutated off the game thread.
		TArray<FUnrealCanvasVersionInfo> Discovered;
		FUnrealCanvasVersionManager().DiscoverAndOutputVersions(BuildsPaths, bIncludePreviewBuilds, Discovered);

		AsyncTask(ENamedThreads::GameThread, [Callback, Discovered = MoveTemp(Discovered), ScanGeneration]() mutable
		{
			FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
			if (!Module || Module->bShutDown)
			{
				return;
			}
			if (Module->VersionScanGeneration != ScanGeneration)
			{
				Callback(false);
				return;
			}
			// Publish the scan results and resolve/restart back on the game thread,
			// where the version list, tickers, Slate, and the OnServerStateChanged
			// broadcast are all safe to touch.
			Module->VersionManager.SetVersions(MoveTemp(Discovered));
			const bool bChanged = Module->ResolveActiveVersionAndRestart();
			Callback(bChanged);
		});
	});
}

void FUnrealCanvasBridgeModule::RefreshRemoteCatalog(bool bUserInitiated)
{
	if (bUserInitiated)
	{
		AttemptedAutoInstallVersions.Reset();
		OfferedRemoteUpdateVersions.Reset();
		AutoInstallLockRetries = 0;
		LastRemoteInstallError = FText::GetEmpty();
	}
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	RemoteCatalog->Refresh(Settings->bUseDeveloperMode ? FString() : Settings->GetEffectiveStoreUrl());
}

void FUnrealCanvasBridgeModule::HandleBuildSourceChanged()
{
	// Rescan before the catalog refresh: loading the new URL's disk cache broadcasts
	// synchronously, and the download decision it triggers must see the new source's
	// installed builds, not the old one's.
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	++VersionScanGeneration;
	VersionManager.DiscoverVersions(Settings->GetDiscoveryBuildsPaths(), Settings->bShowPreviewBuilds);
	// The offer names a build on the server that was selected until now.
	DismissRemoteUpdateOffer();
	RefreshRemoteCatalog(/*bUserInitiated=*/true);
	if (!Installer.GetPendingRemoteZipUrl().IsEmpty()
		&& !Installer.GetPendingRemoteStoreUrl().Equals(Settings->GetEffectiveStoreUrl(), ESearchCase::CaseSensitive))
	{
		PinAfterInstallVersion.Reset();
		Installer.CancelRemoteInstall(NSLOCTEXT("UnrealCanvasBridge", "RemoteInstallCancelledBySource",
			"The download was cancelled because the build source or server changed."));
	}

	// Restarts only when the resolved build changed. Switching to a source with nothing
	// installed resolves nothing, so the build already running keeps serving until the
	// download that switch starts lands.
	ResolveActiveVersionAndRestart();
}

void FUnrealCanvasBridgeModule::HandleRemoteCatalogChanged()
{
	if (bShutDown)
	{
		return;
	}
	RebuildRemoteVersions();
	MaybeStartAutoInstall();
	ReportNoInstalledBuild();
	SettleLaunchUpdateCheck();
}

void FUnrealCanvasBridgeModule::ReportNoInstalledBuild()
{
	using namespace UE::UnrealCanvasBridge;

	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	if (!ActiveVersionFolder.IsEmpty() || !Settings->UsesRemoteBuilds() || Settings->bUseDeveloperMode)
	{
		return;
	}

	// A source that does not download on its own installs the server in this plugin's
	// Binaries/, whose progress and failures the launch path reports. Only a download
	// the user started is this function's to describe.
	const bool bDownloading = bRemoteManifestFetchInFlight || !Installer.GetPendingRemoteZipUrl().IsEmpty();
	if (!Settings->DownloadsBuildsAutomatically() && !bDownloading && (Installer.IsInstalling() || LastRemoteInstallError.IsEmpty()))
	{
		return;
	}

	if (Installer.IsInstalling() || bRemoteManifestFetchInFlight)
	{
		SetServerState(EUnrealCanvasServerState::Failed, NSLOCTEXT("UnrealCanvasBridge", "DownloadingBuild",
			"Downloading Unreal Canvas from the build server."));
		return;
	}

	const FUnrealCanvasRemoteCatalog::EStatus Status = RemoteCatalog->GetStatus();
	const bool bNotFetchedYet = Status == FUnrealCanvasRemoteCatalog::EStatus::Off && !Settings->GetEffectiveStoreUrl().IsEmpty()
		&& RemoteCatalog->GetStoreUrl().IsEmpty();
	if (LastRemoteInstallError.IsEmpty() && (Status == FUnrealCanvasRemoteCatalog::EStatus::Fetching || bNotFetchedYet))
	{
		SetServerState(EUnrealCanvasServerState::Failed, NSLOCTEXT("UnrealCanvasBridge", "CheckingBuildServer",
			"Checking the build server for Unreal Canvas builds."));
		return;
	}

	SetServerState(EUnrealCanvasServerState::Failed, FText::Format(
		NSLOCTEXT("UnrealCanvasBridge", "NoInstalledBuildReason",
			"No Unreal Canvas build is installed yet.\n\n{0}\n\n"
			"Check your network and press Retry, or set Build Source to Local paths in "
			"Editor Preferences > Plugins > Unreal Canvas Bridge."),
		LastRemoteInstallError.IsEmpty() ? RemoteCatalog->GetStatusText() : LastRemoteInstallError));
}

void FUnrealCanvasBridgeModule::RebuildRemoteVersions()
{
	using namespace UE::UnrealCanvasBridge;

	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	if (!Settings->UsesRemoteBuilds() || Settings->bUseDeveloperMode)
	{
		VersionManager.SetRemoteVersions({});
	}
	else
	{
		VersionManager.SetRemoteVersions(FUnrealCanvasVersionManager::BuildRemoteVersions(
			FilterRemoteBuilds(RemoteCatalog->GetBuilds(), GetRunningPlatformKey(), Settings->bShowPreviewBuilds),
			VersionManager.GetVersions()));
	}
	OnRemoteVersionsChangedDelegate.Broadcast();
}

TOptional<UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild> FUnrealCanvasBridgeModule::FindDesiredRemoteBuild() const
{
	using namespace UE::UnrealCanvasBridge;

	// The version list can lag the disk while a background rescan runs (after an
	// install, or a Refresh), so an install-root folder with a server binary counts as
	// installed whatever the list says. A folder discovery then rejects is not
	// re-downloaded either: the download would land in the same rejected folder.
	auto IsInstalled = [this](const FString& Version)
	{
		return VersionManager.FindVersion(Version) != nullptr
			|| FPaths::FileExists(GetServerExecutablePath(FPaths::Combine(GetInstallRoot(), Version)));
	};

	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	if (!Settings->UsesRemoteBuilds() || Settings->bUseDeveloperMode)
	{
		return {};
	}

	const TArray<FUnrealCanvasRemoteBuild> Listed =
		FilterRemoteBuilds(RemoteCatalog->GetBuilds(), GetRunningPlatformKey(), Settings->bShowPreviewBuilds);

	if (Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned && !Settings->SelectedVersionFolder.IsEmpty())
	{
		if (IsInstalled(Settings->SelectedVersionFolder))
		{
			return {};
		}
		if (const FUnrealCanvasRemoteBuild* Pinned = Listed.FindByPredicate(
			[Settings](const FUnrealCanvasRemoteBuild& Build) { return Build.Version == Settings->SelectedVersionFolder; }))
		{
			return *Pinned;
		}
		// A pin found nowhere falls back to Latest, as resolution does.
	}

	const FUnrealCanvasRemoteBuild* Newest = FindNewestOfferedBuild(Listed);
	if (!Newest || IsInstalled(Newest->Version))
	{
		return {};
	}

	// An installed build at least as new (say, a release installed by hand) already is
	// Latest; downloading an older one would only lose to it at resolution.
	// An installed release-branch build wins Latest over any newer non-release build
	// (GetLatestVersion), and server release and dev builds never come from a release
	// branch, so a download here would install a build Latest then never runs.
	if (const FUnrealCanvasVersionInfo* InstalledLatest = VersionManager.GetLatestVersion())
	{
		const FDateTime InstalledTime = InstalledLatest->CommitTime == FDateTime{} ? InstalledLatest->ModifiedTime : InstalledLatest->CommitTime;
		if (InstalledLatest->bIsReleaseBranch || InstalledTime >= Newest->CommitTime)
		{
			return {};
		}
	}
	return *Newest;
}

void FUnrealCanvasBridgeModule::MaybeStartAutoInstall()
{
	if (!GetDefault<UUnrealCanvasBridgeSettings>()->DownloadsBuildsAutomatically())
	{
		OfferRemoteUpdate();
		return;
	}

	// Only a live index: a disk cache from an earlier session can name a build the
	// server has since superseded or pruned, which would mean downloading twice.
	if (bShutDown || Installer.IsInstalling() || bRemoteManifestFetchInFlight
		|| RemoteCatalog->GetStatus() != UE::UnrealCanvasBridge::FUnrealCanvasRemoteCatalog::EStatus::Live)
	{
		return;
	}

	const TOptional<UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild> Desired = FindDesiredRemoteBuild();
	if (!Desired.IsSet())
	{
		return;
	}
	if (AttemptedAutoInstallVersions.Contains(Desired->Version))
	{
		UE_LOGF(LogUnrealCanvasBridge, Verbose,
			"[UnrealCanvasBridge] %ls was already downloaded or tried this session and is still not a usable installed build; not retrying until Refresh.",
			*Desired->Version);
		return;
	}
	AttemptedAutoInstallVersions.Add(Desired->Version);

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] %ls is on the build server and not installed; downloading it.",
		*Desired->Version);
	bLaunchUpdateInFlight = bLaunchUpdateCheckPending;
	StartRemoteInstall(Desired.GetValue(), /*bPinWhenInstalled=*/false, /*bAutomatic=*/true);
}

void FUnrealCanvasBridgeModule::OfferRemoteUpdate()
{
	// Only a live index, as for an automatic download: a disk cache can name a build the
	// server has since pruned. A pin is the user's choice of build, so it is left alone.
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	if (bShutDown || Settings->bShowVersionToolbar || Installer.IsInstalling() || bRemoteManifestFetchInFlight
		|| Settings->VersionSelectionMode != EUnrealCanvasVersionSelectionMode::Latest
		|| RemoteCatalog->GetStatus() != UE::UnrealCanvasBridge::FUnrealCanvasRemoteCatalog::EStatus::Live)
	{
		return;
	}

	const TOptional<FUnrealCanvasVersionInfo> Newer = FindNewerBuildThanActive();
	if (!Newer.IsSet() || !Newer->bIsRemote || OfferedRemoteUpdateVersions.Contains(Newer->FolderName))
	{
		return;
	}
	const FString Version = Newer->FolderName;
	OfferedRemoteUpdateVersions.Add(Version);
	DismissRemoteUpdateOffer();

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] %ls is on the build server and newer than %ls; offering it.",
		*Version, *ActiveVersionFolder);

	FNotificationInfo Info(FText::Format(NSLOCTEXT("UnrealCanvasBridge", "RemoteUpdateOfferToast",
		"Unreal Canvas {0} is available. It was published after this engine release and is downloaded only if you choose to. "
		"Unreal Canvas restarts on it when the download finishes; save your graph changes first."),
		FText::FromString(Version)));
	Info.bFireAndForget = false;
	Info.ExpireDuration = 0.0f;
	// The buttons below show only in the pending state; without it the toast has no
	// buttons and, never expiring, could not be closed at all.
	Info.DefaultState = SNotificationItem::CS_Pending;
	Info.ButtonDetails.Add(FNotificationButtonInfo(
		NSLOCTEXT("UnrealCanvasBridge", "RemoteUpdateOfferDownload", "Download and update"),
		NSLOCTEXT("UnrealCanvasBridge", "RemoteUpdateOfferDownloadTip", "Download this release and restart Unreal Canvas on it"),
		FSimpleDelegate::CreateLambda([Version]()
		{
			FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
			if (!Module)
			{
				return;
			}
			Module->DismissRemoteUpdateOffer();
			if (!Module->InstallRemoteVersion(Version, /*bPinWhenInstalled=*/false))
			{
				FNotificationInfo NotStarted(FText::Format(NSLOCTEXT("UnrealCanvasBridge", "RemoteUpdateOfferNotStarted",
					"The download of Unreal Canvas {0} could not start: another install is running, or the release is no longer listed."),
					FText::FromString(Version)));
				NotStarted.ExpireDuration = 5.0f;
				FSlateNotificationManager::Get().AddNotification(NotStarted);
			}
		})));
	Info.ButtonDetails.Add(FNotificationButtonInfo(
		NSLOCTEXT("UnrealCanvasBridge", "RemoteUpdateOfferDecline", "Not now"),
		NSLOCTEXT("UnrealCanvasBridge", "RemoteUpdateOfferDeclineTip", "Keep the current build; nothing is downloaded"),
		FSimpleDelegate::CreateLambda([]()
		{
			if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
			{
				Module->DismissRemoteUpdateOffer();
			}
		})));
	RemoteUpdateOfferToast = FSlateNotificationManager::Get().AddNotification(Info);
}

void FUnrealCanvasBridgeModule::DismissRemoteUpdateOffer()
{
	if (const TSharedPtr<SNotificationItem> Toast = RemoteUpdateOfferToast.Pin())
	{
		Toast->SetExpireDuration(0.0f);
		Toast->SetFadeOutDuration(0.5f);
		Toast->ExpireAndFadeout();
	}
	RemoteUpdateOfferToast.Reset();
}

bool FUnrealCanvasBridgeModule::MaybeStartPerforceLaunchUpdate()
{
	// A pin is the user's choice of build, and resolution would not move off it anyway.
	// A manifest fetch in flight would start a build-server install that this one blocks.
	if (!bLaunchUpdateCheckPending || bRemoteManifestFetchInFlight
		|| GetDefault<UUnrealCanvasBridgeSettings>()->VersionSelectionMode != EUnrealCanvasVersionSelectionMode::Latest
		|| !FindPerforceUpdate().IsSet())
	{
		return false;
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] The plugin carries a newer Unreal Canvas than %ls; updating before launch.",
		*ActiveVersionFolder);
	// Set before the install starts, which can report a rejection synchronously.
	bLaunchUpdateInFlight = true;
	if (!MaybeStartPerforceAutoInstall())
	{
		bLaunchUpdateInFlight = false;
		return false;
	}
	return true;
}

void FUnrealCanvasBridgeModule::SettleLaunchUpdateCheck()
{
	using namespace UE::UnrealCanvasBridge;

	if (!bLaunchUpdateCheckPending || !bLaunchCatalogRequested || bLaunchUpdateInFlight || AutoInstallRetryHandle.IsValid()
		|| RemoteCatalog->GetStatus() == FUnrealCanvasRemoteCatalog::EStatus::Fetching)
	{
		return;
	}
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Launch update check finished; later updates wait for a restart.");
	bLaunchUpdateCheckPending = false;
}

bool FUnrealCanvasBridgeModule::MaybeStartPerforceAutoInstall()
{
	using namespace UE::UnrealCanvasBridge;

	if (bShutDown || Installer.IsInstalling())
	{
		return false;
	}

	const TOptional<FUnrealCanvasReleaseInfo> Manifest = LoadReleaseManifest();
	if (!Manifest.IsSet() || AttemptedAutoInstallVersions.Contains(Manifest->Version))
	{
		return false;
	}
	AttemptedAutoInstallVersions.Add(Manifest->Version);

	// Extraction reads only this workspace and downloads nothing, so the first run installs without
	// waiting for the panel's Install button, which a host showing only the panel has no other way past.
	FUnrealCanvasInstallState State = LoadInstallState();
	State.RecordConsent(Manifest->Version, /*bModelsTier=*/false);
	SaveInstallState(State);

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] %ls is in this plugin's Binaries and not installed; installing it.",
		*Manifest->Version);

	// Set before BeginInstall, which can report a rejection synchronously.
	bAutoInstallInFlight = true;
	return Installer.BeginInstall(Manifest.GetValue(), ActiveVersionFolder);
}

bool FUnrealCanvasBridgeModule::InstallRemoteVersion(const FString& Version, bool bPinWhenInstalled)
{
	const FUnrealCanvasVersionInfo* Remote = VersionManager.FindRemoteVersion(Version);
	if (!Remote || !Remote->Remote.IsSet() || Installer.IsInstalling() || bRemoteManifestFetchInFlight)
	{
		return false;
	}
	StartRemoteInstall(Remote->Remote.GetValue(), bPinWhenInstalled, /*bAutomatic=*/false);
	return true;
}

void FUnrealCanvasBridgeModule::StartRemoteInstall(const UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild& Build, bool bPinWhenInstalled, bool bAutomatic)
{
	using namespace UE::UnrealCanvasBridge;

	bRemoteManifestFetchInFlight = true;
	const FString Version = Build.Version;
	const FString StoreUrl = RemoteCatalog->GetStoreUrl();

	// The continuation looks the module up again, since the fetch can outlive it.
	RemoteCatalog->FetchManifest(Build, FOnRemoteManifestFetched::CreateLambda(
		[Version, StoreUrl, bPinWhenInstalled, bAutomatic](const TOptional<FUnrealCanvasRemoteManifest>& Manifest, const FText& Error)
	{
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
		if (!Module || Module->bShutDown)
		{
			return;
		}
		Module->bRemoteManifestFetchInFlight = false;

		// The source, server or developer mode changed while the manifest was in flight:
		// this build is no longer one the user's settings ask for.
		const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
		if (Settings->bUseDeveloperMode
			|| !Settings->GetEffectiveStoreUrl().Equals(StoreUrl, ESearchCase::CaseSensitive))
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Dropping the install of %ls: the build server settings changed.", *Version);
			// Never attempted against the current settings, so it must not count as tried;
			// and any catalog change that arrived meanwhile skipped its own attempt
			// because this fetch was in flight, so make that attempt now.
			if (bAutomatic)
			{
				Module->AttemptedAutoInstallVersions.Remove(Version);
				Module->bLaunchUpdateInFlight = false;
			}
			Module->MaybeStartAutoInstall();
			Module->SettleLaunchUpdateCheck();
			return;
		}

		if (!Manifest.IsSet())
		{
			Module->HandleRemoteInstallNotStarted(Version, Error, bAutomatic);
			return;
		}

		if (Module->Installer.IsInstalling())
		{
			// BeginRemoteInstall would refuse silently; say so rather than leave the
			// flags below applied to whichever install is running.
			Module->HandleRemoteInstallNotStarted(Version, NSLOCTEXT("UnrealCanvasBridge", "RemoteInstallBusy",
				"Another install is running. Try again when it finishes."), bAutomatic);
			return;
		}

		// Set before BeginRemoteInstall, which can report a rejection synchronously.
		Module->bAutoInstallInFlight = bAutomatic;
		Module->PinAfterInstallVersion = bPinWhenInstalled ? Version : FString();
		Module->PinModeAtInstallStart = Settings->VersionSelectionMode;
		Module->PinFolderAtInstallStart = Settings->SelectedVersionFolder;
		if (!Module->Installer.BeginRemoteInstall(Manifest.GetValue(), Module->ActiveVersionFolder))
		{
			return;
		}
		if (Module->ActiveVersionFolder.IsEmpty())
		{
			// With no server running, Failed is the state the panel turns into the
			// installing card once it sees the installer busy.
			Module->ReportNoInstalledBuild();
		}

	}));
}

void FUnrealCanvasBridgeModule::SetPendingUpdate(const FString& Version)
{
	if (PendingUpdateVersion == Version)
	{
		return;
	}
	PendingUpdateVersion = Version;
	DismissPendingUpdateToast();
	OnPendingUpdateChangedDelegate.Broadcast();

	// With the toolbar visible its button carries the offer; a toast as well would only
	// interrupt twice.
	if (PendingUpdateVersion.IsEmpty() || GetDefault<UUnrealCanvasBridgeSettings>()->bShowVersionToolbar)
	{
		return;
	}

	FNotificationInfo Info(FText::Format(NSLOCTEXT("UnrealCanvasBridge", "PendingUpdateToast",
		"Unreal Canvas {0} is ready. Restarting Unreal Canvas switches to it; save your graph changes first."),
		FText::FromString(PendingUpdateVersion)));
	Info.bFireAndForget = false;
	Info.ExpireDuration = 0.0f;
	// The buttons below show only in the pending state; without it the toast has no
	// buttons and, never expiring, could not be closed at all.
	Info.DefaultState = SNotificationItem::CS_Pending;
	Info.ButtonDetails.Add(FNotificationButtonInfo(
		NSLOCTEXT("UnrealCanvasBridge", "PendingUpdateRestartNow", "Restart now"),
		NSLOCTEXT("UnrealCanvasBridge", "PendingUpdateRestartNowTip", "Restart Unreal Canvas on the new build"),
		FSimpleDelegate::CreateLambda([]()
		{
			if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
			{
				Module->ApplyPendingUpdate();
			}
		})));
	Info.ButtonDetails.Add(FNotificationButtonInfo(
		NSLOCTEXT("UnrealCanvasBridge", "PendingUpdateDismiss", "Dismiss"),
		NSLOCTEXT("UnrealCanvasBridge", "PendingUpdateDismissTip", "Keep the current build; the update applies the next time the editor starts"),
		FSimpleDelegate::CreateLambda([]()
		{
			if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
			{
				Module->DismissPendingUpdateToast();
			}
		})));
	PendingUpdateToast = FSlateNotificationManager::Get().AddNotification(Info);
}

void FUnrealCanvasBridgeModule::DismissPendingUpdateToast()
{
	if (const TSharedPtr<SNotificationItem> Toast = PendingUpdateToast.Pin())
	{
		Toast->SetExpireDuration(0.0f);
		Toast->SetFadeOutDuration(0.5f);
		Toast->ExpireAndFadeout();
	}
	PendingUpdateToast.Reset();
}

void FUnrealCanvasBridgeModule::ApplyPendingUpdate()
{
	if (PendingUpdateVersion.IsEmpty())
	{
		return;
	}
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Applying the update to %ls.", *PendingUpdateVersion);
	// LaunchServer resolves Latest to the pending build and clears it once running there.
	DismissPendingUpdateToast();
	PendingUpdateVersion.Reset();
	OnPendingUpdateChangedDelegate.Broadcast();
	RestartServer();
}

TOptional<FUnrealCanvasVersionInfo> FUnrealCanvasBridgeModule::FindNewerBuildThanActive() const
{
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	const FUnrealCanvasVersionInfo* Active = VersionManager.FindVersion(ActiveVersionFolder);
	if (!Settings->UsesRemoteBuilds() || Settings->bUseDeveloperMode || !Active)
	{
		return {};
	}

	auto SortTime = [](const FUnrealCanvasVersionInfo& Info)
	{
		return Info.CommitTime == FDateTime{} ? Info.ModifiedTime : Info.CommitTime;
	};

	const FUnrealCanvasVersionInfo* Newest = nullptr;
	for (const FUnrealCanvasVersionInfo& Installed : VersionManager.GetVersions())
	{
		if (!Installed.bIsPreview && (!Newest || SortTime(Installed) > SortTime(*Newest)))
		{
			Newest = &Installed;
		}
	}
	for (const FUnrealCanvasVersionInfo& Remote : VersionManager.GetRemoteVersions())
	{
		if (Remote.Remote.IsSet() && Remote.Remote->IsOfferedAutomatically()
			&& (!Newest || SortTime(Remote) > SortTime(*Newest)))
		{
			Newest = &Remote;
		}
	}

	if (!Newest || Newest->FolderName == ActiveVersionFolder || SortTime(*Newest) <= SortTime(*Active))
	{
		return {};
	}
	return *Newest;
}

void FUnrealCanvasBridgeModule::SwitchToNewerBuild()
{
	const TOptional<FUnrealCanvasVersionInfo> Newer = FindNewerBuildThanActive();
	if (!Newer.IsSet())
	{
		return;
	}
	if (!PendingUpdateVersion.IsEmpty() && Newer->FolderName == PendingUpdateVersion)
	{
		ApplyPendingUpdate();
		return;
	}

	UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();
	const bool bPinned = Settings->VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned;
	if (Newer->bIsRemote)
	{
		// A user-started install switches when it lands (it is never held), pinning it
		// when the user was pinned and leaving Latest to pick it up otherwise.
		InstallRemoteVersion(Newer->FolderName, /*bPinWhenInstalled=*/bPinned);
		return;
	}

	if (bPinned)
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Moving the pin from %ls to the newer %ls.",
			*Settings->SelectedVersionFolder, *Newer->FolderName);
		Settings->SelectedVersionFolder = Newer->FolderName;
		Settings->SaveConfig();
	}
	RefreshAndResolve();
}

void FUnrealCanvasBridgeModule::WarnIfPinOnlyOnLocalPaths()
{
	const UUnrealCanvasBridgeSettings* Settings = GetDefault<UUnrealCanvasBridgeSettings>();
	if (bWarnedPinOnLocalPath || !Settings->UsesRemoteBuilds() || Settings->SelectedVersionFolder.IsEmpty())
	{
		return;
	}

	const FString Pin = Settings->SelectedVersionFolder;
	FString Holder;
	for (const FString& BuildsPath : Settings->GetValidBuildsPaths())
	{
		if (FPaths::FileExists(UE::UnrealCanvasBridge::GetServerExecutablePath(FPaths::Combine(BuildsPath, Pin))))
		{
			Holder = BuildsPath;
			break;
		}
	}
	if (Holder.IsEmpty())
	{
		return;
	}

	bWarnedPinOnLocalPath = true;
	UE_LOGF(LogUnrealCanvasBridge, Warning,
		"[UnrealCanvasBridge] Pinned build %ls is in %ls, which Build Source = Artifactory does not scan.", *Pin, *Holder);
	FNotificationInfo Info(FText::Format(NSLOCTEXT("UnrealCanvasBridge", "PinOnLocalPath",
		"Your pinned Unreal Canvas build {0} is in {1}. Builds now come from Artifactory, so Unreal Canvas runs the newest one instead. "
		"To keep using {0}, set Build Source to Local paths in Editor Preferences > Plugins > Unreal Canvas Bridge."),
		FText::FromString(Pin), FText::FromString(Holder)));
	Info.ExpireDuration = 15.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void FUnrealCanvasBridgeModule::HandleRemoteInstallNotStarted(const FString& Version, const FText& Reason, bool bAutomatic)
{
	UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Could not install %ls from the build server: %ls",
		*Version, *Reason.ToString());
	LastRemoteInstallError = Reason;
	if (bAutomatic)
	{
		bLaunchUpdateInFlight = false;
	}
	SettleLaunchUpdateCheck();

	if (ActiveVersionFolder.IsEmpty())
	{
		// The attempt is recorded, so this moves on to the next candidate, if any,
		// instead of retrying the one that just failed.
		MaybeStartAutoInstall();
		ReportNoInstalledBuild();
		return;
	}

	FNotificationInfo Info(FText::Format(
		NSLOCTEXT("UnrealCanvasBridge", "RemoteInstallNotStarted", "Unreal Canvas {0} could not be downloaded: {1}"),
		FText::FromString(Version), Reason));
	Info.ExpireDuration = 8.0f;
	Info.bUseSuccessFailIcons = true;
	if (const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
	{
		Item->SetCompletionState(SNotificationItem::CS_Fail);
	}
}

// ── Child stdout+stderr pipes ────────────────────────────────────────────────

void FUnrealCanvasBridgeModule::FServerPipe::Close()
{
	if (ReadHandle != nullptr || WriteHandle != nullptr)
	{
		FPlatformProcess::ClosePipe(ReadHandle, WriteHandle);
		ReadHandle = nullptr;
		WriteHandle = nullptr;
	}
	Buffer.Reset();
}

void FUnrealCanvasBridgeModule::CloseServerPipe()
{
	StdoutPipe.Close();
	StderrPipe.Close();
}

bool FUnrealCanvasBridgeModule::TickPipeReader(float /*DeltaTime*/)
{
	// Pump the Perforce install bootstrap and the Stage-2 asset runner on the same
	// cadence as the server pipe reader; all three poll a child process's stdout.
	Installer.Tick();
	AssetInstaller.Tick();

	static const FString StdoutPrefix = FString::Printf(TEXT("[%s]"), UE::UnrealCanvas::ExternalNames::ServerName);
	static const FString StderrPrefix = FString::Printf(TEXT("[%s stderr]"), UE::UnrealCanvas::ExternalNames::ServerName);
	TickOnePipe(StdoutPipe, ELogVerbosity::Log,     *StdoutPrefix, /*bScanSentinel=*/true,  /*bCaptureAsLastError=*/false);
	TickOnePipe(StderrPipe, ELogVerbosity::Warning, *StderrPrefix, /*bScanSentinel=*/false, /*bCaptureAsLastError=*/true);
	return true;
}

void FUnrealCanvasBridgeModule::TickOnePipe(FServerPipe& Pipe, ELogVerbosity::Type Verbosity, const TCHAR* Prefix, bool bScanSentinel, bool bCaptureAsLastError)
{
	if (Pipe.ReadHandle == nullptr)
	{
		return;
	}

	const FString Chunk = FPlatformProcess::ReadPipe(Pipe.ReadHandle);
	if (!Chunk.IsEmpty())
	{
		Pipe.Buffer.Append(Chunk);
	}

	// Bound memory under pathological output (runaway log, giant no-newline blob).
	constexpr int32 MaxBufferBytes = 1 << 20; // 1 MiB
	if (Pipe.Buffer.Len() > MaxBufferBytes)
	{
		UE_LOGF(LogUnrealCanvasServer, Warning, "%ls <buffer exceeded %d bytes; discarding>", Prefix, MaxBufferBytes);
		Pipe.Buffer.Reset();
	}

	// Single-pass drain with a running LineStart index: avoids the O(N²) cost
	// of Left()+RightChop() reallocating the buffer per line on bursty output.
	static const FString Sentinel = UE::UnrealCanvas::ExternalNames::ServerEventSentinel;
	const int32 BufferLen = Pipe.Buffer.Len();
	int32 LineStart = 0;
	while (LineStart < BufferLen)
	{
		const int32 NewlineIdx = Pipe.Buffer.Find(
			TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, LineStart);
		if (NewlineIdx == INDEX_NONE)
		{
			break;
		}

		FString Line = Pipe.Buffer.Mid(LineStart, NewlineIdx - LineStart);
		Line.RemoveFromEnd(TEXT("\r"));
		LineStart = NewlineIdx + 1;

		if (bScanSentinel && Line.StartsWith(Sentinel))
		{
			HandleStructuredEvent(Line.RightChop(Sentinel.Len()));
		}
		else if (!Line.IsEmpty())
		{
			if (bCaptureAsLastError)
			{
				LastStderrLine = Line;
			}
			// UE_LOGF verbosity is compile-time; FMsg::Logf takes a runtime-selected level.
			if (!LogUnrealCanvasServer.IsSuppressed(Verbosity))
			{
				FMsg::Logf(__FILE__, __LINE__, LogUnrealCanvasServer.GetCategoryName(), Verbosity, TEXT("%s %s"), Prefix, *Line);
			}
		}
	}

	if (LineStart > 0)
	{
		Pipe.Buffer.RightChopInline(LineStart, EAllowShrinking::No);
	}
}

/** One namespaced toolset the server publishes, and the endpoint serving it.
 *
 *  The registry qualifies every tool as "<ToolsetName>.<tool>" and splits on the
 *  LAST dot to route calls (MCPClientToolset.cpp:1334), so a Name must never
 *  contain a dot.
 *
 *  We register the BARE `/mcp` mount: Unreal Canvas's whole un-partitioned surface, so
 *  the assistant calls Unreal Canvas's tools directly instead of discovering them
 *  through a dispatch layer.
 *
 *  FMCPClientToolset::Create issues ONE tools/list and caches it, and we register
 *  from LateStartup, before the CEF pane hosting the Unreal Canvas frontend exists.
 *  Every real Unreal Canvas tool lives in that frontend, so the first snapshot is
 *  of an absent surface. The registration is re-runnable — RefreshUnrealCanvasToolset()
 *  re-runs the handshake and swaps the result in mid-session, with no rebuild and no
 *  editor restart — so ScheduleToolsetRefresh RE-SNAPSHOTS until the tools are present
 *  (it retries on the tool count).
 *
 *  COST: the union is ~21k tokens of tool schema. Whether that is paid on every turn
 *  is not this plugin's call — the assistant service binds a non-preloaded
 *  toolset's schemas deferred and withholds them from the model until it reaches
 *  for one. The trade is against a dispatch layer, where every turn pays
 *  list_tools and describe_tool round trips before it can call anything.
 *
 *  The server also serves the partitioned mounts (/mcp/core, /mcp/author,
 *  /mcp/help), kept for external clients (MCP Inspector, Cursor, Claude Code)
 *  whose configs point at them. Those stay unregistered here: a partition costs
 *  the same per-session snapshot as the union while exposing less of Unreal Canvas.
 *
 *  `UrlSuffix` must match the Rust route in main.rs. `/mcp`'s tool names come from
 *  the frontend registry, so this mount IS coupled to the TypeScript side.
 *
 *  EMPTY IS NORMAL HERE, and that is the trap. An
 *  unrecognised or not-yet-populated surface is answered with an empty tool list
 *  rather than a 404, so Create() SUCCEEDS and would register a Unreal Canvas toolset
 *  holding zero tools — which fails silently and looks healthy in the picker.
 *  With `/mcp` that
 *  is not an error state but the ordinary pre-attach one, so it is handled
 *  rather than prevented: RegisterMCPClientToolset refuses to swap in a toolset
 *  with no real tools, and ScheduleToolsetRefresh keeps re-snapshotting until
 *  one arrives. Note the count must ignore the synthetic "<Name>.reconnect"
 *  entry FMCPClientToolset appends to every MCP toolset — see CountRealTools.
 */
namespace
{

struct FUnrealCanvasToolsetSpec
{
	const TCHAR* Name;
	const TCHAR* UrlSuffix;
	const TCHAR* Description;
};

const FUnrealCanvasToolsetSpec UNREALCANVAS_TOOLSETS[] = {
	{
		TEXT("UnrealCanvasBridge"),
		TEXT("/mcp"),
		TEXT("Unreal Canvas AI asset generation on a node-graph canvas: run saved workflows, read and "
		     "author canvases, inspect results, consult its knowledge base. The tools here are "
		     "Unreal Canvas's actual capabilities — call them directly (managed by UnrealCanvasBridge)"),
	},
};

/** Tools in a toolset's schema that the assistant can actually call.
 *
 *  Excludes the synthetic "<Name>.reconnect" that FMCPClientToolset appends to EVERY MCP
 *  toolset (MCPClientToolset.cpp, BuildSchemaFromMCPTools). That entry is why a plain
 *  "is the tools array non-empty" test cannot be used here: a `/mcp` handshake taken
 *  before the frontend has attached returns zero server tools, and the schema built from
 *  it still carries reconnect — so the naive test passes on exactly the surface we exist
 *  to reject.
 *
 *  Reads GetJsonSchemaInternal(), NOT GetJsonSchema(). The latter returns an empty schema
 *  for a toolset an operator has disabled, or one whose tools are all filtered out
 *  (Toolset.cpp), which would be indistinguishable from "the frontend has not attached
 *  yet" and would make the refresh loop below spin forever against a deliberate setting.
 *  The internal accessor is the raw cached tools/list, which is the question actually
 *  being asked: did the server give us a surface?
 *
 *  Partner-VP-5.8 has to parse the schema out of a string here; on this stream
 *  GetJsonSchemaInternal() returns FToolsetJsonSchema, which lists tool names itself. Keep
 *  the two in step behaviourally, not textually — they cannot share the same body.
 */
int32 CountRealTools(const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Toolset)
{
	if (!Toolset.IsValid())
	{
		return 0;
	}

	const FString ReconnectName = Toolset->GetToolsetName() + TEXT(".reconnect");
	int32 Count = 0;
	for (const FString& ToolName : Toolset->GetJsonSchemaInternal().ListToolNames())
	{
		if (ToolName != ReconnectName)
		{
			++Count;
		}
	}
	return Count;
}

} // namespace

void FUnrealCanvasBridgeModule::UnregisterMCPClientToolsets()
{
	if (UnrealCanvasToolsets.IsEmpty())
	{
		return;
	}
	auto RegistryResult = UToolsetRegistrySubsystem::Get();
	if (RegistryResult.HasValue())
	{
		for (const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Toolset : UnrealCanvasToolsets)
		{
			if (Toolset.IsValid())
			{
				RegistryResult.GetValue()->ToolsetRegistry.UnregisterToolset(Toolset);
			}
		}
	}
	UnrealCanvasToolsets.Reset();
}

void FUnrealCanvasBridgeModule::RegisterMCPClientToolset(const FString& UnrealCanvasServerOrigin)
{
	// New API (UE5.5+): UMCPClientToolsetSubsystem no longer exposes
	// Register/Unregister; we build an FMCPClientToolset directly and add it to
	// UToolsetRegistrySubsystem's FToolsetRegistry. The previous API's
	// Config.RetryIntervalSeconds is gone — Create() runs the handshake once
	// and resolves the future on the result; we let the server's natural
	// startup ordering (sentinel-driven re-register on each `ready`) handle
	// the "server not up yet" case instead.

	// Remembered so RefreshUnrealCanvasToolset can re-snapshot without waiting for a `ready` sentinel.
	LastMcpOrigin = UnrealCanvasServerOrigin;

	// Snapshot the generation so a Shutdown or newer LaunchServer supersedes this register mid-resolve.
	const uint64 ThisLaunchGeneration = LaunchGeneration;

	// One Create() per toolset; they resolve in any order, so each swaps only its own entry. The
	// table holds a single mount today (the bare `/mcp` union) and the loop is kept so adding
	// one back is a table edit rather than a rewrite.
	for (const FUnrealCanvasToolsetSpec& Spec : UNREALCANVAS_TOOLSETS)
	{
		UE::ToolsetRegistry::FMCPClientToolset::FConfig MCPConfig;
		MCPConfig.Name        = Spec.Name;
		MCPConfig.Description = Spec.Description;
		// The server serves each mount at its own path; the bare origin returns
		// 404, and plain /mcp is the whole un-partitioned surface that external
		// clients (MCP Inspector, Claude Code, Cursor) use.
		MCPConfig.ServerUrl   = UnrealCanvasServerOrigin + Spec.UrlSuffix;
		MCPConfig.Transport   = UE::ToolsetRegistry::FMCPClientToolset::FConfig::ETransport::StreamableHTTP;
		MCPConfig.bOAuth      = false;

		const FString ToolsetName = Spec.Name;
		const FString ToolsetUrl  = MCPConfig.ServerUrl;
		UE::ToolsetRegistry::FMCPClientToolset::Create(MCPConfig)
			.Next([ThisLaunchGeneration, ToolsetName, ToolsetUrl](TValueOrError<TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>, FString> Result)
			{
				// Continuation runs on whatever thread the HTTP completion uses —
				// hop to the game thread before touching the registry / module
				// state. Don't capture `this`: by the time this fires the module
				// may have been shut down (Shutdown bumps LaunchGeneration so a
				// stale value here means we should bail).
				if (Result.HasError())
				{
					// A kept toolset holds its original origin, so it breaks once the server's port moves.
					UE_LOGF(LogUnrealCanvasBridge, Warning,
						"[UnrealCanvasBridge] Failed to create MCP toolset client '%ls': %ls - any previously "
						"registered instance is kept and is now stale; its calls will fail if the server's "
						"port changed. If there was none, Unreal Canvas's tools are absent from the editor. Run "
						"`UnrealCanvas.RefreshToolset` once the server is back.",
						*ToolsetName, *Result.GetError());
					return;
				}
				TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset> Toolset = Result.GetValue();
				AsyncTask(ENamedThreads::GameThread, [Toolset, ThisLaunchGeneration, ToolsetName, ToolsetUrl]()
				{
					FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
					if (!Module || Module->LaunchGeneration != ThisLaunchGeneration)
					{
						// Shut down, or superseded by a newer LaunchServer: drop this toolset.
						return;
					}
					auto RegistryResult = UToolsetRegistrySubsystem::Get();
					if (RegistryResult.HasError())
					{
						UE_LOGF(LogUnrealCanvasBridge, Warning,
							"[UnrealCanvasBridge] ToolsetRegistry unavailable: %ls", *RegistryResult.GetError());
						return;
					}
					// "No error" does not mean "have a toolset"; a null here would drop the working one.
					if (!Toolset.IsValid())
					{
						UE_LOGF(LogUnrealCanvasBridge, Warning,
							"[UnrealCanvasBridge] MCP toolset '%ls' reported success but produced no toolset - "
							"keeping the previously registered one.", *ToolsetName);
						return;
					}
					// Nor does "have a toolset" mean "have tools". On the `/mcp` mount an empty
					// tools/list is the ordinary answer until the Unreal Canvas frontend has attached, and
					// it arrives as a SUCCESS - so without this the editor registers a Unreal Canvas
					// toolset whose only entry is the synthetic reconnect, which looks healthy in
					// the picker and is strictly worse than whatever it replaced. Refuse the swap
					// and let ScheduleToolsetRefresh come back for it.
					if (CountRealTools(Toolset) == 0)
					{
						UE_LOGF(LogUnrealCanvasBridge, Log,
							"[UnrealCanvasBridge] MCP toolset '%ls' at %ls returned no tools - the Unreal Canvas "
							"frontend has probably not attached yet. Keeping any previously registered "
							"instance; a refresh will retry.", *ToolsetName, *ToolsetUrl);
						return;
					}
					// Swap this toolset only: drop any prior toolset of the same name, then add the new.
					for (int32 Index = Module->UnrealCanvasToolsets.Num() - 1; Index >= 0; --Index)
					{
						const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Existing = Module->UnrealCanvasToolsets[Index];
						if (Existing.IsValid() && Existing->GetToolsetName() == ToolsetName)
						{
							RegistryResult.GetValue()->ToolsetRegistry.UnregisterToolset(Existing);
							Module->UnrealCanvasToolsets.RemoveAt(Index);
						}
					}
					Module->UnrealCanvasToolsets.Add(Toolset);
					RegistryResult.GetValue()->ToolsetRegistry.RegisterToolset(Toolset);
					// Log the endpoint, not GetToolsetName() (which is the name again). The count is
					// the one number that says which surface actually landed (a full
					// Unreal Canvas is ~64), so it is worth having in the log when a turn later
					// reads as if the assistant could not see a tool.
						UE_LOGF(LogUnrealCanvasBridge, Log,
							"[UnrealCanvasBridge] Registered MCP toolset '%ls' at %ls (%d tools)",
							*ToolsetName, *ToolsetUrl, CountRealTools(Toolset));
				});
			});
	}
}

bool FUnrealCanvasBridgeModule::RefreshUnrealCanvasToolset()
{
	if (LastMcpOrigin.IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning,
			"[UnrealCanvasBridge] RefreshToolset: no %ls origin recorded yet - has the server become ready?",
			UE::UnrealCanvas::ExternalNames::ServerName);
		return false;
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] RefreshToolset: re-snapshotting tools from %ls", *LastMcpOrigin);
	// Re-runs each handshake and swaps the ones that succeed; failures keep their current toolset.
	RegisterMCPClientToolset(LastMcpOrigin);
	return true;
}


void FUnrealCanvasBridgeModule::ScheduleToolsetRefresh()
{
	if (ToolsetRefreshHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ToolsetRefreshHandle);
		ToolsetRefreshHandle.Reset();
	}
	// Polls for the frontend, because there is no frontend-attach signal to wait on:
	// the server emits no structured event for it, and FMCPClientToolset does not honour
	// notifications/tools/list_changed. Only caller is the tab spawner, so this runs when the
	// Unreal Canvas panel is on its way up — it cannot spin in a session where the panel is never
	// opened.
	//
	// The stop condition is the TOOL COUNT, not RefreshUnrealCanvasToolset()'s return. That return
	// means "dispatched", not "fresh" (see its declaration), and it is true as soon as an
	// origin has been recorded — so using it would stop the loop on the first attempt, before
	// the async registration it kicked off had resolved, which on the `/mcp` mount means
	// settling for whatever the pre-attach handshake happened to return.
	//
	// The window has to cover CEF page load plus the frontend's hello, not just a slow server
	// boot.
	ToolsetRefreshHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([Attempts = 0](float) mutable -> bool
		{
			// Don't capture `this`: the module can go away before this fires.
			FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge"));
			if (!Module)
			{
				return false;
			}

			// Checked before dispatching, so this reads the PREVIOUS attempt's result:
			// registration resolves asynchronously, off the back of an HTTP round trip.
			int32 RealTools = 0;
			for (const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Registered : Module->UnrealCanvasToolsets)
			{
				RealTools = FMath::Max(RealTools, CountRealTools(Registered));
			}
			if (RealTools > 0)
			{
				UE_LOGF(LogUnrealCanvasBridge, Log,
					"[UnrealCanvasBridge] RefreshToolset: %d tool(s) registered - done polling.", RealTools);
				Module->ToolsetRefreshHandle.Reset();
				return false;
			}

			// 15 x 4s = a minute of grace after the tab is spawned.
			constexpr int32 MaxAttempts = 15;
			// V547 fires here because PVS re-reads `Attempts` from its capture initializer on
			// every invocation, so it concludes the test is always 0 + 1 >= 15. The ticker owns
			// this lambda for the life of the poll — FTSTicker keeps one FElementPtr and re-fires
			// it, and UE stores delegate functors as `mutable` — so the mutable init-capture
			// persists across ticks and the count does reach MaxAttempts.
			if (++Attempts >= MaxAttempts) //-V547
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasBridge] RefreshToolset: gave up after %d attempts with no Unreal Canvas tools "
					"registered - the frontend never reported a tool surface. Unreal Canvas's tools are "
					"absent from the editor; run `UnrealCanvas.RefreshToolset` once the panel is up.",
					MaxAttempts);
				Module->ToolsetRefreshHandle.Reset();
				return false;
			}

			// Ignores the return: false only means no origin is recorded yet (server still
			// booting), which is a reason to keep waiting, not to stop. The `ready` sentinel
			// registers on its own; this loop exists for the case where that registration
			// lands before the frontend does.
			Module->RefreshUnrealCanvasToolset();
			return true;
		}), 4.0f);
}

// Re-snapshot after a WebUI rebuild: FMCPClientToolset snapshots once and ignores list_changed.
// Also the recovery when the poll in ScheduleToolsetRefresh gave up before the frontend
// published a tool surface — that warning names this command.
static FAutoConsoleCommand GUnrealCanvasRefreshToolsetCmd(
	TEXT("UnrealCanvas.RefreshToolset"),
	TEXT("Re-fetch the Unreal Canvas MCP tool lists from the server (use after rebuilding the WebUI)."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
		{
			Module->RefreshUnrealCanvasToolset();
		}
		else
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] RefreshToolset: module not loaded.");
		}
	}));

void FUnrealCanvasBridgeModule::HandleStructuredEvent(const FString& JsonStr)
{
	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Malformed sentinel JSON: %ls", *JsonStr);
		return;
	}

	FString Event;
	if (!Obj->TryGetStringField(TEXT("event"), Event))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Sentinel missing 'event' field: %ls", *JsonStr);
		return;
	}

	if (Event == TEXT("ready"))
	{
		uint16 Port = 0;
		if (!Obj->TryGetNumberField(TEXT("port"), Port) || Port == 0)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] 'ready' event has invalid 'port': %ls", *JsonStr);
			return;
		}

		UUnrealCanvasBridgeSettings* Settings = GetMutableDefault<UUnrealCanvasBridgeSettings>();
		const FString NewUrl = FString::Printf(TEXT("http://localhost:%u"), Port);
		Settings->UnrealCanvasServerURL = NewUrl;

		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] %ls ready at %ls", UE::UnrealCanvas::ExternalNames::ServerName, *NewUrl);

		// The native (Canvas) client guesses http://localhost:7777 and this
		// server just bound an ephemeral port -- hand it the real URL, so an
		// editor that launched its own server needs no flags to be its client.
		// Deliberately only HERE and not in developer mode: DeveloperModeURL
		// targets the embedded BROWSER (Vite on :1420 under dev:all), where the
		// client's 7777 default is already the API server.
		FUnrealCanvasServerClient::Get().AdoptLaunchedServerUrl(NewUrl);

		// Successful startup — forget prior crash history so a later, unrelated
		// crash gets a fresh crash-loop window rather than tripping on stale counts.
		RestartTimestamps.Reset();
		LastStderrLine.Reset();
		SetServerState(EUnrealCanvasServerState::Ready);

		RegisterMCPClientToolset(NewUrl);
	}
	else if (Event == TEXT("bind-failed"))
	{
		uint16 Port = 0;
		Obj->TryGetNumberField(TEXT("port"), Port);
		FString Err;
		Obj->TryGetStringField(TEXT("error"), Err);
		UE_LOGF(LogUnrealCanvasBridge, Error,
			"[UnrealCanvasBridge] %ls bind-failed on port %u: %ls",
			UE::UnrealCanvas::ExternalNames::ServerName, static_cast<uint32>(Port), *Err);
		SetServerState(EUnrealCanvasServerState::Failed, FText::Format(
			NSLOCTEXT("UnrealCanvasBridge", "BindFailedReason",
				"Unreal Canvas could not bind to port {0}:\n{1}\n\nAnother process may be using the port."),
			FText::FromString(FString::Printf(TEXT("%u"), static_cast<uint32>(Port))),
			FText::FromString(Err)));
	}
	else if (Event == TEXT("telemetry"))
	{
		// EAP usage telemetry. This plugin is the ONLY sender in the chain: the
		// Unreal Canvas app and the server produce events and hand them over, and
		// FEngineAnalytics — which already carries the editor user's analytics
		// consent — decides whether anything leaves the machine. Deliberately
		// silent on the no-op path (opted out, no provider): a per-batch log
		// would be noise on every editor launch.
		FUnrealCanvasBridgeTelemetry::RecordBatch(Obj);
	}
	else if (Event == TEXT("project-config-invalid"))
	{
		FString Path, Err;
		Obj->TryGetStringField(TEXT("path"), Path);
		Obj->TryGetStringField(TEXT("error"), Err);
		UE_LOGF(LogUnrealCanvasBridge, Error,
			"[UnrealCanvasBridge] %ls rejected project config '%ls': %ls", UE::UnrealCanvas::ExternalNames::ServerName, *Path, *Err);

		// The server exits right after emitting this; without suppression the
		// watchdog would relaunch into the same failure every 2 seconds.
		bSuppressWatchdogRespawn = true;

		const FText Reason = FText::Format(
			NSLOCTEXT("UnrealCanvasBridge", "ProjectConfigInvalidNotify",
				"Unreal Canvas project config is invalid:\n{0}\n{1}\n\nFix the file or pick a different target in Project Settings > Plugins > Unreal Canvas Bridge."),
			FText::FromString(Path), FText::FromString(Err));

		FNotificationInfo Info(Reason);
		Info.ExpireDuration = 12.0f;
		FSlateNotificationManager::Get().AddNotification(Info);

		SetServerState(EUnrealCanvasServerState::Failed, Reason);
	}
	else if (Event == TEXT("restart-requested"))
	{
		FString Reason;
		Obj->TryGetStringField(TEXT("reason"), Reason);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] %ls requested a restart (reason: '%ls')",
			UE::UnrealCanvas::ExternalNames::ServerName, *Reason);

		// Deferred to the next game-thread tick: this runs inside TickOnePipe, and
		// RestartServer closes the very pipe that loop is still reading. The
		// generation check drops a second request from the same server, which
		// would otherwise restart the fresh one too. The panel reloads the page once
		// the new server serves (OnServerStateChanged).
		const uint64 ThisLaunchGeneration = LaunchGeneration;
		AsyncTask(ENamedThreads::GameThread, [ThisLaunchGeneration]()
		{
			FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
			if (Module && Module->LaunchGeneration == ThisLaunchGeneration)
			{
				Module->RestartServer();
			}
		});
	}
	else
	{
		UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasBridge] Unknown sentinel event '%ls': %ls", *Event, *JsonStr);
	}
}

#undef LOCTEXT_NAMESPACE
