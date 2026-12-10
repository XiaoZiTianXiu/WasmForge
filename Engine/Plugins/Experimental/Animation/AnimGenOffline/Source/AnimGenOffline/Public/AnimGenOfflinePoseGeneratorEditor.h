// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Misc/FrameRate.h"
#include "AnimGenOfflinePoseGeneratorEditor.generated.h"

#define UE_API ANIMGENOFFLINE_API

struct FAnimGenOfflineFrameData;
struct FAnimGenOfflineFootContactDebugData;
struct FReferenceSkeleton;
struct FAnimGenOfflineInferenceInput;
struct FAnimGenOfflineInferenceOutput;
struct FAnimGenOfflineCancelToken;
struct FAnimGenOfflineProgressSink;
class UAnimGenOfflinePoseGenerator;
class UAnimGenOfflineGeneratorSection;
class UMovieScene;
class UAnimSequence;
class UIKRetargeter;
class USkeletalMesh;
class FSceneView;
class FViewport;
class ISequencer;
class IDetailCategoryBuilder;
class FJsonObject;
class FMenuBuilder;
struct FDebugDrawer;

namespace UE::AnimGenOffline
{
	// The step a generation is in, in terms that hold for every generator. Status readers such as scripts report it.
	enum class EAnimGenOfflineGenerationStage : uint8
	{
		Idle,
		Queued,
		StartingWorker,
		Downloading,
		LoadingModel,
		EncodingText,
		Generating,
		Retargeting,
		Baking,

		// The worker reports a phase of its generator that the generator did not map to one of the stages above.
		Preparing
	};

	// The stage as lower case text with underscores, such as loading_model, which is how status JSON reports it.
	ANIMGENOFFLINE_API const TCHAR* LexToString(EAnimGenOfflineGenerationStage Stage);

	enum class EAnimGenOfflineRetargetPreparationResult : uint8;
	struct FAnimGenOfflineRetargetTaskContext;
	struct FAnimGenOfflineActorTabMenuContext;
}

/**
 * Base class for editor-side functionality of UAnimGenOfflinePoseGenerator classes.
 * New generator types derive from this to provide editor-specific functionality.
 */
UCLASS(Abstract, MinimalAPI)
class UAnimGenOfflinePoseGeneratorEditor : public UObject
{
	GENERATED_BODY()

public:
	/** Get the runtime pose generator this editor is associated with. */
	UE_API UAnimGenOfflinePoseGenerator* GetPoseGenerator() const;

	/** Set the runtime pose generator this editor is associated with. */
	UE_API void SetPoseGenerator(UAnimGenOfflinePoseGenerator* InPoseGenerator);

	/** Initialize the pose generator. */
	UE_API virtual void Init();

	/**
	 * Skeletal mesh used to visualize the generated animation. Return one using the model's skeleton.
	 * Can return a pre-existing mesh like FAnimGenOfflineModule::GetUEFNSkeletalMesh or GetMannySkeletalMesh.
	 */
	UE_API virtual USkeletalMesh* GetGenerationSkeletalMesh() const;

	/** Render debug visualization. Draw through the supplied FDebugDrawer using UDrawDebugLibrary. */
	UE_API virtual void Render(const FSceneView* View, const FViewport* Viewport, const FDebugDrawer& Drawer);

	/**
	 * Add generator-specific foot-contact rows next to the shared "Show Foot Contacts" toggle.
	 * Gate row enabled state on Section.ShouldShowFootContacts(). Base does nothing.
	 */
	UE_API virtual void CustomizeFootContactDetails(IDetailCategoryBuilder& Category, UAnimGenOfflineGeneratorSection& Section);

	/**
	 * Global settings to show for this generator, by ID (see FAnimGenOfflineRegistry::RegisterGlobalSetting). The
	 * base appends the draw toggles, which show in the viewport Animation menu, others show in the Sequencer dropdown.
	 */
	UE_API virtual void GetGlobalSettingIds(TArray<FName>& OutSettingIds) const;

	/**
	 * Add generator-specific entries to the level viewport TAB menu's AnimGenOffline section, below the shared ones.
	 * Called once per editor class with its sections in Context.Sections, so act on those, not GetPoseGenerator().
	 */
	UE_API virtual void ExtendActorTabMenu(FMenuBuilder& MenuBuilder, const UE::AnimGenOffline::FAnimGenOfflineActorTabMenuContext& Context);

