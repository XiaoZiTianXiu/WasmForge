// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealConsoleRendering.h"
#include "UnrealConsoleCompat.h"

#include "AssetCompilingManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneCaptureComponentCube.h"
#include "Containers/Ticker.h"
#include "ContentStreaming.h"
#include "CoreGlobals.h"
#include "DeviceProfiles/DeviceProfileManager.h"
#include "DistanceFieldAtlas.h"
#include "DumpGPU.h"
#include "DynamicRHI.h"
#include "EngineModule.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "RenderResource.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "MeshCardBuild.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ConfigUtilities.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "PipelineStateCache.h"
#include "PixelFormat.h"
#include "RHI.h"
#include "RHIStrings.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "RenderUtils.h"
#include "Scalability.h"
#include "RendererInterface.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Shader.h"
#include "ShaderCompiler.h"
#include "ShaderCore.h"
#include "ShaderParameterMetadata.h"
#include "StaticMeshResources.h"
#include "Stats/Stats.h"
#include "SystemSettings.h"
#include "UObject/ObjectKey.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "OnDemandModules.h"
#include "UCMinimalEngine.h"
#include "UnrealConsole.h"

ENGINE_API void InitializeRenderingCVarsCaching();

namespace UE::UnrealConsole
{
	namespace Private
	{
		bool bRenderingAvailable = false;

		// Set once RHIInit has run, whether or not the bring-up then succeeded: what it created needs tearing down either way.
		bool bCreatedRHI = false;

		// Set when RHIInit ran but gave no RHI that can render. An RHI cannot be torn down and created again, so this is final.
		const TCHAR* FinalFailureReason = nullptr;

		const TCHAR* const MockDefaultMaterialPath = TEXT("/Engine/Transient.MockDefaultMaterial");

		// The configured values of the keys the mock replaced, raw (unexpanded).
		TArray<TPair<FString, FString>> ReplacedDefaultMaterialConfig;

		void SetDefaultMaterialConfig(bool bMock)
		{
			for (const TPair<FString, FString>& Entry : ReplacedDefaultMaterialConfig)
			{
				GConfig->SetString(TEXT("/Script/Engine.Engine"), *Entry.Key, bMock ? MockDefaultMaterialPath : *Entry.Value, GEngineIni);
			}
		}

		// The mock became every default material when it was created, since creating any material resolves them.
		void RestoreDefaultMaterials()
		{
			if (ReplacedDefaultMaterialConfig.IsEmpty())
			{
				return;
			}

			// The mock's default material loads may still be in flight; their completion resolves the default material
			// config, which must not find the restored names before ReinitializeDefaultMaterials loads them.
			FlushAsyncLoading();
			SetDefaultMaterialConfig(/*bMock*/ false);
			UMaterialInterface::ReinitializeDefaultMaterials();

			// UEngine reads some of the keys into config properties when it is created.
			for (const TPair<FString, FString>& Entry : ReplacedDefaultMaterialConfig)
			{
				FProperty* Property = GEngine->GetClass()->FindPropertyByName(FName(*Entry.Key));
				if (Property && Property->HasAnyPropertyFlags(CPF_Config))
				{
					GEngine->LoadConfig(nullptr, nullptr, UE::LCPF_None, Property);
				}
			}
			ReplacedDefaultMaterialConfig.Empty();
		}

		double LogStep(const TCHAR* Step, double StartSeconds)
		{
			const double Ms = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
			UE_LOGF(LogUnrealConsole, Display, "Rendering bring-up: %ls, %.1f ms", Step, Ms);
			return Ms;
		}

