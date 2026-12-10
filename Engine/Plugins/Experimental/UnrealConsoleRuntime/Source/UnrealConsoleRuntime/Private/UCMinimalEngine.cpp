// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UCMinimalEngine.h"
#include "UnrealConsoleCompat.h"
#include "RHI.h"

#include "CoreGlobals.h"
#include "Editor.h"
#if UC_WITH_EDITOR_PROVIDERS
#include "Editor/EditorProviderRegistration.h"
#endif
#include "Elements/Framework/EngineElements.h"
#include "Engine/AssetManager.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "EditorSubsystem.h"
#include "Subsystems/EngineSubsystem.h"
#include "Subsystems/SubsystemCollection.h"
#include "UnrealConsole.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

extern ENGINE_API void InitializeRenderingCVarsCaching();

UUnrealConsoleMinimalEngine::UUnrealConsoleMinimalEngine(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// UWorld::InitializeNewWorld spawns the world settings actor through this member without
	// null-checking it or GEngine, and then checks the result, so it is the one class reference
	// that has to be resolved before any world exists. UEngine::InitializeObjectReferences is
	// what normally fills it in, from config. The rest of the class references it would resolve
	// are either null-checked at their use sites or belong to systems this host never starts,
	// so they are left unset rather than loaded.
	WorldSettingsClass = AWorldSettings::StaticClass();
}

void UUnrealConsoleMinimalEngine::Init(IEngineLoop* InEngineLoop)
{
	EngineLoop = InEngineLoop;

#if PLATFORM_WINDOWS
	// UE59_COMPAT: this host never runs RHIInit, and 5.8 leaves GShaderPlatformForFeatureLevel at SP_NumPlatforms until an
	// RHI sets it (UE6's defaults are valid). A world's null scene takes its shader platform from it, and component
	// registration (UPhysicsFieldComponent::OnRegister: IsMobilePlatform) asserts on the invalid one once the Renderer
	// module is loaded on demand. Fill in what the null RHI would on Windows; render resources still defer their
	// initialization until an RHI exists (FRenderResource::InitResource checks GIsRHIInitialized).
	if (!GDynamicRHI)
	{
		const EShaderPlatform Defaults[] = { SP_PCD3D_ES3_1, SP_PCD3D_SM5, SP_PCD3D_SM6 };
		const ERHIFeatureLevel::Type Levels[] = { ERHIFeatureLevel::ES3_1, ERHIFeatureLevel::SM5, ERHIFeatureLevel::SM6 };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Levels); ++Index)
		{
			if (GShaderPlatformForFeatureLevel[Levels[Index]] >= SP_NumPlatforms)
			{
				GShaderPlatformForFeatureLevel[Levels[Index]] = Defaults[Index];
			}
		}
	}
#endif

	// UEditorEngine::Init registers these first thing. Engine-module code reaches the editor through
	// them, and some of it dereferences them unchecked - ULevelInstanceSubsystem's edit path, for one.
	// Registering only stores pointers to stateless forwarders, so boots that never edit a level pay
	// nothing for it. What the forwarders reach is created on first use, such as the selection sets, or
	// null-checked where only UEditorEngine::Init/InitEditor would create it, such as the transaction
	// buffer and the timer manager.
#if UC_WITH_EDITOR_PROVIDERS // UE59_COMPAT: 5.8 has no editor-provider indirection (UE6 55522778/55615820)
	UE::Editor::RegisterEditorProviders();
