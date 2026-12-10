// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"

#define UE_API ANIMGENOFFLINE_API

class ISequencer;
struct FReferenceSkeleton;
class UAnimGenOfflineGeneratorSection;
class UIKRetargeter;
class UIKRigDefinition;
class USkeletalMesh;
struct FAnimGenOfflineRetargetChainPatch;
struct FAnimGenOfflineTargetPoseData;

namespace UE::AnimGenOffline
{
	/**
	 * Both retarget directions between a pose generator's generation mesh and the character mesh the user
	 * bound, plus the two IK Rigs they share. Built by auto-characterizing each mesh, the same way the
	 * engine's "Retarget Animation Assets" window does, so the user never has to author retarget assets.
	 * The objects live in the transient package, so a pair is not an asset unless explicitly saved.
	 */
	struct FAnimGenOfflineRetargetPair
	{
		// The generation skeleton the model produces animation on.
		TObjectPtr<UIKRigDefinition> GenerationIKRig;

		// The skeleton of the character mesh bound in Sequencer.
		TObjectPtr<UIKRigDefinition> CharacterIKRig;

		// Generation -> character, used to bake the generated animation onto the character.
		TObjectPtr<UIKRetargeter> ForwardRetargeter;

		// Character -> generation, used to bring authored constraints back into the model's proportions.
		TObjectPtr<UIKRetargeter> ReverseRetargeter;

		// Closest known skeleton template each mesh scored against, for the details panel. Populated even when
		// the score failed the match threshold, so the failure text can name the near miss. See bIsValid.
		FName GenerationTemplateName;
		FName CharacterTemplateName;

		// Both meshes matched a known skeleton template, so the retargeters are trustworthy. When false the
		// retargeters are null and FailureReason explains which mesh could not be characterized.
		bool bIsValid = false;

		// Why characterization failed, for the details panel and the pre-generation error. Empty when valid.
		FText FailureReason;

		// Character bone equivalent of a generation bone, resolved lazily through the chain mapping.
		// NAME_None means resolution failed, so the entry doubles as a negative cache.
		mutable TMap<FName, FName> GenerationToCharacterBones;
	};

	/**
	 * Caches one FAnimGenOfflineRetargetPair per (generation mesh, character mesh) combination, because
	 * auto-characterizing plus auto-aligning two skeletons is far too slow to redo on every generation and
	 * every viewport draw. Failures are cached too, so an uncharacterizable mesh is only attempted once.
	 */
	class FAnimGenOfflineRetargetCache final : public FGCObject
	{
	public:
		//~ Begin FGCObject overrides.
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override;
		//~ End FGCObject overrides.

		/**
		 * The pair bridging these two meshes, building it on first request. Returns null only when either
		 * mesh (or its skeleton) is missing. A non-null pair whose bIsValid is false carries the reason.
		 * GenerationChainPatches and registered character mesh patches take part in the pair's identity,
		 * so a call without them cannot reuse an unpatched rig.
		 */
		UE_API const FAnimGenOfflineRetargetPair* GetOrBuild(USkeletalMesh* GenerationMesh,
		                                                     USkeletalMesh* CharacterMesh,
		                                                     TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches);

		/** Advances one construction stage on the game thread. Repeat until OutComplete is true before using the pair. */
		UE_API const FAnimGenOfflineRetargetPair* TickBuild(
			USkeletalMesh* GenerationMesh,
			USkeletalMesh* CharacterMesh,
			TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches,
			bool& OutComplete);

		// Drop every cached pair involving Mesh. Call after a mesh swap so the pair is rebuilt.
		UE_API void Invalidate(const USkeletalMesh* Mesh);

	private:
		struct FCacheKey
		{
			TObjectKey<USkeletalMesh> GenerationMesh;
			TObjectKey<USkeletalMesh> CharacterMesh;

			// Hash of the generation chain patches the pair was built with, so building without a resolvable
			// generator produces a separate unpatched pair instead of hijacking the patched one.
			uint32 ChainPatchesHash = 0;
			uint32 CharacterChainPatchesHash = 0;

			bool operator==(const FCacheKey& Other) const
			{
				return GenerationMesh == Other.GenerationMesh
					&& CharacterMesh == Other.CharacterMesh
					&& ChainPatchesHash == Other.ChainPatchesHash
					&& CharacterChainPatchesHash == Other.CharacterChainPatchesHash;
			}

			friend uint32 GetTypeHash(const FCacheKey& Key)
			{
				return HashCombineFast(
					HashCombineFast(GetTypeHash(Key.GenerationMesh), GetTypeHash(Key.CharacterMesh)),
					HashCombineFast(Key.ChainPatchesHash, Key.CharacterChainPatchesHash));
			}
		};

		struct FBuildState;
		TMap<FCacheKey, TSharedPtr<FBuildState>> Builds;
		TMap<FCacheKey, TSharedRef<FAnimGenOfflineRetargetPair>> Pairs;
	};

	/** Whether generated bone transforms can be used directly on the character reference skeleton. */
	UE_API bool CanUseReferencePoseDirectly(const FReferenceSkeleton& Source, const FReferenceSkeleton& Target);

	// The character mesh a section's generated animation has to end up on, or null when nothing usable is
	// bound. This is whatever mesh the user picked, not the generator's own generation mesh.
	UE_API USkeletalMesh* GetCharacterSkeletalMesh(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer);

	// Same, resolving the Sequencer through the level editor. For call sites without one to hand.
	UE_API USkeletalMesh* GetCharacterSkeletalMesh(UAnimGenOfflineGeneratorSection& Section);

	// The pair bridging the section's generation mesh and its bound character mesh, or null when either is
	// unavailable or the skeletons are already compatible (in which case no retargeting is needed at all).
	UE_API const FAnimGenOfflineRetargetPair* GetRetargetPairForSection(UAnimGenOfflineGeneratorSection& Section,
	                                                                    ISequencer& Sequencer);

