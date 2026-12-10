// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineComponentLocator.h"
#include "MovieSceneObjectBindingID.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineGeneratorChangeReport.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "UObject/ObjectMacros.h"
#include "MovieSceneSection.h"
#include "Curves/KeyHandle.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "StructUtils/InstancedStruct.h"
#include "MovieSceneMixedAnimationTarget.h"
#include "EntitySystem/IMovieSceneEntityProvider.h"
#include "EvaluationVM/EvaluationTask.h"
#include "MovieSceneAnimationMixerTrack.h"

#if WITH_EDITORONLY_DATA
#include "Retargeter/IKRetargeter.h"
#endif

#include "AnimGenOfflineGeneratorSection.generated.h"

enum class EAnimGenOfflineFrameRate : uint8;
class AAnimGenOfflineSplineActor;
class UAnimGenOfflinePoseGenerator;
class UAnimGenOfflineTrajectoryGenerator;
class UAnimGenOfflineGeneratorSection;
class UAnimSequence;
class USkeletalMesh;
class ISequencer;

#define UE_API ANIMGENOFFLINERUNTIME_API

UENUM()
enum class EAnimGenOfflineFrameRate : uint8
{
	FrameRate_15 UMETA(DisplayName = "15 fps"),
	FrameRate_30 UMETA(DisplayName = "30 fps"),
	FrameRate_60 UMETA(DisplayName = "60 fps"),
	FrameRate_120 UMETA(DisplayName = "120 fps")
};

USTRUCT()
struct FAnimGenOfflineGeneratorComponentData
{
	GENERATED_BODY()

	// The animation sequence to sample.
	UPROPERTY()
	TObjectPtr<UAnimSequence> AnimSequence;

	// The start frame of the section.
	UPROPERTY()
	FFrameNumber StartFrame;

	// Animate in place? If set to true it will set the root transform to identity.
	UPROPERTY()
	bool bEvalInPlace = false;

	double MapTimeToSectionSeconds(FFrameTime InPosition, FFrameRate InFrameRate) const;
};

USTRUCT()
struct FAnimGenOfflineGeneratorEvalTask : public FAnimNextEvaluationTask
{
	GENERATED_BODY()

	DECLARE_ANIM_EVALUATION_TASK(FAnimGenOfflineGeneratorEvalTask)

	//~ Begin FAnimNextEvaluationTask overrides. 
	virtual void Execute(UE::UAF::FEvaluationVM& VM) const override;
	//~ End FAnimNextEvaluationTask overrides.

	UPROPERTY(Transient)
	FAnimGenOfflineGeneratorComponentData ComponentData;

	UPROPERTY(Transient)
	float PreviousTime = -1.0f;

	UPROPERTY(Transient)
	float CurrentTime = -1.0f;
};

// One generated variation of a section's animation. A batched generation produces several of
// these at once, so the user can switch between them without regenerating.
USTRUCT()
struct FAnimGenOfflineGeneratedVariation
{
	GENERATED_BODY()

	// The generated frame data of this variation.
	UPROPERTY()
	FAnimGenOfflineFrameData FrameData;

	// Foot contact data mirrored on activation. Positions use the generation skeleton before baking.
	// Async finalize copies the active variation contacts back from the section after retargeting.
	UPROPERTY()
	FAnimGenOfflineFootContactDebugData FootContactDebugData;

	// Generation batch seed. A generator without a seed records zero, indistinguishable from an explicitly requested zero.
	// Together with the batch size and VariationIndex, the seed reproduces the variation.
	UPROPERTY()
	int32 BatchSeed = 0;

	// Index of this variation inside its generation batch.
	UPROPERTY()
	int32 VariationIndex = 0;
};

#if WITH_EDITOR
struct FAnimGenOfflineMainMeshConfigurationState
{
	FMovieSceneObjectBindingID MainMeshBinding;
	FAnimGenOfflineComponentLocator MainMeshLocator;
	FTransform MainMeshToActor = FTransform::Identity;
	uint64 InputEditSerial = 0;
	bool bHasExplicitMainMesh = false;
	bool bMainMeshRequiresBake = false;
	bool bNeedsRegenerate = true;
};
#endif