		// FEngineLoop::PreInit maps these early in boot (LaunchEngineLoop.cpp); Console maps none. Plugin directories
		// are mapped by their owning modules' StartupModule, which late registration starts as needed.
		void MapCoreShaderDirectories()
		{
			const TMap<FString, FString>& Mappings = AllShaderSourceDirectoryMappings();
			if (!Mappings.Contains(TEXT("/Engine")))
			{
				AddShaderSourceDirectoryMapping(TEXT("/Engine"), FPlatformProcess::ShaderDir());
			}
			const FString ProjectShaderDirectory = FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders"));
			if (!Mappings.Contains(TEXT("/Project")) && FPaths::DirectoryExists(ProjectShaderDirectory))
			{
				AddShaderSourceDirectoryMapping(TEXT("/Project"), ProjectShaderDirectory);
			}
			if (!Mappings.Contains(TEXT("/ShaderAutogen")))
			{
				const FString AutogenDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("ShaderAutogen"));
				FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*AutogenDirectory);
				AddShaderSourceDirectoryMapping(TEXT("/ShaderAutogen"), AutogenDirectory);
			}
		}

		// What FEngineLoop::PreInit runs immediately before RHIInit (LaunchEngineLoop.cpp).
		void CommitShaderRegistrations()
		{
			FShaderParametersMetadataRegistration::CommitAll();
			FShaderTypeRegistration::CommitAll();
			FShaderParametersMetadata::InitializeAllUniformBufferStructs();
			FDelayedAutoRegisterHelper::RunAndClearDelayedAutoRegisterDelegates(EDelayedRegisterRunPhase::PreRHIInit);
		}

		// What FEngineLoop::PreInit runs between RHIInit and the engine, plus FEngineLoop::PostInitRHI.
		void InitializeAfterRHI()
		{
			PipelineStateCache::Init();
			RenderUtilsInit();

			// Each of these sites asserts the global is null first, hence the guards.
			if (!GDistanceFieldAsyncQueue)
			{
				GDistanceFieldAsyncQueue = new FDistanceFieldAsyncQueue();
			}
			if (!GCardRepresentationAsyncQueue)
			{
				GCardRepresentationAsyncQueue = new FCardRepresentationAsyncQueue();
			}
			if (AllowShaderCompiling() && !GShaderCompilerStats)
			{
				GShaderCompilerStats = new FShaderCompilerStats();
			}
			if (!GShaderCompilingManager)
			{
				GShaderCompilingManager = new FShaderCompilingManager();
			}

			EShaderPermutationFlags PermutationFlags = EShaderPermutationFlags::None;
			bool bSupportCookedEditor = false;
			GConfig->GetBool(TEXT("CookedEditorSettings"), TEXT("bSupportCookedEditor"), bSupportCookedEditor, GGameIni);
			PermutationFlags |= bSupportCookedEditor ? EShaderPermutationFlags::HasEditorOnlyData : EShaderPermutationFlags::None;
			PermutationFlags |= ShouldCompileODSCOnlyShaders() ? EShaderPermutationFlags::IsODSCOnly : EShaderPermutationFlags::None;
			SetAdditionalShaderPermutationFlags(PermutationFlags);

			GetRendererModule();
			FShaderCompileUtilities::GenerateBrdfHeaders(GMaxRHIShaderPlatform);

			InitializeShaderTypes();
			FDelayedAutoRegisterHelper::RunAndClearDelayedAutoRegisterDelegates(EDelayedRegisterRunPhase::ShaderTypesReady);
		}

		void FinishRHIInitialization()
		{
			TArray<uint32> PixelFormatByteWidth;
			PixelFormatByteWidth.AddUninitialized(PF_MAX);
			for (int32 Index = 0; Index < PF_MAX; ++Index)
			{
				PixelFormatByteWidth[Index] = GPixelFormats[Index].BlockBytes;
			}
			RHIPostInit(PixelFormatByteWidth);

			ENQUEUE_RENDER_COMMAND(UnrealConsoleInitializeSystemTextures)([](FRHICommandListImmediate& RHICmdList)
			{
				GetRendererModule().InitializeSystemTextures(RHICmdList);
			});
			FlushRenderingCommands();
		}

		// Engine state that boot or UEngine::Init would have set up, and that rendering reaches lazily otherwise.
		void InitializeRenderingState()
		{
			// UEngine::Init, which the minimal engine skips: the material quality level cache, and the special materials
			// and engine textures the renderer reads from the engine.
			// UE 5.9: InitializeRenderingCVarsCaching already ran in UUnrealConsoleMinimalEngine::Init,
			// which this bring-up requires; a second call would register a second sink.

			// The project's asset manager pumps messages while it scans, and that asks FApp::HasFocus, which asserts on
			// desktop platforms until FPlatformApplicationMisc::PreInit sets a focus function; Console skips it.
			FApp::SetHasFocusFunction([]() { return true; });

			// Made when the device profile manager is created, only if the process could render then.
			InitializeSharedSamplerStates();
			CastChecked<UUnrealConsoleMinimalEngine>(GEngine)->InitializeObjectReferencesForRendering();

			// Created on first use otherwise. Its PostInitProperties marks render state dirty, which asserts inside
			// SendAllEndOfFrameUpdates.
			GetDefault<ULevelEditorViewportSettings>();
		}

		// Console boots without an RHI, so the streaming manager switched texture streaming off then (r.TextureStreaming set
		// to 0 by code, which project settings cannot override) and every texture would upload all its mips.
		void EnableTextureStreaming()
		{
			if (!GRHISupportsTextureStreaming)
			{
				return;
			}
			FString Configured = TEXT("1");
			GConfig->GetString(TEXT("/Script/Engine.RendererSettings"), TEXT("r.TextureStreaming"), Configured, GEngineIni);
			if (IConsoleVariable* TextureStreaming = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TextureStreaming")))
			{
				TextureStreaming->Set(*Configured, ECVF_SetByCode);
			}
			// Tick is the public way to have the collection add the texture streaming manager now that streaming is on.
			IStreamingManager::Get().Tick(/*DeltaTime*/ 0.0f);
		}

		// Materials loaded before now cached their shaders for the placeholder platform, and textures initialized
		// neither their texture reference nor a resource, because the process could not render.
		void CreateResourcesForLoadedContent()
		{
			UMaterialInterface::InitDefaultMaterials();
			UMaterial::AllMaterialsCacheResourceShadersForRendering();
			UMaterialInstance::AllMaterialsCacheResourceShadersForRendering();

			// References first, for every texture: a texture whose build finishes while another's resource is created
			// creates its own resource then. A reference marked initialized before the RHI existed can have had its
			// initialization queued and never run; queueing it again does nothing for one that did run.
			for (TObjectIterator<UTexture> It; It; ++It)
			{
				if (It->IsTemplate())
				{
					continue;
				}
				if (!It->TextureReference.IsInitialized_GameThread())
				{
					It->TextureReference.BeginInit_GameThread();
				}
				else if (!It->TextureReference.IsInitialized())
				{
					BeginInitResource(&It->TextureReference);
				}
			}
			int32 NumTextures = 0;
			for (TObjectIterator<UTexture> It; It; ++It)
			{
				if (!It->IsTemplate() && !It->GetResource())
				{
					It->UpdateResource();
					++NumTextures;
				}
			}
			UE_LOGF(LogUnrealConsole, Display, "Rendering bring-up: created render resources for %d textures loaded before it", NumTextures);

			GShaderCompilingManager->FinishAllCompilation();
			FAssetCompilingManager::Get().FinishAllCompilation();
			// A mesh still loading initializes its resources at the end of its own PostLoad.
			FlushAsyncLoading();

			// Meshes create their render resources at the end of PostLoad or of a build, only when the process can render.
			// Builds that finished above already could.
			int32 NumMeshes = 0;
			for (TObjectIterator<UStaticMesh> It; It; ++It)
			{
				if (!It->IsTemplate() && It->GetRenderData() && !It->GetRenderData()->IsInitialized())
				{
					It->InitResources();
					++NumMeshes;
				}
			}
			for (TObjectIterator<USkeletalMesh> It; It; ++It)
			{
				if (!It->IsTemplate() && It->GetResourceForRendering() && !It->GetResourceForRendering()->IsInitialized())
				{
					It->InitResources();
					++NumMeshes;
				}
			}
			UE_LOGF(LogUnrealConsole, Display, "Rendering bring-up: created render resources for %d meshes loaded before it", NumMeshes);
		}

		bool IsLiveWorld(const UWorld* World)
		{
			return IsValid(World) && !World->IsTemplate() && World->IsInitialized() && !World->bIsTearingDown && World->Scene;
		}

		bool NeedsRenderScene(const UWorld& World)
		{
			return World.GetFeatureLevel() != GMaxRHIFeatureLevel || !World.Scene->GetRenderScene() || World.Scene->GetFeatureLevel() != GMaxRHIFeatureLevel;
		}

		// FRendererModule::AllocateScene gives a process that is not a client (Console, like a commandlet) a no-op scene:
		// components register but get no scene proxies, so nothing draws. The scene RecreateScene makes starts empty,
		// so callers recreate it while the world's components are unregistered.
		void CreateRenderScene(UWorld& World)
		{
			// A world created before the RHI existed sits at the default feature level, whose global shader map does not exist.
			if (World.GetFeatureLevel() != GMaxRHIFeatureLevel)
			{
				// UE59_COMPAT: 5.9's UWorld stores a feature level where UE6's stores a shader platform (UWorld::SetShaderPlatform).
				// Not ShaderPlatformChanged: the no-op scene already reports the RHI's shader platform, so it would change nothing
				// and RecreateScene would make a scene at a feature level the world doesn't have.
				World.SetFeatureLevel(GMaxRHIFeatureLevel);
			}
			if (!World.Scene->GetRenderScene() || World.Scene->GetFeatureLevel() != GMaxRHIFeatureLevel)
			{
				TGuardValue<bool> ClientGuard(GIsClient, true);
				// UE59_COMPAT: 5.9's RecreateScene takes the feature level
				World.RecreateScene(GMaxRHIFeatureLevel, /*bBroadcastChange*/ false);
			}
		}

		TAutoConsoleVariable<bool> CVarTickRendering(
			TEXT("UnrealConsole.Rendering.Tick"),
			true,
			TEXT("Once rendering is up, Console's idle loop advances rendering as the engine tick would (UE::UnrealConsole::TickRendering)."));

		TAutoConsoleVariable<bool> CVarGameViewCaptureDefaults(
			TEXT("UnrealConsole.Rendering.GameViewCaptureDefaults"),
			true,
			TEXT("Scene captures created in this session in rendered worlds get what a game view has: a view state, and the project's ")
			TEXT("global illumination and reflection methods where the capture has not set its own. Captures loaded from disk are left alone."));

		// The way in for daemon clients ("cmd UnrealConsole.Rendering.Enable"), Python scripts (execute_console_command) and
		// MCP clients (ExecConsoleCommand, or the host toolset's EnableRendering).
		FAutoConsoleCommandWithOutputDevice EnableRenderingCommand(
			TEXT("UnrealConsole.Rendering.Enable"),
			TEXT("Brings rendering up in this session (UE::UnrealConsole::EnsureRendering): creates the RHI, compiles the global shaders ")
			TEXT("and gives loaded worlds a renderer scene. Long-lived sessions (-daemon, -mcp) then render scene captures between requests."),
			FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& Ar)
			{
				FString Error;
				if (EnsureRendering(&Error))
				{
					Ar.Logf(TEXT("Rendering is up (%s, %s)."), GDynamicRHI->GetName(), *LexToString(GMaxRHIShaderPlatform));
				}
				else
				{
					Ar.Logf(TEXT("Rendering is not available: %s"), *Error);
				}
			}));

		FTSTicker::FDelegateHandle RenderTickerHandle;
		FDelegateHandle PostWorldInitializationHandle;

		// A world created after bring-up gets a no-op scene like any other (AllocateScene checks GIsClient), so it is given
		// its renderer scene here, usually before any of its components register.
		void OnPostWorldInitialization(UWorld* World, const FWorldInitializationValues InitializationValues)
		{
			if (!InitializationValues.bInitializeScenes || !IsLiveWorld(World) || !NeedsRenderScene(*World))
			{
				return;
			}
			const bool bAnyComponentsRegistered = World->GetLevels().ContainsByPredicate([](const ULevel* Level)
			{
				return Level && Level->bAreComponentsCurrentlyRegistered;
			});
			if (bAnyComponentsRegistered)
			{
				World->ClearWorldComponents();
			}
			// UWorld::InitWorld initializes the persistent level's rendering resources after this returns. RecreateScene
			// initializing them first would leave a volumetric lightmap grid manager that the level never frees, so it skips that level.
			ULevel* PersistentLevel = World->PersistentLevel;
			const bool bPersistentLevelVisible = PersistentLevel && PersistentLevel->bIsVisible;
			if (PersistentLevel)
			{
				PersistentLevel->bIsVisible = false;
			}
			CreateRenderScene(*World);
			if (PersistentLevel)
			{
				PersistentLevel->bIsVisible = bPersistentLevelVisible;
			}
			if (bAnyComponentsRegistered)
			{
				World->UpdateWorldComponents(/*bRerunConstructionScripts*/ false, /*bCurrentLevelOnly*/ false);
			}
		}

		// Each world's real time after the last TickRendering. A world whose real time differs is ticked by something else.
		TMap<TObjectKey<UWorld>, double> TickedWorldTimes;

		TSet<TObjectKey<USceneCaptureComponent>> CapturesWithGameViewDefaults;

		// Scene captures render without Lumen unless their settings ask for it; a game view uses the project's methods.
		void ApplyGameViewPostProcessSettings(FPostProcessSettings& Settings)
		{
			static const IConsoleVariable* GlobalIlluminationMethod = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod"));
			static const IConsoleVariable* ReflectionMethod = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionMethod"));
			if (GlobalIlluminationMethod && !Settings.bOverride_DynamicGlobalIlluminationMethod)
			{
				Settings.bOverride_DynamicGlobalIlluminationMethod = true;
				Settings.DynamicGlobalIlluminationMethod = static_cast<EDynamicGlobalIlluminationMethod::Type>(GlobalIlluminationMethod->GetInt());
			}
			if (ReflectionMethod && !Settings.bOverride_ReflectionMethod)
			{
				Settings.bOverride_ReflectionMethod = true;
				Settings.ReflectionMethod = static_cast<EReflectionMethod::Type>(ReflectionMethod->GetInt());
			}
			const bool bUsesLumen = Settings.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::Lumen || Settings.ReflectionMethod == EReflectionMethod::Lumen;
			if (bUsesLumen && !Settings.bOverride_LumenSurfaceCacheResolution)
			{
				Settings.bOverride_LumenSurfaceCacheResolution = true;
				Settings.LumenSurfaceCacheResolution = 1.0f;
			}
		}

		// Lumen, eye adaptation and temporal history all live in the view state, which a capture only keeps if asked.
		void ApplyGameViewDefaults(USceneCaptureComponent& Capture)
		{
			Capture.bAlwaysPersistRenderingState = true;
			if (USceneCaptureComponent2D* Capture2D = Cast<USceneCaptureComponent2D>(&Capture))
			{
				ApplyGameViewPostProcessSettings(Capture2D->PostProcessSettings);
			}
			else if (USceneCaptureComponentCube* CaptureCube = Cast<USceneCaptureComponentCube>(&Capture))
			{
				ApplyGameViewPostProcessSettings(CaptureCube->PostProcessSettings);
			}
		}

		// What the capture components' TickComponent does; nothing ticks components in Console.
		void TickCapture(USceneCaptureComponent& Capture)
		{
			if (USceneCaptureComponent2D* Capture2D = Cast<USceneCaptureComponent2D>(&Capture))
			{
				const bool bTiling = Capture2D->GetEnableOrthographicTiling();
				const int32 NumTiles = Capture2D->GetNumXTiles() * Capture2D->GetNumYTiles();
				if (Capture2D->bCaptureEveryFrame || (bTiling && Capture2D->TileID < NumTiles))
				{
					Capture2D->CaptureSceneDeferred();
				}
				if (bTiling && Capture2D->bCaptureEveryFrame && NumTiles > 0)
				{
					Capture2D->TileID = (Capture2D->TileID + 1) % NumTiles;
				}
				else if (bTiling && Capture2D->TileID < NumTiles)
				{
					++Capture2D->TileID;
				}
			}
			else if (USceneCaptureComponentCube* CaptureCube = Cast<USceneCaptureComponentCube>(&Capture))
			{
				if (CaptureCube->bCaptureEveryFrame)
				{
					CaptureCube->CaptureSceneDeferred();
				}
			}
		}
	}

	void InstallMockDefaultMaterial()
	{
		using namespace Private;
		GConfig->ForEachValueInSection(TEXT("/Script/Engine.Engine"), GEngineIni,
			[](FName KeyName, const FString& Value)
			{
				FString Key = KeyName.ToString();
				if (Key.Contains(TEXT("Default")) && Key.Contains(TEXT("Material")) && !Key.Contains(TEXT("Color")))
				{
					ReplacedDefaultMaterialConfig.Emplace(MoveTemp(Key), Value);
				}
			},
			/*bUseExpandedValues=*/false);
		SetDefaultMaterialConfig(/*bMock*/ true);
		NewObject<UMaterial>(GetTransientPackage(), UMaterial::StaticClass(),
			FName(TEXT("MockDefaultMaterial")), RF_Transient | RF_MarkAsRootSet);
	}

	bool IsRenderingAvailable()
	{
		return Private::bRenderingAvailable;
	}

	void ShutdownRenderingBeforeModules()
	{
		if (!Private::bCreatedRHI)
		{
			return;
		}
		// What UEditorEngine::PreExit does, which the minimal engine doesn't reach: finishes the shader symbol exports,
		// whose events otherwise outlive the event pool
		if (ITargetPlatformManagerModule* TargetPlatformManager = GetTargetPlatformManager())
		{
			ShutdownShaderCompilers(TargetPlatformManager->GetActiveTargetPlatforms());
		}
		ShutdownGlobalShaderMap();

		// FEngineLoop::AppPreExit deletes these; left running, the compiling thread outlives the statics it uses
		delete GShaderCompilingManager;
		GShaderCompilingManager = nullptr;
		delete GShaderCompilerStats;
		GShaderCompilerStats = nullptr;
	}

	void ShutdownRHI()
	{
		if (Private::bCreatedRHI)
		{
			RHIExit();
			Private::bCreatedRHI = false;
			Private::bRenderingAvailable = false;
		}
	}

	void ApplyRenderingSettings()
	{
		// Same order as FEngineLoop::PreInit; its streaming, garbage collection and network settings are left to the boot.
		GSystemSettings.Initialize(/*bHasEditorToken*/ true);
		UE::ConfigUtilities::ApplyCVarSettingsFromIni(TEXT("/Script/Engine.RendererSettings"), *GEngineIni, ECVF_SetByProjectSetting);
		UE::ConfigUtilities::ApplyCVarSettingsFromIni(TEXT("/Script/Engine.RendererOverrideSettings"), *GEngineIni, ECVF_SetByProjectSetting);
		Scalability::InitScalabilitySystem();
		UDeviceProfileManager::InitializeCVarsForActiveDeviceProfile();
		Scalability::LoadState(!GEditorSettingsIni.IsEmpty() ? GEditorSettingsIni : GGameUserSettingsIni);
	}

	bool EnsureRendering(FString* OutError)
	{
		using namespace Private;
#if !UC_WITH_RENDERING
		// UE59_COMPAT: bringing an RHI up on demand needs late shader registration in RenderCore
		// (RenderCore/Private/LateShaderRegistration.h). Without it the host stays without rendering.
		if (OutError)
		{
			*OutError = TEXT("rendering on demand is not available in this engine build (it needs late shader registration in RenderCore)");
		}
		return false;
#else
		check(IsInGameThread());

		if (bRenderingAvailable)
		{
			return true;
		}
		if (FinalFailureReason)
		{
			if (OutError)
			{
				*OutError = FinalFailureReason;
			}
			return false;
		}
		if (GDynamicRHI || !Cast<UUnrealConsoleMinimalEngine>(GEngine))
		{
			const TCHAR* Reason = GDynamicRHI ? TEXT("an RHI already exists that this bring-up did not create")
				: TEXT("rendering needs the minimal engine (-minimalengine)");
			UE_LOGF(LogUnrealConsole, Error, "Rendering bring-up failed: %ls.", Reason);
			if (OutError)
			{
				*OutError = Reason;
			}
			return false;
		}
		const double StartSeconds = FPlatformTime::Seconds();
		double StepStart = StartSeconds;

		RestoreDefaultMaterials();
		LogStep(TEXT("default materials restored"), StepStart);
		StepStart = FPlatformTime::Seconds();

		// Both gate FApp::CanEverRender, which RHIInit reads. The engine only sets the commandlet one from
		// FEngineLoop::PreInit, which Console skips, and Console runs commands as commandlets.
		FApp::SetNullRHIRequested(false);
		PRIVATE_GAllowCommandletRendering = true;

#if STATS
		// Rendering records stats into the thread-stats TLS slot FEngineLoop::PreInit allocates; the curated boot skips it.
		if (!FThreadStats::IsThreadingReady())
		{
			FThreadStats::StartThread();
		}
#endif

		// Components registered before now queued render resources to initialize once an RHI exists, and some of those
		// (a physics field's buffers) need global shaders, which do not exist until after RHIInit. Unregister them now and
		// register them again once rendering is up.
		TArray<UWorld*> LoadedWorlds;
		for (TObjectIterator<UWorld> It; It; ++It)
		{
			if (IsLiveWorld(*It))
			{
				It->ClearWorldComponents();
				LoadedWorlds.Add(*It);
			}
		}

		EnableLateShaderRegistration();
		MapCoreShaderDirectories();
		CommitShaderRegistrations();
		LogStep(TEXT("shader registrations committed"), StepStart);

		StepStart = FPlatformTime::Seconds();
		RHIInit(/*bHasEditorToken*/ false);
		bCreatedRHI = GDynamicRHI != nullptr;
		LogStep(*FString::Printf(TEXT("RHIInit (%ls)"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none")), StepStart);
		if (!GDynamicRHI || GUsingNullRHI)
		{
			const TCHAR* Reason = TEXT("RHIInit did not create an RHI that can render");
			FinalFailureReason = Reason;
			UE_LOGF(LogUnrealConsole, Error, "Rendering bring-up failed: %ls.", Reason);
			if (OutError)
			{
				*OutError = Reason;
			}
			FApp::SetNullRHIRequested(true);
			PRIVATE_GAllowCommandletRendering = false;
			for (UWorld* World : LoadedWorlds)
			{
				World->UpdateWorldComponents(/*bRerunConstructionScripts*/ false, /*bCurrentLevelOnly*/ false);
			}
			return false;
		}

		StepStart = FPlatformTime::Seconds();
		InitializeAfterRHI();
		LogStep(TEXT("shader types initialized"), StepStart);

		StepStart = FPlatformTime::Seconds();
		CompileGlobalShaderMap(/*bRefreshShaderMap*/ false);
		// D3D12 compiles global shaders asynchronously, and boot only gets away with that because the engine blocks
		// before anything renders.
		GShaderCompilingManager->ProcessAsyncResults(/*bLimitExecutionTime*/ false, /*bBlockOnGlobalShaderCompletion*/ true);
		LogStep(TEXT("global shaders ready"), StepStart);

		StepStart = FPlatformTime::Seconds();
		FinishRHIInitialization();
		InitializeRenderingState();
		EnableTextureStreaming();
		LogStep(TEXT("system textures and rendering state"), StepStart);

		StepStart = FPlatformTime::Seconds();
		CreateResourcesForLoadedContent();
		for (UWorld* World : LoadedWorlds)
		{
			CreateRenderScene(*World);
			World->UpdateWorldComponents(/*bRerunConstructionScripts*/ false, /*bCurrentLevelOnly*/ false);
		}
		LogStep(TEXT("render resources for loaded content"), StepStart);

		bRenderingAvailable = true;
		UE_LOGF(LogUnrealConsole, Display, "Rendering bring-up: done in %.1f ms (%ls, %ls)",
			(FPlatformTime::Seconds() - StartSeconds) * 1000.0, GDynamicRHI->GetName(), *LexToString(GMaxRHIShaderPlatform));

		// The engine's object references exist now, which modules started after boot held their handlers back for.
		OnDemandModules::BroadcastDeferredPostEngineInit();

		RenderTickerHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("UnrealConsole.Rendering"), 0.0f, [](float DeltaSeconds)
		{
			if (CVarTickRendering.GetValueOnGameThread())
			{
				TickRendering(DeltaSeconds);
			}
			return true;
		});
		PostWorldInitializationHandle = FWorldDelegates::OnPostWorldInitialization.AddStatic(&OnPostWorldInitialization);
		AddShutdownCleanup(TEXT("Rendering tick"), []()
		{
			FTSTicker::GetCoreTicker().RemoveTicker(RenderTickerHandle);
			RenderTickerHandle.Reset();
			FWorldDelegates::OnPostWorldInitialization.Remove(PostWorldInitializationHandle);
			PostWorldInitializationHandle.Reset();
		});
		return true;
#endif // UC_WITH_RENDERING
	}

	bool PrepareWorldForRendering(UWorld* World, FString* OutError)
	{
		check(IsInGameThread());

		if (!Private::bRenderingAvailable || !Private::IsLiveWorld(World))
		{
			const TCHAR* Reason = !Private::bRenderingAvailable ? TEXT("rendering has not been brought up")
				: !World ? TEXT("no world") : TEXT("the world is not initialized, is being torn down or has no scene");
			UE_LOGF(LogUnrealConsole, Error, "Preparing a world for rendering failed: %ls.", Reason);
			if (OutError)
			{
				*OutError = Reason;
			}
			return false;
		}

#if UC_WITH_RENDERING
		// Worlds loaded before rendering came up got their scene then. One created since still has a no-op scene.
		if (Private::NeedsRenderScene(*World))
		{
			World->ClearWorldComponents();
			Private::CreateRenderScene(*World);
			World->UpdateWorldComponents(/*bRerunConstructionScripts*/ false, /*bCurrentLevelOnly*/ false);
		}
		return World->Scene->GetRenderScene() != nullptr;
#else
		// UE59_COMPAT: unreachable while EnsureRendering reports rendering unavailable
		return false;
#endif
	}

	void TickRendering(const float DeltaSeconds)
	{
		check(IsInGameThread());
		using namespace Private;

		// Console's prepared worlds, or the editor's when it renders as the reference.
		TArray<UWorld*, TInlineAllocator<4>> RenderedWorlds;
		for (TObjectIterator<UWorld> It; It; ++It)
		{
			if (IsLiveWorld(*It) && It->Scene->GetRenderScene())
			{
				RenderedWorlds.Add(*It);
			}
		}

		// Views take their frame time from the world: auto exposure and other effects that settle over time need it to move.
		for (UWorld* World : RenderedWorlds)
		{
			// As UWorld::Tick does: real time moves by the raw delta, unpaused and game time by the dilated, clamped one, game time only while unpaused.
			double& TickedTime = TickedWorldTimes.FindOrAdd(World, -1.0);
			if (TickedTime < 0.0 || World->RealTimeSeconds == TickedTime)
			{
				float GameDeltaSeconds = DeltaSeconds;
				if (AWorldSettings* WorldSettings = World->GetWorldSettings(/*bCheckStreamingPersistent*/ false, /*bChecked*/ false))
				{
					GameDeltaSeconds = WorldSettings->FixupDeltaSeconds(DeltaSeconds * WorldSettings->GetEffectiveTimeDilation(), DeltaSeconds);
				}
				World->RealTimeSeconds += DeltaSeconds;
				World->UnpausedTimeSeconds += GameDeltaSeconds;
				World->DeltaTimeSeconds = GameDeltaSeconds;
				World->DeltaRealTimeSeconds = DeltaSeconds;
				if (!World->IsPaused())
				{
					World->TimeSeconds += GameDeltaSeconds;
				}
			}
			TickedTime = World->RealTimeSeconds;
		}
		for (auto It = TickedWorldTimes.CreateIterator(); It; ++It)
		{
			if (!RenderedWorlds.Contains(It.Key().ResolveObjectPtr()))
			{
				It.RemoveCurrent();
			}
		}

		// Distance fields and mesh cards, which Lumen traces, finish through the asset compiling manager too.
		FAssetCompilingManager::Get().ProcessAsyncTasks(/*bLimitExecutionTime*/ true);
		IStreamingManager::Get().Tick(DeltaSeconds);
		GShaderCompilingManager->ProcessAsyncResults(/*bLimitExecutionTime*/ true, /*bBlockOnGlobalShaderCompletion*/ false);

		bool bHasCaptures = false;
		const bool bGameViewDefaults = CVarGameViewCaptureDefaults.GetValueOnGameThread();
		// Only this tick's captures are kept; one that comes back gets the defaults again, which leave its own settings alone.
		TSet<TObjectKey<USceneCaptureComponent>> CapturesSeen;
		for (TObjectIterator<USceneCaptureComponent> It(RF_ClassDefaultObject | RF_BeginDestroyed, EInternalObjectFlags::Garbage); It; ++It)
		{
			USceneCaptureComponent* Capture = *It;
			if (Capture->IsTemplate() || !Capture->IsRegistered() || !RenderedWorlds.Contains(Capture->GetWorld()))
			{
				continue;
			}
			bHasCaptures = true;

			CapturesSeen.Add(Capture);
			// Changing a capture loaded from a level or Blueprint would be written back by a save in the same session.
			const AActor* Owner = Capture->GetOwner();
			const bool bLoaded = Capture->HasAnyFlags(RF_WasLoaded) || (Owner && Owner->HasAnyFlags(RF_WasLoaded));
			if (bGameViewDefaults && !bLoaded && !CapturesWithGameViewDefaults.Contains(Capture))
			{
				ApplyGameViewDefaults(*Capture);
			}
			if (Capture->IsComponentTickEnabled())
			{
				TickCapture(*Capture);
			}
		}
		CapturesWithGameViewDefaults = bGameViewDefaults ? MoveTemp(CapturesSeen) : TSet<TObjectKey<USceneCaptureComponent>>();

		// What FEngineLoop::Tick brackets a frame with, rendering only the scene captures since Console has no viewport.
		if (bHasCaptures)
		{
			++GFrameCounter;
			++GFrameNumber;
			FCoreDelegates::OnBeginFrame.Broadcast();
			ENQUEUE_RENDER_COMMAND(UnrealConsoleBeginFrame)([CurrentFrameCounter = GFrameCounter](FRHICommandListImmediate& RHICmdList)
			{
				GFrameCounterRenderThread = CurrentFrameCounter;
				++GFrameNumberRenderThread;
				FCoreDelegates::OnBeginFrameRT.Broadcast();
			});
			const TSet<FSceneInterface*>& Scenes = GetRendererModule().GetAllocatedScenes();
			for (FSceneInterface* Scene : Scenes)
			{
				ENQUEUE_RENDER_COMMAND(UnrealConsoleSceneStartFrame)([Scene](FRHICommandListImmediate& RHICmdList)
				{
					Scene->StartFrame();
				});
			}
			for (UWorld* World : RenderedWorlds)
			{
				// Captures take their frame number from the scene, which otherwise only a viewport's view family advances.
				World->Scene->IncrementFrameNumber();
				World->SendAllEndOfFrameUpdates();
				USceneCaptureComponent::UpdateDeferredCaptures(World->Scene);
			}
			// UE59_COMPAT: UE6's ENQUEUE_SCENE_UPDATE also closes StateStream scene ticks, which 5.9 doesn't have
			ENQUEUE_RENDER_COMMAND(UnrealConsoleSceneEndFrame)([Scenes](FRHICommandListImmediate& RHICmdList)
			{
				for (FSceneInterface* Scene : Scenes)
				{
					Scene->EndFrame(RHICmdList);
				}
			});
			ENQUEUE_RENDER_COMMAND(UnrealConsoleEndFrame)([](FRHICommandListImmediate& RHICmdList)
			{
				FCoreDelegates::OnEndFrameRT.Broadcast();
				RHICmdList.EndFrame();
			});
			FCoreDelegates::OnEndFrame.Broadcast();
#if WITH_DUMPGPU
			UE::RenderCore::DumpGPU::TickEndFrame();
#endif
			// Frames queued faster than the GPU renders them would pile up; the engine loop waits here too.
			FFrameEndSync::Sync(FFrameEndSync::EFlushMode::EndFrame);
		}
	}
}
