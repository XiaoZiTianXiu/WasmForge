// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "Containers/Ticker.h"
#include "Input/Reply.h"
#include "Misc/Guid.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AnimGenOfflineRegistry.h"

#define UE_API ANIMGENOFFLINE_API

class UAnimGenOfflineBatchImportSettings;
class UAnimGenOfflinePoseGenerator;
class UAnimGenOfflineGeneratorSection;
class USkeletalMesh;
class UToolMenu;
class UTransBuffer;
class ISequencer;
class SWindow;
struct FTransactionContext;

namespace UE::AnimGenOffline
{
	inline constexpr TCHAR AddCharacterTransactionContext[] = TEXT("AnimGenOffline.AddCharacter");

	class FAnimGenOfflineGenerationManager;
	class FAnimGenOfflineMixerMenuProvider;
	class FAnimGenOfflineSplineBakeHelper;
	class FAnimGenOfflineAnimationCacheManager;
	class FAnimGenOfflineWorkerPool;
	class FAnimGenOfflineRetargetCache;
	class FAnimGenOfflineCharacterCandidateFilter;

	class FAnimGenOfflineModule final : public IModuleInterface
	{
	public:
		//~ Begin IModuleInterface overrides.
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;
		//~ End IModuleInterface overrides.

		UE_API static UAnimGenOfflinePoseGenerator* CreateDefaultPoseGenerator(UObject* Owner);
		UE_API static UAnimGenOfflinePoseGeneratorEditor* GetOrCreatePoseGeneratorEditor(UAnimGenOfflinePoseGenerator* PoseGenerator);
		UE_API static USkeletalMesh* GetUEFNSkeletalMesh();
		UE_API static USkeletalMesh* GetMannySkeletalMesh();

		// Path to the mesh above, for generators that must name their generation mesh from the class
		// default object (see UAnimGenOfflinePoseGenerator::GetGenerationSkeletalMeshPath) and so cannot
		// load it.
		UE_API static FSoftObjectPath GetUEFNSkeletalMeshPath();

		// Get the registry for pose generator editor factories.
		UE_API FAnimGenOfflineRegistry& GetRegistry();

		// Shares saved Blueprint candidate discovery across Add Character dialogs.
		TSharedRef<FAnimGenOfflineCharacterCandidateFilter> GetCharacterCandidateFilter();

		// The value of a registered bool global setting (see FAnimGenOfflineRegistry::RegisterGlobalSetting),
		// or DefaultValue when the module is not loaded or the setting cannot be resolved.
		UE_API static bool GetGlobalSettingBool(FName SettingId, bool bDefaultValue);

		// Set a registered bool global setting and save it to the owning object's config.
		UE_API static void SetGlobalSettingBool(FName SettingId, bool bValue);

		// Track-editor lifecycle hooks for the generator viewport ed-mode. Refcounted: activated on the
		// first registered Sequencer and deactivated when the last one unregisters.
		UE_API static void RegisterSequencerForEdMode(TWeakPtr<ISequencer> InSequencer);
		UE_API static void UnregisterSequencerForEdMode(TWeakPtr<ISequencer> InSequencer);

		// The background generation manager, or null when the module is not loaded. Used by the
		// Generate button to start async jobs and by the section details panel to read progress.
		UE_API static FAnimGenOfflineGenerationManager* GetGenerationManager();
		UE_API static FAnimGenOfflineAnimationCacheManager* GetAnimationCacheManager();

		// The pool of persistent out-of-process inference workers (one per generator worker script), or
		// null when the module is not loaded. Used by the generation manager (async) and by synchronous
		// GenerateFrameData (batch) to run models. Workers launch lazily on their first job.
		UE_API static FAnimGenOfflineWorkerPool* GetWorkerPool();