DECLARE_EVENT_OneParam(UAnimGenOfflineGeneratorSection, FAnimGenOfflineGeneratorSectionOnPostEditProperty, FPropertyChangedEvent&)

UCLASS(MinimalAPI, DisplayName="Generated Animation")
class UAnimGenOfflineGeneratorSection final
	: public UMovieSceneSection
	  , public IMovieSceneEntityProvider
	  , public IMovieSceneAnimationMixerItemInterface
{
	GENERATED_BODY()

public:
	explicit UAnimGenOfflineGeneratorSection(const FObjectInitializer& ObjectInitializer);

	// UObject overrides.
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;

#if WITH_EDITOR
	// Also records the instanced pose generator, whose channels sit on this section's proxy so Sequencer key
	// edits only ever Modify the section. Without it an undo would leave the generator's keys untouched.
	UE_API virtual bool Modify(bool bAlwaysMarkDirty = true) override;

	// Remembers the generator in place when the pose generator property is about to change, so the change can carry its inputs over.
	UE_API virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	UE_API virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;

	// Undo and redo restore target channels and stored pose data together. Old transient key memory would misread restored keys as moved.
	// Reset the key memory from the restored state.
	UE_API virtual void PostEditUndo() override;
#endif
	// ~END UObject overrides.

	//~ Begin UMovieSceneSection overrides.
	virtual EMovieSceneChannelProxyType CacheChannelProxy() override;
	virtual UObject* GetSourceObject() const override;
	virtual float GetTotalWeightValue(FFrameTime InTime) const override;
	UE_API virtual void GetReferencedBindings(TArray<FGuid>& OutBindings) override;
	UE_API virtual void OnBindingIDsUpdated(const TMap<UE::MovieScene::FFixedObjectBindingID, UE::MovieScene::FFixedObjectBindingID>& OldFixedToNewFixedMap,
		FMovieSceneSequenceID LocalSequenceID, TSharedRef<UE::MovieScene::FSharedPlaybackState> SharedPlaybackState) override;
	//~ End UMovieSceneSection overrides.

	//~ Begin IMovieSceneEntityProvider overrides.
	virtual void ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& InParams,
	                              FImportedEntity* OutImportedEntity) override;
	//~ End IMovieSceneEntityProvider overrides.

	//~ Begin IMovieSceneAnimationMixerItemInterface overrides.
	virtual FColor GetMixerItemTint() const override
	{
		return MixerSectionTintColor;
	}

	//~ End IMovieSceneAnimationMixerItemInterface overrides.

	// Tint for this section inside an Animation Mixer track, matching the generator track's RGB.
	// Alpha is 255 because mixer sections draw their tint directly, not blended over the track row.
	static constexpr FColor MixerSectionTintColor = FColor(124, 15, 124);

	UE_API UAnimSequence* GetAnimSequence() const;
	UE_API const FString& GetAnimSequenceCharacterIdentity() const;
	UE_API UMovieScene* GetMovieScene() const;
	UE_API float GetDurationInSeconds() const;
	UE_API bool GetIncludeInBatchExport() const;
	UE_API bool GetExportStartAtOrigin() const;
	UE_API const FSoftObjectPath& GetExportOutputAssetPath() const;
	UE_API const FString& GetOutputAssetPath() const;

	UE_API void SetExportOutputAssetPath(const FSoftObjectPath& InOutputAsset);
	UE_API void SetStartAtOrigin(bool bStartFirstFrameAtOrigin);
	UE_API void SetIncludeInBatchExport(bool bExportAnimEnabled);
	UE_API bool CheckIfCanExportAnimSequence() const;

	UE_API void CreateAnimSequence();

	// Publishes a fully built sequence owned by this section and invalidates cached evaluation entities.
	UE_API void SetAnimSequence(UAnimSequence& InAnimSequence);
	UE_API void SetAnimSequence(UAnimSequence& InAnimSequence, const FString& CharacterIdentity);