#endif

	// UEngine::Init registers these before FURL::StaticInit
	RegisterEngineElements();

	FURL::StaticInit();

	// FEngineLoop::PreInit fills the scalability CVar cache, and this boot skips it. Saving a loaded level
	// registers its components (ULevel::PreSaveFromRoot), and primitive registration reads the cache through
	// GetCachedScalabilityCVars(), which asserts bInitialized. UEngine::PreExit unregisters the sink.
	InitializeRenderingCVarsCaching();

	// Rooting precedes the subsystem collection because UEngine::AddReferencedObjects is the
	// only thing that keeps the collection - and every world context registered later - alive.
	// WorldList is a TIndirectArray, so the reflection system does not trace it.
	AddToRoot();

	// Membership limits itself: FSubsystemModuleWatcher skips subsystems whose owning module was
	// never started, which in a curated module set excludes most of them. Anything created here
	// runs before config and object references are resolved, exactly as it would under
	// UEngine::Init, so a subsystem reading those in Initialize is broken there too.
	EngineSubsystemCollection.Initialize(this);

	// The editor collection, without the rest of InitializeObjectReferences - its other work is
	// UEngine's special-material and asset-manager pass, which this host replaces with a mock.
	EditorSubsystemCollection.Initialize(this);

	// The editor world context, mirroring the GIsEditor branch of UEngine::Init. The editor scripting
	// path depends on it existing rather than on anything in it: UUnrealEditorSubsystem::GetEditorWorld
	// resolves GEditor->GetEditorWorldContext(false).World(), which check(false)s when no
	// EWorldType::Editor context is registered at all, and the placement path reads GWorld directly.
	// Skip InitWorld: initializing here brings up the world subsystems, and under GIsEditor
	// ULevelInstanceSubsystem loads LevelInstanceEditor, which pulls LevelEditor and MainFrame into a
	// process with no Slate, during engine init. The consumers this exists for need the context and a
	// level, not an initialized world - and SpawnActor is already proven against uninitialized ones.
	FWorldContext& EditorContext = CreateNewWorldContext(EWorldType::Editor);
	EditorContext.SetCurrentWorld(UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld*/ true,
#if UE59_COMPAT_CREATEWORLD_FEATURELEVEL
		// UE59_COMPAT: 5.8's UWorld::CreateWorld takes a feature level where UE6 takes a shader platform
		NAME_None, /*InWorldPackage*/ nullptr, /*bAddToRoot*/ true, ERHIFeatureLevel::Num,
#else
		NAME_None, /*InWorldPackage*/ nullptr, /*bAddToRoot*/ true, SP_NumPlatforms,
#endif
		/*InIVS*/ nullptr, /*bInSkipInitWorld*/ true));
	GWorld = EditorContext.World();

	// A level instance asked to load waits in ULevelInstanceSubsystem's queue for UWorld::Tick, which
	// UEditorEngine::Tick runs on the editor world every frame. Nothing ticks a world here, so the load
	// would never happen. The daemon and MCP loops pump the core ticker; -interactive blocks on input and
	// does not, so loads requested there still wait. Until a level is loaded the editor world is
	// uninitialized, so a boot that never loads one pays a world-context lookup per pump and nothing more.
	LevelInstanceTickHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("UnrealConsoleMinimalEngine.LevelInstances"), 0.0f,
		[WeakThis = TWeakObjectPtr<UUnrealConsoleMinimalEngine>(this)](float)
		{
			if (UUnrealConsoleMinimalEngine* This = WeakThis.Get())
			{
				This->TickEditorWorldLevelInstances();
			}
			return true;
		});

	WorldPartitionEditorPreSaveHandle = FCoreUObjectDelegates::OnObjectPreSave.AddUObject(this, &UUnrealConsoleMinimalEngine::LoadWorldPartitionEditorOnFirstLevelSave);

	bIsInitialized = true;

	// FEngineLoop::Init sets this once the engine has started, and editor code gates real work on it:
	// UEditorEngine::Cleanse, which runs the collection a map load depends on, does nothing without it.
	// The host clears it again at shutdown.
	GIsRunning = true;
}