		// The cache of auto-generated IK Rig and IK Retargeter pairs bridging generation skeletons and the
		// character meshes users bind, or null when the module is not loaded. Building a pair is expensive,
		// so everything that needs a retargeter goes through here rather than characterizing again.
		UE_API static FAnimGenOfflineRetargetCache* GetRetargetCache();

		// Cancel any active job and terminate every pooled worker process, freeing their memory
		// including any loaded model weights. The next generation relaunches its worker. Safe to call
		// when idle. Exposed for generator plugins (the worker classes live in a private header).
		UE_API static void ShutdownWorkerProcess();

		// The per-worker directory holding a worker script's sidecar files. Generator plugins that exchange extra files with
		// their worker, such as a motion correction file, must use it, since every pooled worker gets its own.
		UE_API static FString GetWorkerExchangeDir(const FString& WorkerScriptPath);

		// A directory for large derived data a worker rebuilds on demand, shared by every pooled worker, such as a text encoder
		// cache. Under Intermediate, so it stays out of source control and deleting it just forces a rebuild.
		UE_API static FString GetWorkerDerivedDataDir(const FString& SubDirName);

		// The number of frames one generation request can return, summed over its variations. A longer section is
		// rejected and a request reduces its variations until they fit, so generators can warn about both up front.
		UE_API static int32 GetMaxFramesPerRequest();

		// The 0..1 progress for the section's in-flight async generation, or unset when not generating.
		// OutJobSerial (optional) identifies the job, so pollers can detect a new job between polls.
		UE_API static TOptional<float> GetGenerationProgress(const UAnimGenOfflineGeneratorSection* Section,
		                                                     uint64* OutJobSerial = nullptr);

		// High-level phase for the section's active generation, or empty when it is queued or idle.
		UE_API static FText GetGenerationPhaseText(const UAnimGenOfflineGeneratorSection* Section);

		// Show the modeless Batch Import window, reusing the existing one when it is already open. The
		// module owns the window and its settings so repeated opens reuse the previous configuration.
		UE_API static void OpenBatchImportWindow();

	private:
#if WITH_DEV_AUTOMATION_TESTS
		friend class FAnimGenOfflineTransactionListenerTest;
		friend class FAnimGenOfflinePoseGeneratorMenuTest;
#endif

		// Adds the Sequencer toolbar and viewport Animation menu entries and maps the global command
		// bindings. Runs via UToolMenus::RegisterStartupCallback once the tool menus system is ready.
		void RegisterMenus();

		// Adds the Generate All Animations button and the AnimGenOffline dropdown to the Sequencer main
		// toolbar. The dropdown is always visible, the button only for sequences with generator sections.
		void RegisterSequencerToolbarEntries();

		// Builds the AnimGenOffline toolbar dropdown: the plugin actions, an Options group with the Live Updates toggle
		// plus the non-draw global settings, Editor Preferences, the Pose Generators submenu, and a VRAM footer.
		static void PopulateSequencerToolbarMenu(UToolMenu* InMenu);

		// Builds the Pose Generators submenu of the toolbar dropdown: one submenu per menu the generator
		// plugins registered with the registry, in the registry's display name order.
		static void PopulatePoseGeneratorsMenu(UToolMenu* InMenu);

		// Adds the AnimGenOffline submenu to Animation while Control Rig mode is active, otherwise to Show.
		// The submenu only appears while the open level sequence contains generator sections.
		void RegisterViewportAnimationMenuEntries();

		// Builds the viewport Animation submenu: the shared draw toggles the generators in the open level
		// sequence use.
		static void PopulateViewportAnimationMenu(UToolMenu* InMenu);

		// Batch Import window plumbing, see OpenBatchImportWindow.
		void OpenBatchImportWindowInternal();
		void CloseBatchImportWindow();
		FReply OnStartBatchImport();
		void OnBatchImportWindowClosed(const TSharedRef<SWindow>& Window);

		// Maps the plugin commands into the Level Editor's global command list, so the generate-all chord
		// also fires with viewport focus. Runs alongside the tool menu registration in RegisterMenus.
		void RegisterGlobalCommandBindings();
		void UnregisterGlobalCommandBindings();