	// Same, but resolves the Sequencer through the level editor. For call sites without one to hand.
	UE_API const FAnimGenOfflineRetargetPair* GetRetargetPairForSection(UAnimGenOfflineGeneratorSection& Section);

	/**
	 * The retargeter to bake generated animation from the generation skeleton onto the character: the
	 * section's own override when set, else the auto-generated one. Null means play the generated animation
	 * as-is, either because the skeletons are compatible or because no generation mesh is dictated.
	 * OutError is filled only when a retargeter was needed but could not be built.
	 */
	UE_API UIKRetargeter* ResolveForwardRetargeter(UAnimGenOfflineGeneratorSection& Section,
	                                               ISequencer& Sequencer,
	                                               FText& OutError);

	// Same, resolving the Sequencer through the level editor. For call sites without one to hand.
	UE_API UIKRetargeter* ResolveForwardRetargeter(UAnimGenOfflineGeneratorSection& Section, FText& OutError);

	// The retargeter to bring character-space constraints back into the generation skeleton. Same contract
	// as ResolveForwardRetargeter, in the opposite direction.
	UE_API UIKRetargeter* ResolveReverseRetargeter(UAnimGenOfflineGeneratorSection& Section,
	                                               ISequencer& Sequencer,
	                                               FText& OutError);

	/** Validates both IK Rig hierarchies against the meshes used by a retarget operation. */
	UE_API bool ValidateRetargetMeshes(const UIKRetargeter& Retargeter, const USkeletalMesh& SourceMesh, const USkeletalMesh& TargetMesh, FText& OutError);

	/** Initializes a processor and tests a reference pose after the caller has validated the IK Rig hierarchies. */
	UE_API bool ValidateRetargetProcessor(
		const UIKRetargeter& Retargeter,
		const USkeletalMesh& SourceMesh,
		const USkeletalMesh& TargetMesh,
		FText& OutError);

	/** Retargets world-space bone poses while preserving actor transforms. Actual meshes override the IK Rig previews.
	 * Returns false when the retargeter cannot initialize or accept the meshes. */
	UE_API bool RetargetTargetPoseData(UIKRetargeter& Retargeter,
	                                   const FAnimGenOfflineTargetPoseData& InData,
	                                   FAnimGenOfflineTargetPoseData& OutData,
	                                   USkeletalMesh* ActualSourceMesh = nullptr,
	                                   USkeletalMesh* ActualTargetMesh = nullptr);

	// True when the stored target poses were captured on the skeleton of the mesh, so their bone names line up with it.
	// False after a character mesh swap, until the next reconcile recaptures them.
	UE_API bool DoTargetPosesMatchCharacter(const FAnimGenOfflineTargetPoseData& Data, const USkeletalMesh& CharacterMesh);

	/**
	 * The section's target pose data expressed on the generation skeleton, ready to marshal as model
	 * constraints. Copies the captured data through unchanged when no reverse retarget is needed. Returns
	 * false with OutError set when a retarget was required but unavailable, which must fail the generation
	 * rather than send the model constraints at the wrong scale.
	 */
	UE_API bool GetGenerationSpaceTargetPoseData(UAnimGenOfflineGeneratorSection& Section,
	                                             ISequencer& Sequencer,
	                                             FAnimGenOfflineTargetPoseData& OutData,
	                                             FText& OutError);

	/**
	 * The character-skeleton bone matching a generation-skeleton bone, found through the retarget chain
	 * mapping. Returns GenerationBoneName unchanged when no retargeting is in play, so callers can always
	 * look the result up in the character's reference skeleton. Check CanResolveCharacterBoneNames before
	 * caching the answer, because an unsettled section falls back to that same pass-through.
	 */
	UE_API FName ResolveCharacterBoneName(UAnimGenOfflineGeneratorSection& Section,
	                                      ISequencer& Sequencer,
	                                      FName GenerationBoneName);

	// Same, resolving the Sequencer through the level editor.
	UE_API FName ResolveCharacterBoneName(UAnimGenOfflineGeneratorSection& Section, FName GenerationBoneName);

	/**
	 * Whether the section's retargeting has settled enough for ResolveCharacterBoneName to give a final
	 * answer. False while the binding has not resolved a skeletal mesh component or its pair is not
	 * characterized, when the resolve falls back to handing generation names straight back. Those names
	 * do not exist on the character, so a caller that remembers them keeps a broken mapping for good.
	 */
	UE_API bool CanResolveCharacterBoneNames(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer);

	// Same, resolving the Sequencer through the level editor. False when there is no sequencer to ask.
	UE_API bool CanResolveCharacterBoneNames(UAnimGenOfflineGeneratorSection& Section);

	/**
	 * Creates the section's auto-generated retarget assets as new packages under PackagePath and assigns
	 * the two retargeters to the section's override properties, so the user can hand-tune them. The
	 * packages are marked dirty rather than saved to disk, which keeps the caller's transaction undoable.
	 * Returns false and logs when the section has no valid auto-generated pair. Callers own the transaction.
	 */
	UE_API bool CreateAutoGeneratedRetargeterAssets(UAnimGenOfflineGeneratorSection& Section,
	                                                ISequencer& Sequencer,
	                                                const FString& PackagePath);

	// The same for a given pair. When an asset cannot be created the ones made so far are taken back and the section
	// keeps its retargeters, so a failed call changes nothing. Returns whether the assets were created and assigned.
	UE_API bool CreateRetargeterAssetsFromPair(const FAnimGenOfflineRetargetPair& Pair, UAnimGenOfflineGeneratorSection& Section,
		const FString& PackagePath);
}

#undef UE_API