#if WITH_EDITOR
	DECLARE_MULTICAST_DELEGATE_OneParam(FAnimationRetired, UAnimSequence*);
	UE_API static FAnimationRetired& OnAnimationRetired();
	UE_API void ClearAnimSequence();
#endif
	UE_API void SetDurationInSeconds(double Duration);

	UE_API FGuid GetBindingGuid() const;

	/** Legacy sections keep actor targeting until explicitly configured. */
	UE_API bool HasExplicitMainMesh() const;
	UE_API bool RequiresMainMeshBake() const;

	UE_API bool OwnsCharacterActor() const;
	UE_API void SetOwnsCharacterActor(bool bInOwnsActor);
	UE_API const FMovieSceneObjectBindingID& GetMainMeshBinding() const;
	UE_API const FAnimGenOfflineComponentLocator& GetMainMeshLocator() const;
	UE_API const FTransform& GetMainMeshToActor() const;
	UE_API void ConfigureMainMesh(const FGuid& ComponentBinding, const FAnimGenOfflineComponentLocator& Locator, const FTransform& ComponentToActor);

private:
	void ApplyMainMeshConfiguration(const FMovieSceneObjectBindingID& ComponentBinding, const FAnimGenOfflineComponentLocator& Locator, const FTransform& ComponentToActor);

	UPROPERTY()
	bool bMainMeshRequiresBake = false;

public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FInstancedStruct CharacterSettings;

	// FrameData mirrors the active variation while Variations contains entries, and switching variations overwrites it.
	// Writers that fill the mutable reference directly own the variation state.
	UE_API void SetFrameData(const FAnimGenOfflineFrameData& NewData);
	UE_API void SetFrameData(FAnimGenOfflineFrameData&& NewData);
	UE_API FAnimGenOfflineFrameData& GetFrameData();
	UE_API const FAnimGenOfflineFrameData& GetFrameData() const;
	UE_API TSoftObjectPtr<UIKRetargeter>& GetRetargeter();
	UE_API TSoftObjectPtr<UIKRetargeter>& GetReverseRetargeter();

	// Stores variations and mirrors frame and contact data. An empty set clears both indices and retains the mirror.
	// Async success stores a batch. Synchronous success, clear, or interactive bake failure clears it. Generation failure keeps it.
	UE_API void SetGeneratedVariations(TArray<FAnimGenOfflineGeneratedVariation> InVariations, int32 InActiveVariationIndex);
	UE_API const TArray<FAnimGenOfflineGeneratedVariation>& GetGeneratedVariations() const;
	UE_API int32 GetNumGeneratedVariations() const;
	UE_API int32 GetActiveVariationIndex() const;

	// Mirror InVariationIndex into the frame and foot contact data. Return false when the index is out of range.
	// The caller owns the transaction and any required animation bake.
	UE_API bool SetActiveVariationIndex(int32 InVariationIndex);

	// Records the baked variation outside undo history so callers can detect when the restored selection needs a bake.
	// Set only after publication. INDEX_NONE means the animation matches no stored variation.
	UE_API void SetBakedVariationIndex(int32 InVariationIndex);
	UE_API int32 GetBakedVariationIndex() const;

	UE_API void ClearGeneratedVariations();
#endif