	/**
	 * Editor mode notification that the selected section changed. NewSection is null when none is selected.
	 * InSequencer is valid only when NewSection is set. Override to drive selection-gated behavior.
	 */
	UE_API virtual void OnActiveSectionChanged(UAnimGenOfflineGeneratorSection* NewSection,
	                                           TWeakPtr<ISequencer> InSequencer);

	/** Generate animation data. Returns true on success. */
	UE_API virtual bool Generate(ISequencer& Sequencer);

	/**
	 * Resolve and validate the skeletal mesh whose skeleton the model generates against. Returns null
	 * (and logs) when the section, its skeletal mesh component, mesh, or skeleton cannot be found.
	 * Shared by the synchronous Generate() and the asynchronous generation manager.
	 */
	UE_API USkeletalMesh* ResolveGenerationMesh(ISequencer& Sequencer) const;

	// Builds a compressed replacement from the current frame data for the owning Sequencer's character.
	// Publishes only on success and leaves the previous animation unchanged on failure.
	UE_API bool ApplyFrameDataToAnimSequence(UAnimGenOfflineGeneratorSection& Section,
	                                         USkeletalMesh* GenerationMesh,
	                                         ISequencer& Sequencer,
	                                         bool bApplyTrajectoryToActor = true) const;

	/** Move FrameData into an isolated retarget context without changing the section animation. */
	UE_API UE::AnimGenOffline::EAnimGenOfflineRetargetPreparationResult PrepareFrameDataRetargetTask(
		UAnimGenOfflineGeneratorSection& Section,
		ISequencer& Sequencer,
		FAnimGenOfflineFrameData& FrameData,
		const FAnimGenOfflineFootContactDebugData& FootContactData,
		TSharedPtr<UE::AnimGenOffline::FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>& OutContext,
		FText& OutError) const;

	/** Builds and publishes a compressed replacement on the game thread, preserving the previous animation on failure. */
	UE_API bool CommitFrameDataRetargetTask(
		UAnimGenOfflineGeneratorSection& Section,
		ISequencer& Sequencer,
		const UE::AnimGenOffline::FAnimGenOfflineRetargetTaskContext& Context,
		bool bApplyTrajectoryToActor = true) const;

	/** Update the bounding box for this generator. */
	UE_API virtual void UpdateBounds(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer);

	/**
	 * Generate frame data for the animation. Returns 0 on success, else a plugin-defined error code.
	 * Generate() forwards the code to PostGenerate() so subclasses can react to failure modes.
	 * Async-capable generators do not override this. The base runs their three phases inline here.
	 */
	UE_API virtual int32 GenerateFrameData(UAnimGenOfflineGeneratorSection& Section,
	                                       const FReferenceSkeleton& RefSkeleton,
	                                       ISequencer& Sequencer,
	                                       FAnimGenOfflineFrameData& OutFrameData);

	/**
	 * True when this generator supports asynchronous background generation via the GatherInputs,
	 * out-of-process worker inference (GetInferenceWorkerConfig) and FinalizeFrameData phase split.
	 * Synchronous generators return false and keep overriding GenerateFrameData. The default is false.
	 */
	UE_API virtual bool SupportsAsyncGeneration() const;

	/**
	 * Pre-flight check before a generation job gathers its inputs. Return false to cancel the job
	 * silently, without the generic failure notification. Interactive jobs may prompt the user here.
	 * Non-interactive (background auto-regenerate) jobs must not show any UI. Base returns true.
	 */
	UE_API virtual bool CanStartGeneration(bool bInteractive);

	/**
	 * Phase 1, game thread. Sample the Sequencer and pack the inference inputs into plain data.
	 * Returns false and logs on failure. Only async generators implement this.
	 * bCanReuseTrajectory is true when no trajectory-affecting edit happened since the previous gather,
	 * so implementations may skip resampling their whole-section trajectory buffers as an optimization.
	 */
	UE_API virtual bool GatherInputs(UAnimGenOfflineGeneratorSection& Section,
	                                 const FReferenceSkeleton& RefSkeleton,
	                                 ISequencer& Sequencer,
	                                 FAnimGenOfflineInferenceInput& OutInput,
	                                 bool bCanReuseTrajectory);

	/**
	 * For async generators: the Python worker script that serves inference out-of-process, plus the
	 * extra sys.path entries it needs (the generator's Content/Python and any bundled site-packages).
	 * Only async generators implement this.
	 */
	UE_API virtual void GetInferenceWorkerConfig(FString& OutWorkerScriptPath, TArray<FString>& OutExtraPythonPaths) const;