// Saving level content or an actor Blueprint reads the world partition class descriptor registry (UWorld,
// external actor and actor Blueprint GetAssetRegistryTags build actor descriptors - for a Blueprint, from its
// actor CDO - which assert IsInitialized()). WorldPartitionEditor owns it: its StartupModule initializes it
// unconditionally and its ShutdownModule tears it down after the exit purge. So this host loads that module rather
// than initializing the registry itself - loading a partitioned map loads the module anyway, and a registry
// already initialized here would trip its Initialize. Loading it costs ~190ms (mostly RegisterClasses), so it is
// deferred to the first world or actor PreSave, CDOs included, instead of every boot.
// OnObjectPreSave rather than UPackage::PreSavePackageWithContextEvent: only UEditorEngine::SavePackage
// broadcasts the latter, and saves here don't all go through it.
void UUnrealConsoleMinimalEngine::LoadWorldPartitionEditorOnFirstLevelSave(UObject* InObject, FObjectPreSaveContext InSaveContext)
{
	if (!InObject->IsA<UWorld>() && !InObject->IsA<AActor>())
	{
		return;
	}

	FCoreUObjectDelegates::OnObjectPreSave.Remove(WorldPartitionEditorPreSaveHandle);
	WorldPartitionEditorPreSaveHandle.Reset();

	FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("WorldPartitionEditor"));
}

void UUnrealConsoleMinimalEngine::TickEditorWorldLevelInstances()
{
	// The editor context's world rather than GWorld, as in PreExit: loading a map replaces the context's
	// world, and that is the one the level-instance tools place into. An uninitialized world has no
	// subsystems to look up.
	check(IsInGameThread());
	UWorld* ContextWorld = GetEditorWorldContext().World();
	if (!ContextWorld || !ContextWorld->IsInitialized())
	{
		return;
	}

	if (ULevelInstanceSubsystem* LevelInstanceSubsystem = ContextWorld->GetSubsystem<ULevelInstanceSubsystem>())
	{
		LevelInstanceSubsystem->Tick();
	}
}

void UUnrealConsoleMinimalEngine::InitializeObjectReferencesForRendering()
{
	// The project's asset manager usually lives in a game module this host does not load, and a missing class is
	// fatal there. A plain one stands in, without the initial loading: the project's primary asset types name classes
	// from those same game modules. A native class exists only if its module is loaded, but a Blueprint one can be loaded.
	if (!AssetManager)
	{
		const bool bIsNativeClass = FPackageName::IsScriptPackage(AssetManagerClassName.GetLongPackageName());
		const UClass* AssetManagerClass = bIsNativeClass ? AssetManagerClassName.ResolveClass() : AssetManagerClassName.TryLoadClass<UAssetManager>();
		if (!AssetManagerClass)
		{
			UE_LOGF(LogUnrealConsole, Display, "Asset manager class %ls is not available; using UAssetManager", *AssetManagerClassName.ToString());
			AssetManager = NewObject<UAssetManager>(this);
		}
	}

	// UE59: the asset manager's initial loading has the game features subsystem load the built-in game feature plugins,
	// those enabled at startup. This host never configures them (ConfigureEnabledPlugins), so asking for that set ensures
	// and finds none. Skip the load without asking, then put both settings back. Both writes keep the priority that last
	// set each one: a fixed lower priority would be ignored after a console or command-line set.
	IConsoleManager& ConsoleManager = IConsoleManager::Get();
	IConsoleVariable* SkipBuiltInGameFeatures = ConsoleManager.FindConsoleVariable(TEXT("GameFeaturePlugin.SkipBuiltInGameFeatures"));
	IConsoleVariable* TrimNonStartupPlugins = ConsoleManager.FindConsoleVariable(TEXT("GameFeaturePlugin.TrimNonStartupEnabledPlugins"));
	const bool bGuardGameFeatures = SkipBuiltInGameFeatures && TrimNonStartupPlugins;
	const bool bWasSkippingBuiltIn = bGuardGameFeatures && SkipBuiltInGameFeatures->GetBool();
	const bool bWasTrimming = bGuardGameFeatures && TrimNonStartupPlugins->GetBool();
	if (bGuardGameFeatures)
	{
		SkipBuiltInGameFeatures->SetWithCurrentPriority(true);
		TrimNonStartupPlugins->SetWithCurrentPriority(false);
	}

	// UEditorEngine's override would initialize the editor subsystem collection a second time; Init already has.
	UEngine::InitializeObjectReferences();

	if (bGuardGameFeatures)
	{
		SkipBuiltInGameFeatures->SetWithCurrentPriority(bWasSkippingBuiltIn);
		TrimNonStartupPlugins->SetWithCurrentPriority(bWasTrimming);
	}
}