#if WITH_EDITORONLY_DATA
	// Foot contact debug data from the last generation draws planted foot markers.
	// Stored on the section so it survives generator reinstancing by the details panel.
	UE_API void SetFootContactDebugData(FAnimGenOfflineFootContactDebugData InFootContactDebugData);
	UE_API const FAnimGenOfflineFootContactDebugData& GetFootContactDebugData() const;
	UE_API void ClearFootContactDebugData();

	// Whether the planted foot markers should draw in the viewport for this section.
	UE_API bool ShouldShowFootContacts() const;

	// Whether the retarget debugging overlays should draw in the viewport for this section.
	UE_API bool ShouldShowRetargetDebug() const;

	// Target pose and transform debug data in UE world space survives generator reinstancing and level reload.
	// Drives shared viewport visualization and model constraints.
	UE_API void SetTargetPoseData(FAnimGenOfflineTargetPoseData InData);
	UE_API const FAnimGenOfflineTargetPoseData& GetTargetPoseData() const;
	UE_API void ClearTargetPoseData();

	// Changes whenever the target pose data is stored, cleared or restored by undo, so caches derived from it can tell
	// they are stale. Only compares within one editor session.
	UE_API uint32 GetTargetPoseDataSerial() const;

	// Replaces just the target transform keyframes, leaving the captured pose keyframes in place. Avoids
	// the deep copy of every pose keyframe that reading, editing and writing back the whole struct costs.
	UE_API void SetTargetTransformKeyframes(TArray<FAnimGenOfflineTargetTransformKeyframe>&& InKeyframes);
	UE_API void ClearTargetTransformKeyframes();

	// The stored target transform keyframe at KeyTick, or null when no keyframe holds that tick.
	UE_API const FAnimGenOfflineTargetTransformKeyframe* FindTargetTransformKeyframe(FFrameNumber KeyTick) const;

	// Writes the stored transform of the target transform keyframe at KeyTick, for viewport gizmo edits.
	// Returns false when no keyframe holds that tick. The caller is responsible for Modify().
	UE_API bool SetTargetTransformKeyframe(FFrameNumber KeyTick, const FTransform& NewTransform);

	// Flags the target pose key at KeyTick for recapture on the next reconcile. Used when the user
	// reposes the character at that key, other keys keep their captured pose. Returns true when newly added.
	UE_API bool MarkTargetPoseTickForRecapture(FFrameNumber KeyTick);
	UE_API bool IsTargetPoseTickPendingRecapture(FFrameNumber KeyTick) const;

	// Keys each target channel held at the last reconcile, tick by stable key handle, keyed by channel
	// role. Lets the reconcile tell a moved key (migrate its pose) from a created one (capture fresh).
	UE_API TMap<uint8, TMap<FKeyHandle, int32>>& GetReconciledTargetChannelKeys();

	// Records the character mesh used by the animation so a mesh swap in Sequencer can be detected.
	// Also records that the bake includes retargeter IK.
	UE_API void SetRetargetedCharacterMesh(USkeletalMesh* Mesh);
	UE_API const TSoftObjectPtr<USkeletalMesh>& GetRetargetedCharacterMesh() const;

	// Whether the current bake ran retargeter IK. Every new bake records true.
	// A false stored stamp marks existing output for regeneration when the bake stamp is checked.
	UE_API bool GetRetargetedWithIK() const;
	UE_API void MarkRetargetedWithIK();
#endif

	UE_API static UObject* ResolveSkeletalMeshComponentBinding(UObject* InObject);