		// Release editor object references and shut down workers before UObject teardown.
		// Idempotent, so running before ShutdownModule's own teardown is safe.
		void HandleEnginePreExit();
		void RegisterTransactionListener();
		void UnregisterTransactionListener();
		void RegisterSequencerCustomization();
		void HandleBeforeRedoUndo(const FTransactionContext& TransactionContext);

		// Drain the worker output pipes from inside Slate modal loops, which do not pump the core ticker.
		void HandleModalLoopTick(float DeltaTime);

	private:
		// The generator sequencer track creation handle.
		FDelegateHandle GeneratorTrackCreateEditorHandle;
		FGuid SequencerCustomizationHandle;
		FDelegateHandle SequencerModuleLoadedHandle;
		FDelegateHandle SimpleViewProgressOverlayHandle;

		// The registry for pose generator editor factories.
		FAnimGenOfflineRegistry Registry;
		TSharedPtr<FAnimGenOfflineCharacterCandidateFilter> CharacterCandidateFilter;

		// Number of Sequencers currently registered with the ed-mode. The mode is activated when this
		// transitions 0 -> 1 and deactivated on 1 -> 0.
		int32 EdModeSequencerRefCount = 0;

		// Drives background generation. Created on startup, ticked every frame, shut down on exit.
		TUniquePtr<FAnimGenOfflineGenerationManager> GenerationManager;
		TUniquePtr<FAnimGenOfflineAnimationCacheManager> AnimationCacheManager;

		// The pool of persistent inference workers, shared by the manager and synchronous generation.
		TUniquePtr<FAnimGenOfflineWorkerPool> WorkerPool;

		// Adds Generated Animation sections from an animation mixer layer's add menu while the module is loaded.
		TSharedPtr<FAnimGenOfflineMixerMenuProvider> MixerMenuProvider;

		// Keeps characters on their spline during Sequencer bakes while the module is loaded.
		TSharedPtr<FAnimGenOfflineSplineBakeHelper> SplineBakeHelper;

		// Auto-generated retargeters, keyed by skeletal mesh pair. Created on startup so the cache can root
		// its transient IK assets against garbage collection for as long as the module lives.
		TUniquePtr<FAnimGenOfflineRetargetCache> RetargetCache;

		// Ticker handle that pumps the generation manager on the game thread each frame.
		FTSTicker::FDelegateHandle GenerationTickHandle;

		// Engine exit hook that guarantees the workers die with the editor.
		FDelegateHandle EnginePreExitHandle;
#if WITH_DEV_AUTOMATION_TESTS
		FDelegateHandle TestMemoryCleanupHandle;
		FDelegateHandle TestMemoryStartHandle;
		FDelegateHandle TestSessionCleanupHandle;
		bool bTestMemoryCleanupPending = false;
#endif
		FDelegateHandle PostEngineInitHandle;
		FDelegateHandle BeforeRedoUndoHandle;
		// The transactor the undo hook is bound to. Weak because the module outlives it if the editor ever
		// swaps transactors, and the shutdown unbind would then touch a dead object.
		TWeakObjectPtr<UTransBuffer> TransactionBuffer;

		// Binding of the level viewport TAB menu extension on the Control Rig edit mode.
		FDelegateHandle TabMenuExtensionHandle;

		// Slate modal loop hook that keeps the worker output pipes draining while a modal window is up.
		FDelegateHandle ModalLoopTickHandle;

		// The modeless Batch Import window and the settings object backing it. Created on first open,
		// reused afterwards, and torn down in ShutdownModule so no delegate outlives the module.
		TSharedPtr<SWindow> BatchImportWindow;
		TStrongObjectPtr<UAnimGenOfflineBatchImportSettings> BatchImportSettings;
	};
} // namespace UE::AnimGenOffline

#undef UE_API
