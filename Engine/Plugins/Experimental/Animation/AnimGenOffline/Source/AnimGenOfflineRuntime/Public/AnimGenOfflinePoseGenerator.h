// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "Misc/FrameRate.h"
#include "AnimGenOfflineAnimDescription.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflinePoseGenerator.generated.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

class UAnimGenOfflineGeneratorSection;
class UMovieScene;
struct FMovieSceneChannelProxyData;
struct FMovieSceneAudioTriggerChannel;
struct FMovieSceneStringChannel;

struct FAnimGenOfflinePoseTargetChannel
{
	FName Id;
	FMovieSceneAudioTriggerChannel* Channel = nullptr;
};

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineGeneratorSectionEditor;
	class FAnimGenOfflineRegistry;

	// Create an instance of the most-derived (leaf) class of T, useful for classes defined in Python.
	// Note: if multiple leaf classes exist at the same level, the first one found is used.
	template <typename T>
	T* NewDerivedObject(UObject* Parent)
	{
		TArray<UClass*> Classes;
		GetDerivedClasses(T::StaticClass(), Classes);

		// Filter out abstract classes as they cannot be instantiated.
		Classes.RemoveAll([](const UClass* Class)
			{
				return Class && Class->HasAnyClassFlags(CLASS_Abstract);
			});

		if (Classes.IsEmpty())
		{
			return nullptr;
		}

		// Find the most-derived class (a class that has no children within our set).
		UClass* MostDerivedClass = nullptr;
		for (UClass* CandidateClass : Classes)
		{
			bool bHasChildInSet = false;
			for (UClass* OtherClass : Classes)
			{
				if (OtherClass != CandidateClass && OtherClass->IsChildOf(CandidateClass))
				{
					bHasChildInSet = true;
					break;
				}
			}

			if (!bHasChildInSet)
			{
				MostDerivedClass = CandidateClass;
				break;
			}
		}

		if (!MostDerivedClass)
		{
			return nullptr;
		}

		return NewObject<T>(Parent, MostDerivedClass, NAME_None, RF_Transient);
	}
}

// Controls how quality related generation properties are configured, for pose
// generators that support preset quality levels.
UENUM()
enum class EAnimGenOfflineQualityMode : uint8
{
	// The selected preset quality level drives the quality related properties.
	QualityLevel UMETA(DisplayName="Quality Level"),

	// The quality related properties are configured manually.
	Override
};

// Preset generation quality levels. Higher levels produce better results but take
// longer to generate. Each generator maps these to its own property values.
UENUM()
enum class EAnimGenOfflineQualityLevel : uint8
{
	Low,
	Medium,
	High
};

/**
 * How a retarget chain of the generation skeleton takes part in the automatic retarget pose. The pose
 * alignment rotates each chain until its bones point the way the mapped character chain does, which
 * assumes that equal bone directions mean an equal posture. That holds for limbs. It does not hold for
 * a spine, neck or head whose joints sit at different places inside the body on the two skeletons, and
 * aligning those makes an upright generated pose lean on the character.
 */
enum class EAnimGenOfflineRetargetPoseAlignment : uint8
{
	// Rotate the chain to the direction of the mapped character chain.
	AlignToCharacter,

	// Match only how far a single bone chain points up or down. Its horizontal direction stays what its parent
	// bones give it. For a clavicle whose root joint sits at another depth in the body. Longer chains align fully.
	AlignElevationToCharacter,

	// Leave the chain at its reference pose, for chains whose reference pose already is the matching posture.
	// The pelvis stays at its reference pose as well when such a chain hangs off it.
	KeepReferencePose
};

// How the bones of a generation chain pair up with the bones of the character chain it is mapped to.
enum class EAnimGenOfflineRetargetBoneMapping : uint8
{
	// Spread the chain over the character chain by position along its length.
	Interpolated,

	// Pair the bones in order when both chains have the same number of bones, for limbs whose joints match.
	// A character chain with another bone count, such as an arm with twist bones in line, stays interpolated.
	OneToOne,