#if WITH_EDITOR
	// The plain assignment, which carries nothing over from the generator it replaces. See SwitchPoseGenerator.
	UE_API void SetPoseGenerator(UAnimGenOfflinePoseGenerator* InGenerator, bool bTriggerPropertyChangedEvent = true);

	// Replaces the pose generator as the class picker of the details panel does and carries over what the new one supports.
	// The caller owns the transaction.
	UE_API void SwitchPoseGenerator(UAnimGenOfflinePoseGenerator* NewGenerator);

	// What the last pose generator switch carried over and dropped. Not saved.
	UE_API const FAnimGenOfflineGeneratorChangeReport& GetLastGeneratorChangeReport() const;

	// The anim description a switch to no pose generator holds for the next generator that takes one: whether there is one, its text
	// and its keys. The next switch to a generator carries it over or drops it and the hold ends.
	UE_API bool HasHeldAnimDescription() const;
	UE_API const FString& GetHeldAnimDescriptionText() const;
	UE_API int32 GetNumHeldAnimDescriptionKeys() const;

	// Whether the keys of the single transform track of the character over the section were written by a generation that moved the
	// actor, so they are no path a user authored. Set when a generation keys them, cleared when they are removed.
	UE_API bool GetActorTransformKeysFromGeneration() const;
	UE_API void SetActorTransformKeysFromGeneration(bool bFromGeneration);

	// Removes the pose target keys and their stored poses and adds them to the switch report. Target transforms stay.
	UE_API void DropPoseTargets(EAnimGenOfflineGeneratorChangeDropReason Reason);
	UE_API void SetTrajectoryGenerator(UAnimGenOfflineTrajectoryGenerator* InGenerator, bool bTriggerPropertyChangedEvent = true);
	UE_API UAnimGenOfflinePoseGenerator* GetPoseGenerator() const;
	UE_API UAnimGenOfflineTrajectoryGenerator* GetTrajectoryGenerator() const;
	UE_API void SetSourceCharacterFavoriteId(FName InFavoriteId);
	UE_API FName GetSourceCharacterFavoriteId() const;

	// Whether to automatically regenerate this section in the background when its inputs change. Only
	// meaningful for pose generators that support background generation.
	bool GetAutoGenerateOnChange() const
	{
		return bAutoGenerateOnChange;
	}

	void SetAutoGenerateOnChange(bool bEnabled)
	{
		Modify();
		bAutoGenerateOnChange = bEnabled;
	}

	// Whether an input edit outdated the generated animation, so the section needs a regenerate.
	// New sections start outdated, and a successful generation clears it until the next edit.
	bool GetNeedsRegenerate() const
	{
		return bNeedsRegenerate;
	}

	// Deliberately no Modify(): the EdMode arms the flag outside transactions. A caller inside a transaction
	// modifies the section first, so undo restores the previous value.
	UE_API void SetNeedsRegenerate(bool bInNeedsRegenerate);
	// Captures mesh selection and generation validity for a synchronous editor operation that may fail.
	UE_API FAnimGenOfflineMainMeshConfigurationState CaptureMainMeshConfiguration() const;
	// Restores a captured state within the same operation and refreshes derived generation diagnostics.
	UE_API void RestoreMainMeshConfiguration(const FAnimGenOfflineMainMeshConfigurationState& State);

	// Rebuild cached diagnostics after input edits. Does not change transaction or regeneration state.
	UE_API void UpdateGenerationWarnings();
	UE_API TConstArrayView<FAnimGenOfflineGenerationWarning> GetGenerationWarnings() const;
	UE_API const FText& GetGenerationWarningText() const;

	// The messages of the cached warnings that name the given channel, one per line. Empty when no warning names it.
	UE_API FText GetChannelWarningText(FName ChannelName) const;

	// Whether a cached warning with a message names the given channel. Builds no text, so a widget can poll it every frame.
	UE_API bool HasChannelWarning(FName ChannelName) const;
	UE_API bool CanGenerateAnimation() const;

	// Monotonic count of input edits, so an async generation can detect an edit that arrived after its
	// inputs were gathered and keep the outdated marking instead of clearing it.
	uint64 GetInputEditSerial() const
	{
		return InputEditSerial;
	}

	UE_API FAnimGenOfflineGeneratorSectionOnPostEditProperty& OnPostEditChangeProperty();
	UE_API static FName GetPoseGeneratorPropertyName();
	UE_API static FName GetTrajectoryGeneratorPropertyName();
	UE_API static FName GetRetargeterPropertyName();
	UE_API static FName GetReverseRetargeterPropertyName();
	UE_API static FName GetOutputAssetPropertyName();
	UE_API static FName GetIncludeInBatchExportPropertyName();
	UE_API static FName GetStartAtOriginPropertyName();
	UE_API static FName GetShowFootContactsPropertyName();
	UE_API static FName GetShowRetargetDebugPropertyName();
#endif

