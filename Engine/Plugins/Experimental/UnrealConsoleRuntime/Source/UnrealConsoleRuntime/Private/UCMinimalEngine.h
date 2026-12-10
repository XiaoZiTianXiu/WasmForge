// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor/EditorEngine.h"
#include "UObject/ObjectMacros.h"

#include "UCMinimalEngine.generated.h"

class FObjectPreSaveContext;
class IEngineLoop;

/**
 * An engine that exists without being initialized.
 *
 * The curated headless boot never runs FEngineLoop, so it has no engine object, and code that
 * dereferences GEngine or GEditor unconditionally faults. Many of those sites want the object
 * rather than anything it configures - the level-instance editor module, for instance, only
 * asserts that GEditor is set. This class supplies that object at a fraction of UEngine::Init,
 * which would otherwise bring up rendering, audio, HMD, analytics, the asset manager and the
 * special-material set, and hard-fail on LoadModuleChecked calls this host's module set cannot
 * satisfy.
 *
 * Derived from UEditorEngine so the host can assign both GEngine and GEditor, matching what the
 * commandlet path already does in HandleCommandletExecution - which likewise leaves GUnrealEd
 * null. Not UGameEngine: its Init unconditionally builds a UGameInstance, which creates a world
 * context and a placeholder UWorld before any map is loaded, then a viewport client, a window
 * and a local player.
 *
 * Construct it, assign the globals, Init() it, and call PreExit() at shutdown - Init roots the
 * object itself, and PreExit deliberately does not unroot it or the world it made.
 */
UCLASS(transient)
class UUnrealConsoleMinimalEngine : public UEditorEngine
{
	GENERATED_BODY()

public:

	UUnrealConsoleMinimalEngine(const FObjectInitializer& ObjectInitializer);

	/**
	 * Call right before broadcasting OnPostEngineInit. From then on, a subsystem created on demand has the OnPostEngineInit
	 * bindings its Initialize adds run before the lookup returns, since the broadcast would only reach them after the
	 * listener that asked for the subsystem has used it.
	 */
	void BeginPostEngineInitBroadcast()
	{
		bPostEngineInitBroadcastStarted = true;
	}

	//~ Begin UEngine Interface

	/**
	 * Does not call Super. Brings up the UnrealEd editor providers, the engine-loop back pointer, the engine's typed
	 * elements, FURL statics, the rendering CVar cache, the root-set entry, the engine and editor subsystem collections,
	 * an EWorldType::Editor world context holding a rooted, uninitialized UWorld, a core ticker that services that
	 * world's level instances, and the first-save hook that loads WorldPartitionEditor. Sets GIsRunning.
	 *
	 * Note the global side effects: this registers a world context on the engine and overwrites GWorld,
	 * because the editor scripting path reads both, and registers the editor providers, because
	 * Engine-module code such as ULevelInstanceSubsystem's edit path reaches the editor through them.
	 */
	virtual void Init(IEngineLoop* InEngineLoop) override;

	/**
	 * Does not call Super. Flushes async loading, broadcasts OnEditorPreExit and OnEnginePreExit, removes the
	 * level-instance ticker and the first-save hook, cleans up the editor world, tears down both subsystem collections,
	 * and unregisters the editor providers. Must run before the exit purge.
	 *
	 * Not a full reversal of Init, by design: the engine object and the editor world stay rooted, the
	 * world context stays registered and GWorld keeps pointing at it, because the stock engine leaves
	 * all of that standing through module shutdown and modules unloading afterwards still expect it.
	 * The exit purge is what finally frees them.
	 */
	virtual void PreExit() override;

	/**
	 * This host has no frame loop, so there is nothing to advance, and UEditorEngine::Tick drives
	 * a great deal the host never sets up. The one piece of it a consumer waits on - level-instance
	 * streaming - is serviced from the core ticker instead (see Init).
	 */
	virtual void Tick(float DeltaSeconds, bool bIdleMode) override;

	/**
	 * UE59: brush components ask this when they create their scene proxies. UEditorEngine asks the level editor's mode
	 * tools outside a commandlet, and this host never starts the level editor, so rendering a level with brushes (volumes
	 * included) from an MCP tool ensured. Answers as UEditorEngine does in a commandlet: no brush wireframes, as in a
	 * game view.
	 */
	virtual bool ShouldDrawBrushWireframe(AActor* InActor) override;

	//~ End UEngine Interface

	/**
	 * Loads the special materials, engine textures and classes that UEngine::Init would have, which the renderer reads
	 * from the engine. Called by the rendering bring-up, so a session that never renders does not load them.
	 */
	void InitializeObjectReferencesForRendering();

protected:

	/**
	 * Subsystems on first ask. The collections only create subsystems whose owning module has started, and this host
	 * starts few modules, so a subsystem class can be registered (its module is linked by something that was loaded)
	 * without an instance. On the first lookup that misses, if the class opts in (USubsystem::SupportsCreationOnDemand),
	 * create a real instance in place - its Initialize runs as usual - rather than return null.
	 */
	virtual UEngineSubsystem* HandleMissingEngineSubsystem(UClass* SubsystemClass) const override;
	virtual UEditorSubsystem* HandleMissingEditorSubsystem(UClass* SubsystemClass) const override;

private:

	/** Services the editor world's level-instance load and unload queue, which UWorld::Tick drives in a normal editor */
	void TickEditorWorldLevelInstances();

	/** OnObjectPreSave handler that loads WorldPartitionEditor on the first world or actor save, CDOs included */
	void LoadWorldPartitionEditorOnFirstLevelSave(UObject* InObject, FObjectPreSaveContext InSaveContext);

	/**
	 * Activates SubsystemClass in every collection of its type and returns its instance in Collection, the one being
	 * looked up in. Returns nullptr if the class doesn't opt in, if this isn't a safe point to create it, or if it
	 * declined (ShouldCreateSubsystem).
	 */
	template <typename TBaseSubsystem>
	TBaseSubsystem* CreateSubsystemOnDemand(UClass* SubsystemClass, const FObjectSubsystemCollection<TBaseSubsystem>& Collection) const;

	/** Classes CreateSubsystemOnDemand is activating, innermost last; game thread only */
	mutable TArray<const UClass*, TInlineAllocator<2>> ClassesBeingCreatedOnDemand;

	/** Set as PreExit starts; no subsystem is created on demand after that */
	bool bSubsystemsShuttingDown = false;

	/** Set by BeginPostEngineInitBroadcast */
	bool bPostEngineInitBroadcastStarted = false;

	/** Core-ticker registration for TickEditorWorldLevelInstances, from Init to PreExit */
	FTSTicker::FDelegateHandle LevelInstanceTickHandle;

	/** OnObjectPreSave binding for LoadWorldPartitionEditorOnFirstLevelSave, from Init to the first level save or PreExit */
	FDelegateHandle WorldPartitionEditorPreSaveHandle;
};