	// Pair the bones in order from the chain start when the character chain has at least as many bones. Extra character
	// bones follow the last generation bone. Onto the generation skeleton that bone takes the last character bone's rotation.
	OneToOneFromStart
};

/**
 * A retarget chain a generator requires on its generation skeleton, applied to the auto-built IK Rig after
 * characterization. The chain is added when missing or re-spanned onto these bones when present. A patch can
 * also name a chain the characterization already produces, to set how that chain is posed and paired. The pose
 * alignment and bone mapping only apply to the skeleton the generator generates on.
 */
struct FAnimGenOfflineRetargetChainPatch
{
	FName ChainName;
	FName StartBoneName;
	FName EndBoneName;

	// How the chain takes part in the automatic retarget pose of the generation skeleton.
	EAnimGenOfflineRetargetPoseAlignment PoseAlignment = EAnimGenOfflineRetargetPoseAlignment::AlignToCharacter;

	// How the chain's bones pair up with the bones of the mapped character chain, in both retarget directions.
	EAnimGenOfflineRetargetBoneMapping BoneMapping = EAnimGenOfflineRetargetBoneMapping::Interpolated;
};

// A generator diagnostic. Blocking warnings prevent generation, advisory warnings only inform the user.
struct FAnimGenOfflineGenerationWarning
{
	FName Code;
	FText Message;
	bool bBlocksGeneration = false;

	// The channel the warning is about, by the name its channel meta data has. None for a warning about the whole section.
	FName ChannelName;

	// The number of keys of that channel the warning counts, or INDEX_NONE when it is about every key the channel holds.
	int32 NumChannelKeys = INDEX_NONE;
};

UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced, MinimalAPI)
class UAnimGenOfflinePoseGenerator : public UObject
{
	GENERATED_BODY()

public:
	UE_API virtual void Serialize(FArchive& Ar) override;

#if WITH_EDITOR
	// Append diagnostics for the section's current inputs without loading assets or running inference.
	UE_API virtual void AnalyzeWarnings(const UAnimGenOfflineGeneratorSection& Section, TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const;
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	UE_API virtual void PostEditUndo() override;
#endif

	UE_API virtual void Init();
	UE_API virtual void RegisterChannels(FMovieSceneChannelProxyData& Channels);
	UE_API virtual int32 GetPriority() const;
	UE_API virtual void CreateSequencerTracks();

	// Called when the section's animation is cleared, so a generator can drop any cached
	// per-generation state (such as debug visualization data). Base does nothing.
	UE_API virtual void OnAnimationCleared();

	// Whether this generator produces foot contact data. When true (default) the editor draws the markers
	// and the details panel shows the toggle. Override to return false to opt out of foot contact handling.
	UE_API virtual bool GetSupportsFootContacts() const;

	// Whether this generator uses target poses and target transforms. When true the editor samples and
	// draws them and feeds them as constraints. Base returns false, so generators opt in by overriding.
	UE_API virtual bool GetSupportsTargetPoses() const;

	// Whether this generator supports preset quality levels that drive its quality
	// related properties. Base returns false, so generators opt in by overriding.
	UE_API virtual bool GetSupportsQualityLevels() const;

	// The control rig asset this generator's skeleton was authored for, used as the default rig when a
	// Control Rig is added. Base returns an empty path, meaning the generator has no control rig.
	UE_API virtual FSoftObjectPath GetControlRigAssetPath() const;

	// The skeletal mesh whose skeleton the model generates on. A path rather than a loaded mesh so the
	// class default object can answer it, which is what lets the Add Character dialog show a default
	// before any generator instance exists. Base returns an empty path, meaning the generator has no mesh
	// of its own and works directly on whatever mesh is bound.
	UE_API virtual FSoftObjectPath GetGenerationSkeletalMeshPath() const;

	// Channel whose keys flag frames to capture as target poses, or null when unsupported. Override to
	// return the owned channel. Paired with GetSupportsTargetPoses.
	UE_API virtual FMovieSceneAudioTriggerChannel* GetTargetPoseChannel();

	// Lists supported pose targets. IDs must be unique across generators sharing a track and never reused.
	// Overrides can add channels whose keys participate in the generator's target pose sampling.
	UE_API virtual void GetPoseTargetChannels(TArray<FAnimGenOfflinePoseTargetChannel>& OutChannels);

	// The Sequencer group text of pose target channels. Generators register their pose target channels in it, so the editor finds the group.
	UE_API static FText GetPoseTargetsGroupText();

	// Channel whose keys flag frames to capture as target actor transforms, or null when unsupported.
	UE_API virtual FMovieSceneAudioTriggerChannel* GetTargetTransformChannel();

	// Whether the next generation consumes Target Transform constraints. The editor hides the viewport
	// markers while false. Base returns true, override when a mode of the generator ignores them.
	UE_API virtual bool GetUsesTargetTransforms() const;

	// Generators opt in when they can choose between generated movement and the Sequencer trajectory.
	UE_API virtual bool GetSupportsMovementSource() const;
	UFUNCTION()
	UE_API bool CanSelectMovementSource() const;
	UE_API EAnimGenOfflineMovementSource GetMovementSource() const;
	UE_API void SetMovementSource(EAnimGenOfflineMovementSource NewMovementSource);
	UE_API static FName GetMovementSourcePropertyName();

	// Whether this generator can derive the trajectory from its own generated motion and drive the actor
	// with it, which is what the generated trajectory line draws. Base returns false, so generators opt in.
	UE_API virtual bool GetSupportsTrajectoryDrivenActor() const;

	// Whether this generator accepts sparse end effector targets, which constrain a single limb and let
	// the model resolve the rest of the body, alongside whole-body target poses. Base returns false, so
	// generators opt in by overriding. Only meaningful when GetSupportsTargetPoses also returns true.
	UE_API virtual bool GetSupportsEndEffectorTargets() const;

	// Channel whose keys flag frames where Effector is an end effector target, or null when this generator
	// does not author that effector. Paired with GetSupportsEndEffectorTargets.
	UE_API virtual FMovieSceneAudioTriggerChannel* GetEffectorTargetChannel(EAnimGenOfflineEffector Effector);

	// Skeleton bone that roots Effector's chain, or NAME_None when unsupported. Drives which effector a
	// moved control rig control belongs to, and where the effector debug draw is anchored.
	UE_API virtual FName GetEffectorBoneName(EAnimGenOfflineEffector Effector) const;

	/**
	 * Retarget chains of the generation skeleton that the automatic retargeters have to treat differently
	 * from what auto-characterization produces. A patch adds or re-spans a chain, since a bone in no chain
	 * freezes at the retarget pose, and it can set how the chain is posed and how its bones pair up with the
	 * character. Base returns empty, so generators opt in by overriding.
	 * @return A view, so per-frame callers pay no allocation. Back it with storage that outlives the call.
	 */
	UE_API virtual TConstArrayView<FAnimGenOfflineRetargetChainPatch> GetRetargetChainPatches() const;

	// Frame rate of the model's sampling grid. Target poses and transforms snap their keys to it. Base
	// returns 30 fps, the AnimGenOffline default. Override when the model samples at a different rate.
	UE_API virtual FFrameRate GetModelFrameRate() const;

	// Actor-local axis the generated character visually faces. The target transform heading arrow draws
	// along this so it lines up with the character body. Base returns +X (UE forward), override per model.
	UE_API virtual FVector GetModelFacingAxis() const;

	// Storage of the description text, or null when this generator takes no description. Override to return the owned
	// property. The text describes the whole section and wins over the keys while it is not empty.
	UE_API virtual FString* GetAnimDescriptionText();

	// Channel whose keys switch the description over the section, or null when it cannot be keyed. The section registers
	// it, so RegisterChannels must not add it again. Only used while GetAnimDescriptionText returns storage.
	UE_API virtual FMovieSceneStringChannel* GetAnimDescriptionKeys();

	// The description used when neither the text nor a key gives one. Base returns an empty string.
	UE_API virtual const TCHAR* GetDefaultAnimDescription() const;

	// The most model frames one description segment may span. A longer segment is split into equal parts with its text, without a
	// change to the keys. Base returns 0, which means no limit.
	UE_API virtual int32 GetMaxAnimDescriptionSegmentFrames() const;

	// Whether the generator takes a description, and whether it can be keyed. Derived from the two accessors above.
	UE_API bool GetSupportsAnimDescription() const;
	UE_API bool GetSupportsAnimDescriptionKeys() const;

	// The description text, empty when unset or unsupported. The setter only writes the storage and returns false when
	// unsupported. Callers own the transaction and the notifications.
	UE_API const FString& GetAnimDescription() const;
	UE_API bool SetAnimDescription(const FString& InDescription);

	// The text, or the default description while the text is empty. For generators that send one description.
	UE_API FString GetAnimDescriptionOrDefault() const;

	// The descriptions the next generation uses and their model frame counts, summing to the section, long ones split to the limit.
	// OutSources, when given, says where each one comes from. Empty arrays for the source None.
	UE_API EAnimGenOfflineAnimDescriptionSource GetAnimDescriptionSegments(const UAnimGenOfflineGeneratorSection& Section,
		TArray<FString>& OutDescriptions, TArray<int32>& OutNumFrames, TArray<FAnimGenOfflineAnimDescriptionSegmentSource>* OutSources = nullptr) const;

	// Adds the keys channel to the proxy of the section when the description can be keyed. Called by the section.
	UE_API void RegisterAnimDescriptionChannel(FMovieSceneChannelProxyData& Channels);

	// The name of the keys channel in the channel proxy of a section.
	UE_API static FName GetAnimDescriptionChannelName();

	// For a generator without keys: takes the text InOutKeys holds at the section start while the text is empty, then
	// removes every key. Returns whether there were keys. Safe to call again.
	UE_API bool AdoptAnimDescriptionFromKeys(FMovieSceneStringChannel& InOutKeys);

	UE_API void SetBounds(const FBox& NewBounds);
	UE_API const FBox& GetBounds() const;

	UE_API bool GetAnimateInPlace() const;
	UE_API UMovieScene* GetMovieScene() const;
	UE_API FGuid GetBindingGuid() const;

private:
	// Const access to the storage the description accessors return. The keys only count while the text storage exists.
	const FString* FindAnimDescriptionText() const
	{
		return const_cast<UAnimGenOfflinePoseGenerator*>(this)->GetAnimDescriptionText();
	}

	const FMovieSceneStringChannel* FindAnimDescriptionKeys() const
	{
		UAnimGenOfflinePoseGenerator* MutableThis = const_cast<UAnimGenOfflinePoseGenerator*>(this);
		return MutableThis->GetAnimDescriptionText() != nullptr ? MutableThis->GetAnimDescriptionKeys() : nullptr;
	}

#if WITH_EDITORONLY_DATA
	friend class UE::AnimGenOffline::FAnimGenOfflineRegistry;

	// Editor state follows its generator's lifetime and is neither serialized nor copied.
	UPROPERTY(Transient, DuplicateTransient, NonTransactional)
	TObjectPtr<UObject> EditorInstance;
#endif

protected:
	// Sequencer constrains the path throughout the section, generated animation supplies its own movement.
	UPROPERTY(EditAnywhere, Category="Movement", meta=(DisplayName="Movement Source", EditCondition="CanSelectMovementSource()", EditConditionHides))
	EAnimGenOfflineMovementSource MovementSource = EAnimGenOfflineMovementSource::Sequencer;

	// Should the generated animation be in place? When enabled the character stays at the origin,
	// done by resetting the root node transform for all frames.
	UPROPERTY()
	bool bAnimateInPlace = false;

	// The bounding box that contains the generated content.
	// This could be the bounds around the trajectory for example.
	UPROPERTY()
	FBox Bounds;
};

#undef UE_API