private:
#if WITH_EDITORONLY_DATA
	// The generator to use, which is the algorithm used to generate animation.
	UPROPERTY(EditAnywhere, Instanced, NoClear, Category = "Animation Generation")
	TObjectPtr<UAnimGenOfflinePoseGenerator> PoseGenerator;

	// The trajectory generator to use when running the "Generate Trajectory" context menu action.
	UPROPERTY(EditAnywhere, Instanced, Category = "Animation Generation")
	TObjectPtr<UAnimGenOfflineTrajectoryGenerator> TrajectoryGenerator;

	// Retargets generated animation from the pose generator skeleton onto the character.
	// Leave empty to generate a retargeter automatically from the two skeletal meshes.
	UPROPERTY(EditAnywhere, Category = "Animation Generation", meta = (DisplayName = "Forward Retargeter"))
	TSoftObjectPtr<UIKRetargeter> Retargeter;

	// Retargets authored poses and effectors from the character onto the pose generator skeleton for model constraints.
	// Leave empty to generate a retargeter automatically.
	UPROPERTY(EditAnywhere, Category = "Animation Generation")
	TSoftObjectPtr<UIKRetargeter> ReverseRetargeter;

	// The generated frame data.
	UPROPERTY()
	FAnimGenOfflineFrameData FrameData; // TODO: make this one skip serialization during transactions, as well as the UAnimSequence.

	// Last generation batch. Selection mirrors frame and contact data onto the section. Baking can update the section contacts.
	// Synchronous success, clear, or interactive bake failure clears it. Generation failure preserves it.

	// TODO: Each variation stores full frame data. Exclude these copies from transaction serialization to limit undo buffer size.
	UPROPERTY()
	TArray<FAnimGenOfflineGeneratedVariation> Variations;

	// Index of the variation mirrored into FrameData, clamped to the entries in Variations.
	UPROPERTY()
	int32 ActiveVariationIndex = 0;

	// Index baked into the animation, or INDEX_NONE when no entry matches. Meaningful only while Variations contains entries.
	// Excluded from transactions so restored selection can detect a mismatch and request another bake.
	UPROPERTY(NonTransactional)
	int32 BakedVariationIndex = 0;

	FAnimGenOfflineGeneratorSectionOnPostEditProperty PostEditPropertyDelegate;

	// Identifies the favorite used to create this character so editor workflows can restore its selection.
	UPROPERTY()
	FName SourceCharacterFavoriteId;
#endif

	// Should we export the animation for this section during batch export?
	UPROPERTY(EditAnywhere, Category = "Animation Export")
	bool bIncludeInBatchExport = true;

	// Should we start the animation's first frame at the origin?
	// If disabled, this will keep it in world space.
	UPROPERTY(EditAnywhere, Category = "Animation Export", meta=(EditCondition = "bIncludeInBatchExport"))
	bool bStartAtOrigin = true;

	// The asset name of the animation sequence we export.
	// If left empty, a name will automatically be generated.
	UPROPERTY(EditAnywhere, Category = "Animation Export", meta=(EditCondition = "bIncludeInBatchExport"))
	FSoftObjectPath OutputAsset;

	// The output asset path. This is needed as if we only use the OutputAsset FSoftObjectPath then we get an error when the
	// asset doesn't exist yet during asset validation when saving.
	UPROPERTY()
	FString OutputAssetPath;

	UPROPERTY()
	bool bHasExplicitMainMesh = false;

	UPROPERTY()
	bool bOwnsCharacterActor = true;

	UPROPERTY()
	FMovieSceneObjectBindingID MainMeshBinding;

	UPROPERTY()
	FAnimGenOfflineComponentLocator MainMeshLocator;

	UPROPERTY()
	FTransform MainMeshToActor = FTransform::Identity;

	// The animation mixer animation target.
	UPROPERTY(EditAnywhere, Category = "Animation Mixer")
	TInstancedStruct<FMovieSceneMixedAnimationTarget> MixedAnimationTarget;

	// The priority inside the Animation Mixer.
	UPROPERTY(EditAnywhere, Category = "Animation Mixer")
	int32 MixedAnimationPriority = 0;

	// The generated animation cache is saved with the section but not retained by undo history.
	UPROPERTY(NonTransactional)
	TObjectPtr<UAnimSequence> AnimSequence;

	UPROPERTY(NonTransactional)
	FString AnimSequenceCharacterIdentity;

	// The weight channel.
	UPROPERTY()
	FMovieSceneFloatChannel Weight;