void UUnrealConsoleMinimalEngine::PreExit()
{
	// FEngineLoop::Exit flushes before GEngine->PreExit: PreExit shuts systems down, and in-flight loading afterwards
	// crashes. The host flushes again later for the rest of shutdown.
	FlushAsyncLoading();

	// FEngineLoop::Exit broadcasts this immediately before GEngine->PreExit whenever GIsEditor, which this host sets, and
	// editor-side listeners have teardown to run before the editor subsystems go away.
	if (GIsEditor)
	{
		FEditorDelegates::OnEditorPreExit.Broadcast();
	}

	// Collections report themselves initialized until their Deinitialize finishes, and teardown code may still look
	// subsystems up; nothing should be created on demand from here on.
	bSubsystemsShuttingDown = true;

	FTSTicker::GetCoreTicker().RemoveTicker(LevelInstanceTickHandle);
	LevelInstanceTickHandle.Reset();

	FCoreUObjectDelegates::OnObjectPreSave.Remove(WorldPartitionEditorPreSaveHandle);
	WorldPartitionEditorPreSaveHandle.Reset();

	// First, exactly as UEngine::PreExit opens: anything registered for engine teardown has to run
	// before the subsystem collections go away.
	FCoreDelegates::OnEnginePreExit.Broadcast();

	// Clean the editor world before the exit purge frees it - the same thing UEditorEngine::PreExit
	// does here. Located by context type rather than through GWorld, because a consumer may have
	// pointed GWorld at a map it loaded, and cleaning that one would leave ours untouched.
	//
	// Deliberately does NOT destroy the context or clear GWorld. The stock engine leaves both standing
	// through module shutdown - FEngineLoop::Exit never nulls GEngine or GEditor either - and modules
	// unloading after this still test GEditor and reach for the editor world context, so removing it
	// while the globals still advertise an editor is worse than leaving it to the purge.
	for (const FWorldContext& Context : GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Editor)
		{
			if (UWorld* EditorWorldToClean = Context.World())
			{
				EditorWorldToClean->ClearWorldComponents();
				// Init builds it with bInSkipInitWorld and nothing here initializes it; CleanupWorld
				// warns when called on a world that never had InitWorld.
				if (EditorWorldToClean->IsInitialized())
				{
					EditorWorldToClean->CleanupWorld();
				}
			}
			break;
		}
	}

	// Both collections, mirroring what UEditorEngine::PreExit and UEngine::PreExit each tear down.
	// Neither Super runs here, so skipping either leaves it registered in the subsystem module's
	// global list after this engine is gone.
	EditorSubsystemCollection.Deinitialize();
	EngineSubsystemCollection.Deinitialize();

	// Last, after every listener and subsystem above that may still reach the providers. UEditorEngine::PreExit
	// unregisters them earlier, before Super::PreExit broadcasts OnEnginePreExit.
#if UC_WITH_EDITOR_PROVIDERS
	UE::Editor::UnregisterEditorProviders();
#endif
}

void UUnrealConsoleMinimalEngine::Tick(float DeltaSeconds, bool bIdleMode)
{
}

bool UUnrealConsoleMinimalEngine::ShouldDrawBrushWireframe(AActor* /*InActor*/)
{
	return false;
}

UEngineSubsystem* UUnrealConsoleMinimalEngine::HandleMissingEngineSubsystem(UClass* SubsystemClass) const
{
	return CreateSubsystemOnDemand(SubsystemClass, EngineSubsystemCollection);
}

UEditorSubsystem* UUnrealConsoleMinimalEngine::HandleMissingEditorSubsystem(UClass* SubsystemClass) const
{
	return CreateSubsystemOnDemand(SubsystemClass, EditorSubsystemCollection);
}