	/**
	 * Phase 3, game thread. Convert the inference output into frame data. Returns 0 on success or a
	 * plugin-defined error code. Only async generators implement this.
	 */
	UE_API virtual int32 FinalizeFrameData(UAnimGenOfflineGeneratorSection& Section,
	                                       const FReferenceSkeleton& RefSkeleton,
	                                       const FAnimGenOfflineInferenceInput& Input,
	                                       const FAnimGenOfflineInferenceOutput& Output,
	                                       FAnimGenOfflineFrameData& OutFrameData);

	/** Ticked on the game thread while the inference job of this generator runs in the worker process. Override to service worker
	 * side requests that need the editor process, such as a native motion correction. Base does nothing. */
	UE_API virtual void TickInference();

	/**
	 * Called on the game thread when the worker reports an inference error, with whatever output it
	 * managed to produce (typically just ResultCode and ErrorMessage). Return true when the error was
	 * surfaced to the user, which suppresses the generic failure toast. Base returns false.
	 */
	UE_API virtual bool HandleGenerationError(const FAnimGenOfflineInferenceOutput& Output);

	/**
	 * Short status header for a generator-defined worker status code, shown live in the status
	 * notification while the job runs (for example "Downloading model weights"). The code set is owned
	 * by the generator: its worker script writes any int32 it likes (0 = no special phase) and this
	 * translates it. Return empty text to fall back to the generic generating header. Base returns
	 * empty text for every code.
	 */
	UE_API virtual FText GetStatusText(int32 StatusCode) const;

	/**
	 * High-level phase shown while this generator runs. StatusCode is the current generator-defined
	 * worker status, with zero representing normal animation generation.
	 */
	UE_API virtual FText GetGenerationPhaseText(int32 StatusCode) const;

	/** The stage a worker status code of this generator stands for, so status readers need not know the generator.
	 * Base returns Generating for zero and Preparing for every other code. Override it to map the codes of the worker script. */
	UE_API virtual UE::AnimGenOffline::EAnimGenOfflineGenerationStage GetGenerationStage(int32 StatusCode) const;

	/**
	 * Longer explanation for a worker status code, logged once per session when the code first
	 * surfaces (for example describing a one-time multi-gigabyte download). Return empty text
	 * for codes that need no explanation. Base returns empty text for every code.
	 */
	UE_API virtual FText GetStatusNotificationText(int32 StatusCode) const;

	/**
	 * True when the worker status code should surface as a live editor notification while the job
	 * runs, so download and load progress stays visible during the long phases. The base class
	 * opts out of everything; generators opt in their downloading and loading codes.
	 */
	UE_API virtual bool ShouldShowStatusAsNotification(int32 StatusCode) const;

	/**
	 * Title of the live status notification while the worker downloads or loads models. Stays fixed
	 * across every load phase, with GetStatusText() supplying the changing one-line status under it.
	 */
	UE_API virtual FText GetLoadPhaseNotificationTitle() const;

	/**
	 * Called by Generate() right after GenerateFrameData() with the code it returned.
	 * Override to react to success (0) or plugin-defined failure codes. Base does nothing.
	 */
	UE_API virtual void PostGenerate(int32 ReturnCode);

	/** Get a description for the generator section. */
	UE_API virtual FText GetGeneratorSectionDescription() const;

	/**
	 * User facing name of the generator, taken from the runtime generator class display name.
	 * Set DisplayName on the runtime generator UCLASS to control this.
	 */
	UE_API virtual FText GetGeneratorDisplayName() const;

	// Facts the generator reports about itself for the generation report of scripts, such as the device of its model, as JSON fields.
	// Returns false to report none, as the base class does. Facts come from their owner, never from memory numbers.
	UE_API virtual bool AddGenerationReportFacts(FJsonObject& OutFacts) const;

	// True when a Python bridge return code means success. The convention is 0 = success.
	static bool IsPythonSuccess(int32 ReturnCode)
	{
		return ReturnCode == 0;
	}

protected:
	// Shared GenerateFrameData preamble. Resolves the owning MovieScene, validates the section
	// duration, and computes the frame count at ModelFrameRate. Returns false and logs on failure.
	UE_API bool PrepareGeneration(const UAnimGenOfflineGeneratorSection& Section, FFrameRate ModelFrameRate,
	                              const UMovieScene*& OutMovieScene, int32& OutNumFrames) const;

	/** The runtime pose generator this editor is associated with. */
	UPROPERTY()
	TObjectPtr<UAnimGenOfflinePoseGenerator> PoseGenerator;
};

#undef UE_API