#if WITH_EDITORONLY_DATA
	// Draw the planted foot contact markers in the viewport after a generation.
	UPROPERTY(EditAnywhere, Category = "Animation Generation")
	bool bShowFootContacts = true;

	// Draws submitted constraints and generated poses on the generation skeleton before retargeting. Disabled by default.
	// Building the overlay runs the retargeter over every target pose keyframe.
	UPROPERTY(EditAnywhere, Category = "Animation Generation")
	bool bShowRetargetDebug = false;

	// Enables automatic background regeneration after input changes. Enabled by default for generators supporting async generation.
	// The details toggle and editor mode trigger are available only when SupportsAsyncGeneration returns true.
	UPROPERTY()
	bool bAutoGenerateOnChange = true;

	// Marks outdated output for timeline borders and batch generation. See GetNeedsRegenerate.
	// Transacted with the generated animation, so undo and redo of a generation restore whether that animation is outdated.
	UPROPERTY()
	bool bNeedsRegenerate = true;

	// Bumped each time an input edit arms bNeedsRegenerate (see GetInputEditSerial). Deliberately not
	// a UPROPERTY: the count only compares snapshots within one editor session.
	uint64 InputEditSerial = 0;

	TArray<FAnimGenOfflineGenerationWarning> GenerationWarnings;
	FText GenerationWarningText;
	bool bGenerationBlocked = false;

	// Foot contact debug data from the last generation. Editor visualization only, so it is
	// stripped from cooked builds automatically as editor only data.
	UPROPERTY()
	FAnimGenOfflineFootContactDebugData FootContactDebugData;

	// Target pose and target transform data (UE world space). Editor visualization and constraint
	// source, stripped from cooked builds as editor only data.
	UPROPERTY()
	FAnimGenOfflineTargetPoseData TargetPoseData;

	// Bumped on every change to TargetPoseData (see GetTargetPoseDataSerial). Deliberately not a UPROPERTY.
	uint32 TargetPoseDataSerial = 0;

	// Character mesh the anim sequence currently holds animation for, recorded every time frame data is
	// applied. Null until the first generation. Soft so a mesh dropped from the level does not stay loaded.
	UPROPERTY()
	TSoftObjectPtr<USkeletalMesh> RetargetedCharacterMesh;

	// Whether the animation was baked with retargeter IK, recorded alongside the character mesh.
	// Every new bake records true. A false stored stamp requires regeneration.
	UPROPERTY()
	bool bRetargetedWithIK = false;

	// See GetReconciledTargetChannelKeys. Deliberately not a UPROPERTY: after a reload every stored key
	// counts as known again, so captured poses are never invalidated by restarting the editor.
	TMap<uint8, TMap<FKeyHandle, int32>> ReconciledTargetChannelKeys;

	// The generator a pending property change replaces. Only set between the pre and the post change notification.
	TWeakObjectPtr<UAnimGenOfflinePoseGenerator> PoseGeneratorBeforeChange;
	bool bHasPoseGeneratorBeforeChange = false;

	// True while SwitchPoseGenerator assigns the new generator, so that assignment keeps the remembered generator.
	bool bSwitchingPoseGenerator = false;

	FAnimGenOfflineGeneratorChangeReport LastGeneratorSwitchReport;

	// See HasHeldAnimDescription. Saved and transacted with the section, so undo and a reload keep what a switch to no generator held.
	UPROPERTY()
	bool bHasHeldAnimDescription = false;

	UPROPERTY()
	FString HeldAnimDescriptionText;

	UPROPERTY()
	FMovieSceneStringChannel HeldAnimDescriptionKeys;

	// The section start when the keys were held, so they move with the section when it moved meanwhile.
	UPROPERTY()
	FFrameNumber HeldAnimDescriptionStart;

	// See GetActorTransformKeysFromGeneration. Saved and transacted, so undo and a reload keep where the keys came from.
	UPROPERTY()
	bool bActorTransformKeysFromGeneration = false;
#endif

#if WITH_EDITOR
	// Carries the inputs of the remembered generator over to the current one and writes the switch report.
	void CarryOverFromPreviousPoseGenerator();

	void ClearHeldAnimDescription();
#endif
};

#undef UE_API