template <typename TBaseSubsystem>
TBaseSubsystem* UUnrealConsoleMinimalEngine::CreateSubsystemOnDemand(UClass* SubsystemClass, const FObjectSubsystemCollection<TBaseSubsystem>& Collection) const
{
	// Lookups come from any thread, from inside ForEachSubsystem, and from other subsystems' Initialize while the
	// collection is populating. Creation touches the global collection list (game thread only) and adds to the subsystem
	// map ForEachSubsystem walks. During population the lookup has already tripped GetSubsystemInternal's re-entrancy
	// ensure, and creating from inside another subsystem's Initialize is untested ground. Refuse at those points and let
	// a later lookup from a safe point create it. Checked first, before anything else is read.
	if (!IsInGameThread() || bSubsystemsShuttingDown || !Collection.IsInitialized() || Collection.IsIteratingSubsystems() || Collection.IsPopulating())
	{
		return nullptr;
	}

	// Activation asks ShouldCreateSubsystem before the collection counts as populating, and that may look the class up
	// again; activating it again from there would recurse. Other classes, and other collections, are fine.
	if (ClassesBeingCreatedOnDemand.Contains(SubsystemClass))
	{
		return nullptr;
	}

	// Opt-in per class. Code also asks for subsystems speculatively and copes with null, so creating one whose
	// Initialize needs UI or its module's startup would turn a harmless miss into a crash. Collections never
	// instantiate abstract or non-authoritative classes.
	if (!SubsystemClass || SubsystemClass->HasAnyClassFlags(CLASS_Abstract) || SubsystemClass->GetAuthoritativeClass() != SubsystemClass ||
		!SubsystemClass->GetDefaultObject<USubsystem>()->SupportsCreationOnDemand())
	{
		return nullptr;
	}

	// ActivateExternalSubsystem adds to every collection of the class's base type; the engine's own collection is the
	// only one of each type in this host, so the checks above cover everything it changes. A class whose
	// ShouldCreateSubsystem declines is asked again on its next lookup.
	// Once the post-init broadcast has started, an OnPostEngineInit binding the subsystem's Initialize adds would run only
	// after the caller has used the subsystem, if at all, so run it now. Bindings already waiting aren't this creation's to run.
	FSimpleMulticastDelegate BoundBefore;
	if (bPostEngineInitBroadcastStarted)
	{
		BoundBefore = MoveTemp(FCoreDelegates::GetOnPostEngineInit());
	}
	ClassesBeingCreatedOnDemand.Push(SubsystemClass);
	FSubsystemCollectionBase::ActivateExternalSubsystem(SubsystemClass);
	ClassesBeingCreatedOnDemand.Pop();
	if (bPostEngineInitBroadcastStarted)
	{
		// Including what those bindings bind, as the broadcast would, and bounded the same way
		constexpr int32 MaxRounds = 64;
		int32 Round = 0;
		FSimpleMulticastDelegate BoundByCreation = MoveTemp(FCoreDelegates::GetOnPostEngineInit());
		for (; BoundByCreation.IsBound(); BoundByCreation = MoveTemp(FCoreDelegates::GetOnPostEngineInit()))
		{
			if (!ensureMsgf(Round++ < MaxRounds, TEXT("OnPostEngineInit bindings made by %s's creation kept binding more; leaving the rest for the next broadcast"), *SubsystemClass->GetName()))
			{
				break;
			}
			BoundByCreation.Broadcast();
		}
		FCoreDelegates::GetOnPostEngineInit() = MoveTemp(BoundBefore);
		// Past the bound, what is still pending runs with the bindings that were waiting, rather than not at all
		if (BoundByCreation.IsBound())
		{
			FCoreDelegates::GetOnPostEngineInit().AddLambda([Pending = MakeShared<FSimpleMulticastDelegate>(MoveTemp(BoundByCreation))]()
			{
				Pending->Broadcast();
			});
		}
	}
	TBaseSubsystem* Subsystem = Collection.template GetSubsystem<TBaseSubsystem>(SubsystemClass);
	if (Subsystem)
	{
		UE_LOGF(LogUnrealConsole, Display, "Created subsystem %ls on first request (its owning module was not started)", *SubsystemClass->GetName());
	}
	return Subsystem;
}
