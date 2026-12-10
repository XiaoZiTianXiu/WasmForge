// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/TransformProviderData.h"
#include "Experimental/Containers/RobinHoodHashTable.h"
#include "SkinningDefinitions.h"
#include "SkeletalRenderPublic.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "AnimTrackPool.h"
#include "Engine/DataAsset.h"
#include "Templates/PimplPtr.h"

#include "IO/IoHash.h"

#include <atomic>

#include "AnimSequenceTransformProviderData.generated.h"

class ITargetPlatform;
class USkinnedAsset;
class UAnimBankData;
class UAnimSequence;
class UAnimationAsset;
class UBlendSpace;
class UMirrorDataTable;
class FAnimSequenceTransformProviderBuildAsyncCacheTask;
class UAnimSequenceTransformProviderData;
class FAnimSequenceTransformProviderProxy;
class IAnimSequenceTransformProvider;
struct FReferenceSkeleton;
struct FAnimSequenceRootMotion;
struct FAnimSequenceRootMotionState;

struct FAnimSequenceMirrorSnapshot
{
	TArray<int32> SkeletonMirrorBoneIndices;

	/** Content hash of the resolved axis and partner indices. Sole identity for registry and derived-data keys. */
	uint64 Key = 0;
	TEnumAsByte<EAxis::Type> MirrorAxis = EAxis::None;

	bool IsValid() const
	{
		return MirrorAxis != EAxis::None && !SkeletonMirrorBoneIndices.IsEmpty();
	}

	/**
	 * Whether Build would produce a valid snapshot, without resolving the partner table. This is the single definition of
	 * whether a mirror table can mirror a mesh; a mirrored entry that cannot resolve plays, and is bounded, unmirrored.
	 */
	static ENGINE_API bool CanResolve(
		const UMirrorDataTable* MirrorDataTable,
		const USkinnedAsset* SkinnedAsset);

	/**
	 * Resolves a mirror table against a skinned asset. Only reads serialized data (the table rows and the reference skeleton),
	 * not state built in PostLoad, so it is safe from render proxy creation workers as long as neither asset is being
	 * edited; editor edits keep render updates on the game thread.
	 */
	static ENGINE_API FAnimSequenceMirrorSnapshot Build(
		const UMirrorDataTable* MirrorDataTable,
		const USkinnedAsset* SkinnedAsset);

	/** Returns the mesh bone mirrored with MeshBoneIndex, or INDEX_NONE when it has no partner on the mesh. */
	ENGINE_API int32 FindMirrorMeshBone(
		const FReferenceSkeleton& MeshRefSkeleton,
		const FReferenceSkeleton& SkeletonRefSkeleton,
		int32 MeshBoneIndex) const;
};

class FSkeletalMeshLODRenderData;
class FSkeletalMeshRenderData;

namespace UE::AnimSequenceTransformProvider
{
	/**
	 * Returns the bones a LOD evaluates: required bones, socket bones, and mirror partners with their parents.
	 * Returns the LOD's required bones without copying when nothing is added, otherwise builds the set in Scratch.
	 */
	ENGINE_API TConstArrayView<FBoneIndexType> GatherLODBones(
		const USkinnedAsset& SkinnedAsset,
		const FSkeletalMeshLODRenderData& LODRenderData,
		bool bIncludeSocketBones,
		const FAnimSequenceMirrorSnapshot& MirrorSnapshot,
		TArray<FBoneIndexType>& Scratch);

	/**
	 * Returns the [OutMinLODIndex, OutEndLODIndex) range the renderer registers. Nanite meshes render from
	 * clusters built against LOD 0's bone set, so only LOD 0 is registered for them.
	 */
	ENGINE_API void GetRegisteredLODRange(
		const USkinnedAsset& SkinnedAsset,
		const FSkeletalMeshRenderData& RenderData,
		bool bIsNaniteMesh,
		int32& OutMinLODIndex,
		int32& OutEndLODIndex);

	/**
	 * Returns the most bones one evaluation group holds on a shader platform: the largest BONES_PER_GROUP permutation it
	 * compiles. The WebGPU shader platforms stop at 512.
	 */
	ENGINE_API int32 GetMaxBonesPerGroup(EShaderPlatform ShaderPlatform, bool bMeshSpaceLayers);

	/**
	 * GetMaxBonesPerGroup for the running shader platform, also bounded by the device's workgroup invocation limit on
	 * the WebGPU shader platforms. IsValidFor rejects a LOD that evaluates more bones (an error is logged and the mesh
	 * falls back to the reference pose provider, as for any skeleton over the limit) instead of evaluating only some bones.
	 */
	ENGINE_API int32 GetRuntimeMaxBonesPerGroup(bool bMeshSpaceLayers);
}

class FDataValidationContext;

UENUM(BlueprintType)
enum class EAnimSequenceTrackLoopMode : uint8
{
	// Looping is forced for the current track.
	Loop,

	// Clamp is forced for the current track.
	Clamp
};

UENUM(BlueprintType)
enum class EAnimSequenceTrackMode : uint8
{
	AutoPlay,
	Manual,
	BlendSpace,
};

USTRUCT(BlueprintType)
struct FAnimSequenceTrackPosition
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(BlueprintReadOnly, Category = Animation)
	float SourcePosition = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = Animation)
	float TargetPosition = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = Animation)
	float BlendWeight = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = Animation)
	float BlendTime = 0.0f;

	bool IsBlending() const
	{
		return BlendWeight > 0.0f && BlendWeight < 1.0f;
	}
};

UENUM(BlueprintType)
enum class EAnimSequenceTransformProviderLayerBlendMode : uint8
{
	// Replaces the accumulated result. Weight controls blend factor.
	Override,

	// Adds a weighted delta on top of the accumulated result.
	Additive,
};

USTRUCT(BlueprintType)
struct FAnimSequenceTransformProviderLayer
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Layer)
	EAnimSequenceTransformProviderLayerBlendMode BlendMode = EAnimSequenceTransformProviderLayerBlendMode::Override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Layer, meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Weight = 1.0f;

	// Name of a blend profile on the skeleton to use as a per-bone weight mask. Empty means all bones at full weight.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Layer)
	FName BoneMaskProfileName;

	// Blend rotation in global space instead of local space.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Layer)
	bool bMeshSpaceRotation = false;

	// How much of this layer's root motion is used, on top of its pose weight. 0 keeps the layer's pose but ignores its
	// root motion. Additive layers never contribute root motion.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Layer, meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RootMotionWeight = 1.0f;
};

// How root motion is shared while a track blends from its previous animation to a new one.
UENUM(BlueprintType)
enum class EAnimSequenceTrackRootMotionBlend : uint8
{
	// Root motion blends like the pose: the previous animation's share fades out as the new one fades in.
	Blend,

	// The new animation drives all the root motion from the start of the blend; only the pose cross-fades.
	TargetOnly,
};

// What a manual track's root motion does when you change its position (for example when scrubbing).
UENUM(BlueprintType)
enum class EAnimSequenceTrackManualRootMotion : uint8
{
	// The pose jumps to the new position and the instance doesn't move.
	Teleport,

	/**
	 * The instance moves as if the animation had played from the old position to the new one. Looping animations take
	 * the shorter way around. The whole move happens in the frame of the change, even with a blend time. Changing to a
	 * different sequence always teleports.
	 */
	Advance,
};

USTRUCT(BlueprintType)
struct FAnimSequenceTrackAutoPlayData
{
	GENERATED_USTRUCT_BODY()

	// The sequence index to play.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	int32 SequenceIndex = 0;

	// The starting time position to begin play.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float Position = 0.0f;

	// The rate multiplier to play the animation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float PlayRate = 1.0f;

	// The duration of the blend transition in seconds. Use 0 for an instance switch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation, meta = (ClampMin = "0.0"))
	float BlendTime = 0.0f;

	// The mode to control looping behavior.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop;

	// How root motion is shared while blending in this animation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = RootMotion)
	EAnimSequenceTrackRootMotionBlend RootMotionBlend = EAnimSequenceTrackRootMotionBlend::Blend;
};

USTRUCT(BlueprintType)
struct FAnimSequenceTrackManualData
{
	GENERATED_USTRUCT_BODY()

	// The sequence index to play.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	int32 SequenceIndex = 0;

	// The time position to sample in the sequence.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float Position = 0.0f;

	// The duration of the blend transition in seconds. Use 0 for an instant switch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation, meta = (ClampMin = "0.0"))
	float BlendTime = 0.0f;

	// The mode to control looping behavior for when the position is not within the sequence bounds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop;

	// How root motion is shared while blending in this animation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = RootMotion)
	EAnimSequenceTrackRootMotionBlend RootMotionBlend = EAnimSequenceTrackRootMotionBlend::Blend;

	// What root motion a change of position produces.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = RootMotion)
	EAnimSequenceTrackManualRootMotion ManualRootMotion = EAnimSequenceTrackManualRootMotion::Teleport;
};

USTRUCT(BlueprintType)
struct FAnimSequenceTrackBlendSpaceData
{
	GENERATED_USTRUCT_BODY()

	// Index into the ASTP's BlendSpaces array.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	int32 BlendSpaceIndex = 0;

	// The 2D blend position.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	FVector2f BlendPosition = FVector2f::ZeroVector;

	// The starting time in seconds. Blend space samples stay in sync: each plays at the same fraction of its own length,
	// over a cycle whose length depends on the sample weights.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float Position = 0.0f;

	// The rate multiplier to play the animation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float PlayRate = 1.0f;

	// The duration of the blend transition in seconds. Use 0 for an instant switch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation, meta = (ClampMin = "0.0"))
	float BlendTime = 0.0f;

	// The mode to control looping behavior.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop;

	// How root motion is shared while blending in this blend space.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = RootMotion)
	EAnimSequenceTrackRootMotionBlend RootMotionBlend = EAnimSequenceTrackRootMotionBlend::Blend;
};

UENUM(BlueprintType)
enum class EAnimSequenceRootMotionMode : uint8
{
	/** Replace the root transform with the mesh reference pose. */
	RefPose,

	/** Preserve the animated root transform in the skeletal pose. */
	Animated,
};

UENUM(BlueprintType)
enum class EAnimSequenceBoundsQuality : uint8
{
	Conservative,
	PerSequence,
	PerPose,
};

USTRUCT(BlueprintType)
struct FAnimSequenceTransformProviderSequence
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	TObjectPtr<class UAnimSequence> Sequence;

	// The default rate multiplier to play the animation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float PlayRate = 1.0f;

	// The default position to start playing the animation.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	float Position = 0.0f;

	/** Controls whether this sequence preserves its animated root in the skeletal pose. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	bool bMirrored = false;
};

struct FAnimSequenceTransformProviderRenderSequence
{
	TObjectPtr<UAnimSequence> Sequence;
	float PlayRate = 1.0f;
	float Position = 0.0f;
	FBoxSphereBounds Bounds = FBoxSphereBounds(ForceInitToZero);
	FBoxSphereBounds OppositeMirrorBounds = FBoxSphereBounds(ForceInitToZero);

	uint32 BoundsRevision = 0;

	// Non-zero while a GPU fit for that generation is pending.
	uint32 BoundsGeneration = 0;
	uint32 OppositeMirrorBoundsGeneration = 0;
	EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;
	bool bMirrored = false;
	bool bBoundsExact = false;
	bool bOppositeMirrorBoundsExact = false;
};

USTRUCT(BlueprintType)
struct FAnimSequenceTransformProviderBlendSpace
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Animation)
	TObjectPtr<UBlendSpace> BlendSpace;
};

class FAnimSequenceTransformProviderProxy;
class UAnimSequenceTransformProviderDataInstance;
class UAnimSequenceTransformProviderBuilder;

enum class EAnimSequenceTrackPatchFlags : uint8
{
	None         = 0,
	PlayRate     = 1 << 0,
	LoopMode     = 1 << 1,
	MirrorPose   = 1 << 2,
	Position     = 1 << 3,
	Replace      = 1 << 4,
	LayerWeight  = 1 << 5,
};
ENUM_CLASS_FLAGS(EAnimSequenceTrackPatchFlags);

class FAnimSequenceTrackPackedData
{
public:
	/** Largest sequence index representable by the packed track field. */
	static constexpr int32 MaxSequenceIndex = MAX_uint16;

	/** Largest sequence index representable by a packed blend space sample. */
	static constexpr int32 MaxBlendSpaceSampleSequenceIndex = MAX_uint16;

	/** Largest blend space index representable by the packed track field. */
	static constexpr int32 MaxBlendSpaceIndex = MAX_uint8;

	/////////////////////////////////////////////////////////////////////////////////////////////////
	// AutoPlay

	static FAnimSequenceTrackPackedData Pack(FAnimSequenceTrackAutoPlayData AutoPlayData, double AnchorTime)
	{
		FAnimSequenceTrackPackedData Data{};
		check(AutoPlayData.SequenceIndex >= 0 && AutoPlayData.SequenceIndex <= MaxSequenceIndex);
		Data.SequenceIndex = AutoPlayData.SequenceIndex;
		Data.bAutoPlay = 1;
		Data.LoopMode = static_cast<uint32>(AutoPlayData.LoopMode);
		Data.PatchFlags = static_cast<uint32>(EAnimSequenceTrackPatchFlags::Replace);
		Data.Auto.Position = AutoPlayData.Position;
		Data.Auto.PlayRate = FFloat16(AutoPlayData.PlayRate);
		Data.Rebase(AnchorTime, AutoPlayData.Position);
		Data.BlendTime = FFloat16(AutoPlayData.BlendTime);
		Data.RootMotionBlend = static_cast<uint32>(AutoPlayData.RootMotionBlend);
		return Data;
	}

	bool IsAutoPlay() const
	{
		return bAutoPlay;
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////
	// Manual

	static FAnimSequenceTrackPackedData Pack(FAnimSequenceTrackManualData ManualData, float SequenceLength)
	{
		FAnimSequenceTrackPackedData Data{};
		check(ManualData.SequenceIndex >= 0 && ManualData.SequenceIndex <= MaxSequenceIndex);
		Data.SequenceIndex = ManualData.SequenceIndex;
		Data.bAutoPlay = 0;
		Data.LoopMode = static_cast<uint32>(ManualData.LoopMode);
		Data.PatchFlags = static_cast<uint32>(EAnimSequenceTrackPatchFlags::Replace);
		Data.Manual.Position = WrapPosition(ManualData.LoopMode, ManualData.Position, SequenceLength);
		Data.BlendTime = FFloat16(ManualData.BlendTime);
		Data.RootMotionBlend = static_cast<uint32>(ManualData.RootMotionBlend);
		Data.ManualRootMotion = static_cast<uint32>(ManualData.ManualRootMotion);
		return Data;
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////
	// BlendSpace

	static FAnimSequenceTrackPackedData Pack(const FAnimSequenceTrackBlendSpaceData& BlendSpaceData, double AnchorTime)
	{
		FAnimSequenceTrackPackedData Data{};
		Data.bBlendSpace = 1;
		Data.bAutoPlay = 0;
		Data.LoopMode = static_cast<uint32>(BlendSpaceData.LoopMode);
		Data.PatchFlags = static_cast<uint32>(EAnimSequenceTrackPatchFlags::Replace);
		Data.BlendSpace.Position = BlendSpaceData.Position;
		Data.BlendSpace.PlayRate = FFloat16(BlendSpaceData.PlayRate);
		Data.Rebase(AnchorTime, BlendSpaceData.Position);
		Data.BlendSpace.BlendPosition[0] = FFloat16(BlendSpaceData.BlendPosition.X);
		Data.BlendSpace.BlendPosition[1] = FFloat16(BlendSpaceData.BlendPosition.Y);
		Data.BlendSpace.Samples[0] = 0;
		Data.BlendSpace.Samples[1] = 0;
		Data.BlendSpace.Samples[2] = 0;
		check(BlendSpaceData.BlendSpaceIndex >= 0 && BlendSpaceData.BlendSpaceIndex <= MaxBlendSpaceIndex);
		Data.BlendSpace.BlendSpaceIndex = static_cast<uint8>(BlendSpaceData.BlendSpaceIndex);
		Data.BlendTime = FFloat16(BlendSpaceData.BlendTime);
		Data.RootMotionBlend = static_cast<uint32>(BlendSpaceData.RootMotionBlend);
		return Data;
	}

	bool IsBlendSpace() const
	{
		return bBlendSpace;
	}

	FVector2f GetBlendSpacePosition() const
	{
		return FVector2f(BlendSpace.BlendPosition[0].GetFloat(), BlendSpace.BlendPosition[1].GetFloat());
	}

	void SetBlendSpacePosition(FVector2f InPosition)
	{
		BlendSpace.BlendPosition[0] = FFloat16(InPosition.X);
		BlendSpace.BlendPosition[1] = FFloat16(InPosition.Y);
		PatchFlags |= static_cast<uint32>(EAnimSequenceTrackPatchFlags::Position);
	}

	void SetManualPosition(float InPosition)
	{
		Manual.Position = InPosition;
		PatchFlags |= static_cast<uint32>(EAnimSequenceTrackPatchFlags::Position);
	}

	uint32 GetNumSamples() const
	{
		return bBlendSpace ? BlendSpace.NumSamples : 1;
	}

	void SetSampleData(uint32 SampleIndex, uint16 InSequenceIndex, FFloat16 Weight)
	{
		BlendSpace.Samples[SampleIndex] = (uint32(InSequenceIndex) & 0xFFFF) | (uint32(Weight.Encoded) << 16);
	}

	uint16 GetSampleSequenceIndex(uint32 SampleIndex) const
	{
		return BlendSpace.Samples[SampleIndex] & 0xFFFF;
	}

	FFloat16 GetSampleWeight(uint32 SampleIndex) const
	{
		FFloat16 Result;
		Result.Encoded = BlendSpace.Samples[SampleIndex] >> 16;
		return Result;
	}

	void SetNumSamples(uint32 InNumSamples)
	{
		BlendSpace.NumSamples = static_cast<uint8>(InNumSamples);
	}

	void SetLegacyCycleLength(bool bInLegacyCycleLength)
	{
		BlendSpace.bLegacyCycleLength = bInLegacyCycleLength;
	}

	bool UsesLegacyCycleLength() const
	{
		return BlendSpace.bLegacyCycleLength;
	}

	uint8 GetBlendSpaceIndex() const
	{
		return BlendSpace.BlendSpaceIndex;
	}

	bool IsManual() const
	{
		return !bAutoPlay && !bBlendSpace;
	}

	/////////////////////////////////////////////////////////////////////////////////////////////////

	int32 GetSequenceIndex() const
	{
		return bBlendSpace ? INDEX_NONE : static_cast<int32>(SequenceIndex);
	}

	void SetSequenceIndex(int32 InSequenceIndex)
	{
		check(InSequenceIndex >= 0 && InSequenceIndex <= MaxSequenceIndex);
		SequenceIndex = static_cast<uint32>(InSequenceIndex);
		PatchFlags = static_cast<uint32>(EAnimSequenceTrackPatchFlags::Replace);
	}

	// Returns the raw unwrapped time position. Caller must fmod against sequence play length.
	double GetTimePosition(double WorldTime) const
	{
		if (IsManual())
		{
			return static_cast<double>(Manual.Position);
		}

		const float Position = bBlendSpace ? BlendSpace.Position : Auto.Position;
		const double AnchorTimestamp = bBlendSpace ? BlendSpace.AnchorTimestamp : Auto.AnchorTimestamp;
		const float PlayRate = GetPlayRate();
		return PlayRate != 0.0f ? Position + (WorldTime - AnchorTimestamp) * PlayRate : Position + AnchorTimestamp;
	}

	float GetManualPosition() const
	{
		return Manual.Position;
	}

	void SetLoopMode(EAnimSequenceTrackLoopMode NewLoopMode)
	{
		LoopMode = static_cast<uint32>(NewLoopMode);
		PatchFlags |= (uint32)EAnimSequenceTrackPatchFlags::LoopMode;
	}

	void SetLoopMode(EAnimSequenceTrackLoopMode NewLoopMode, double AnchorTime, float SequenceOrCycleLength)
	{
		if (!IsBlendSpace() || SequenceOrCycleLength > 0.0f)
		{
			double DisplayedPosition = WrapPosition(GetLoopMode(), GetTimePosition(AnchorTime), SequenceOrCycleLength);

			// Looping wraps the clip end to its start; stay on the last frame instead.
			if (NewLoopMode == EAnimSequenceTrackLoopMode::Loop && DisplayedPosition >= SequenceOrCycleLength)
			{
				DisplayedPosition = FMath::Max(0.0, SequenceOrCycleLength - UE_KINDA_SMALL_NUMBER);
			}

			if (IsAutoPlay() || IsBlendSpace())
			{
				Rebase(AnchorTime, DisplayedPosition);
			}
			else
			{
				Manual.Position = static_cast<float>(DisplayedPosition);
			}
		}

		SetLoopMode(NewLoopMode);
	}

	EAnimSequenceTrackLoopMode GetLoopMode() const
	{
		return static_cast<EAnimSequenceTrackLoopMode>(LoopMode);
	}

	float GetBlendTime() const
	{
		return BlendTime.GetFloat();
	}

	void SetPoseMirrored(bool bInMirrored)
	{
		bMirrorPose = bInMirrored;
		PatchFlags |= static_cast<uint32>(EAnimSequenceTrackPatchFlags::MirrorPose);
	}

	bool IsPoseMirrored() const
	{
		return bMirrorPose;
	}

	EAnimSequenceTrackRootMotionBlend GetRootMotionBlend() const
	{
		return static_cast<EAnimSequenceTrackRootMotionBlend>(RootMotionBlend);
	}

	EAnimSequenceTrackManualRootMotion GetManualRootMotion() const
	{
		return static_cast<EAnimSequenceTrackManualRootMotion>(ManualRootMotion);
	}

	void ResetPatchFlags()
	{
		PatchFlags = 0;
	}

	EAnimSequenceTrackPatchFlags GetPatchFlags() const
	{
		return static_cast<EAnimSequenceTrackPatchFlags>(PatchFlags);
	}

	void SetBlendSpaceCycleTime(double AnchorTime, double CycleTime)
	{
		check(IsBlendSpace());
		Rebase(AnchorTime, CycleTime);
	}

	void SetPlayRate(float NewPlayRate, double AnchorTime)
	{
		check(IsAutoPlay() || IsBlendSpace());

		const double PositionAtAnchor = GetTimePosition(AnchorTime);
		(IsBlendSpace() ? BlendSpace.PlayRate : Auto.PlayRate) = FFloat16(NewPlayRate);
		Rebase(AnchorTime, PositionAtAnchor);

		PatchFlags |= (uint32)EAnimSequenceTrackPatchFlags::PlayRate;
	}

	float GetPlayRate() const
	{
		if (IsBlendSpace())
		{
			return BlendSpace.PlayRate.GetFloat();
		}
		return IsAutoPlay() ? Auto.PlayRate.GetFloat() : 0.0f;
	}

	ENGINE_API void Serialize(FArchive& Ar);

	void PostLoad(double WorldTime)
	{
		if (IsBlendSpace() || IsAutoPlay())
		{
			Rebase(WorldTime, bBlendSpace ? BlendSpace.Position : Auto.Position);
		}
	}

	void SetLayerWeight(float Weight)
	{
		LayerWeight = FFloat16(Weight);
		PatchFlags |= static_cast<uint32>(EAnimSequenceTrackPatchFlags::LayerWeight);
	}

	float GetLayerWeight() const
	{
		return LayerWeight.GetFloat();
	}

	void SetData(const FAnimSequenceTrackPackedData& RHS)
	{
		const FFloat16 PrevLayerWeight = LayerWeight;
		const uint32 bPreviousMirrorPose = bMirrorPose;
		*this = RHS;
		LayerWeight = PrevLayerWeight;
		bMirrorPose = bPreviousMirrorPose;
	}

	static float WrapPosition(EAnimSequenceTrackLoopMode LoopMode, double Position, double SequenceLength)
	{
		if (LoopMode == EAnimSequenceTrackLoopMode::Loop)
		{
			if (SequenceLength > 0.0)
			{
				Position = FMath::Fmod(Position, SequenceLength);

				if (Position < 0.0)
				{
					Position += SequenceLength;
				}
			}
			else
			{
				Position = 0.0;
			}
		}
		else
		{
			Position = FMath::Clamp(Position, 0.0, SequenceLength);
		}

		return static_cast<float>(Position);
	}

private:
	// Makes the time position at AnchorTime equal PositionAtAnchor while Position keeps the requested start, so elapsed
	// time stays in double precision. At play rate zero the anchor holds the constant offset from Position instead.
	void Rebase(double AnchorTime, double PositionAtAnchor)
	{
		const float Position = bBlendSpace ? BlendSpace.Position : Auto.Position;
		double& AnchorTimestamp = bBlendSpace ? BlendSpace.AnchorTimestamp : Auto.AnchorTimestamp;
		const float PlayRate = GetPlayRate();
		AnchorTimestamp = PlayRate != 0.0f ? AnchorTime - (PositionAtAnchor - Position) / PlayRate : PositionAtAnchor - Position;
	}

	uint32 SequenceIndex        : 16 = 0;
	uint32 RootMotionBlend      : 1 = 0;
	uint32 ManualRootMotion     : 1 = 0;
	uint32 UnusedBits           : 2 = 0;
	uint32 LoopMode             : 1 = 0;
	uint32 bAutoPlay            : 1 = 0;
	uint32 bBlendSpace          : 1 = 0;
	uint32 bMirrorPose          : 1 = 0;
	uint32 PatchFlags           : 8 = 0;

	FFloat16 BlendTime = FFloat16(0.0f);
	FFloat16 LayerWeight = FFloat16(1.0f);

	union
	{
		struct
		{
			double AnchorTimestamp;
			float Position;
			FFloat16 PlayRate;
		} Auto;

		struct
		{
			float Position;
		} Manual;

		struct
		{
			double AnchorTimestamp;
			float Position;
			uint32 Samples[3];
			FFloat16 PlayRate;
			FFloat16 BlendPosition[2];
			uint8 NumSamples : 7;
			uint8 bLegacyCycleLength : 1;
			uint8 BlendSpaceIndex;
		} BlendSpace = {};
	};

	friend class FAnimSequenceTransformProvider;
};

inline FArchive& operator <<(FArchive& Ar, FAnimSequenceTrackPackedData& Data)
{
	Data.Serialize(Ar);
	return Ar;
}

using FAnimSequenceTrackPool = TAnimTrackPool<FAnimSequenceTrackPackedData>;

struct FAnimSequenceTrackEvaluation
{
	const FAnimSequenceTrackPackedData* Requests[2] = { nullptr, nullptr };
	double TimePositions[2] = { 0.0, 0.0 };
	int32 NumRequests = 0;
	float BlendWeight = 0.0f;
	float LayerWeight = 1.0f;
	bool bPoseMirrored = false;
};

struct FAnimSequenceTrackBlendState
{
	FAnimSequenceTrackPackedData Source;
	FAnimSequenceTrackPackedData PrevTarget;
	double StartTime = 0.0;

	// Owner, set when stored.
	uint32 TrackIndex = 0;

	FFloat16 Duration = FFloat16(0.0f);
	uint8 LayerIndex = 0;
	bool bHasPrevTarget = false;
};

/**
 * Track playback rules, shared by the renderer, the game-thread tracker and tests. A track layer plays its Target, the
 * latest request, optionally blending from a blend state.
 * - MakeTransitionBlendState: the blend state after a game-side request becomes the Target.
 * - Evaluate: what a track layer plays at a given time.
 *
 * Every change made during a frame takes effect at the previous world time, and keeps the pose displayed then:
 * - Replace blends from the old Target to the new one over the blend time.
 * - Position, LayerWeight, MirrorPose, or a request without flags changes the Target instantly. A running blend keeps
 *   playing toward the new Target; otherwise the change is a zero-length blend.
 * - PlayRate continues both the Target and the blending Source from their displayed positions.
 * - LoopMode applies to the Target only; the Source keeps playing as displayed. A blend space loop mode change is
 *   instant.
 *
 * As a result, the previous-frame pose is simply the current state evaluated at the previous frame time, with no
 * history kept. A track patched by two batches before an evaluation has no previous pose. A blend state is freed once
 * the previous frame time is past the end of its blend.
 */
namespace UE::AnimSequenceTrack
{
	// Game and render frame times come from different threads and agree to within this tolerance.
	inline constexpr double AnchorTimeTolerance = 1.0e-6;

	// PreviousTarget is null on activation, PreviousBlendState null without a blend.
	[[nodiscard]] ENGINE_API TOptional<FAnimSequenceTrackBlendState> MakeTransitionBlendState(
		const FAnimSequenceTrackPackedData& Request,
		const FAnimSequenceTrackPackedData* PreviousTarget,
		const FAnimSequenceTrackBlendState* PreviousBlendState,
		double AnchorTime,
		bool bBlendingEnabled);

	// bBeforePatch evaluates the pose displayed before the latest patch (a previous-frame evaluation in its window).
	inline float GetBlendWeight(bool bHasSource, double StartTime, float Duration, double Time, bool bBeforePatch)
	{
		if (!bHasSource)
		{
			return 1.0f;
		}

		if (bBeforePatch && Time <= StartTime + AnchorTimeTolerance)
		{
			return 0.0f;
		}

		return Duration > 0.0f ? FMath::Clamp(static_cast<float>((Time - StartTime) / Duration), 0.0f, 1.0f) : 1.0f;
	}

	inline FAnimSequenceTrackEvaluation Evaluate(
		const FAnimSequenceTrackPackedData& Target,
		const FAnimSequenceTrackPackedData* Source,
		double StartTime,
		float Duration,
		double Time,
		bool bBeforePatch)
	{
		FAnimSequenceTrackEvaluation Result;
		const float BlendWeight = GetBlendWeight(Source != nullptr, StartTime, Duration, Time, bBeforePatch);

		if (BlendWeight >= 1.0f)
		{
			Result.Requests[0] = &Target;
			Result.NumRequests = 1;
		}
		else if (BlendWeight <= 0.0f)
		{
			Result.Requests[0] = Source;
			Result.NumRequests = 1;
		}
		else
		{
			Result.Requests[0] = Source;
			Result.Requests[1] = &Target;
			Result.NumRequests = 2;
			Result.BlendWeight = BlendWeight;
		}

		for (int32 RequestIndex = 0; RequestIndex < Result.NumRequests; ++RequestIndex)
		{
			Result.TimePositions[RequestIndex] = Result.Requests[RequestIndex]->GetTimePosition(Time);
		}

		Result.LayerWeight = Result.Requests[Result.NumRequests - 1]->GetLayerWeight();
		Result.bPoseMirrored = Result.Requests[Result.NumRequests - 1]->IsPoseMirrored();
		return Result;
	}

	inline bool IsBlendExpired(double StartTime, float Duration, double PreviousTime)
	{
		return PreviousTime > StartTime + Duration + AnchorTimeTolerance;
	}

	// Matches UBlendSpace::GetAnimationLengthFromSampleData. Float, so every caller maps cycle times with the same value.
	inline float GetBlendSpaceCycleLength(const FAnimSequenceTrackPackedData& Request, TFunctionRef<float(uint16 SequenceIndex)> GetSequenceLength)
	{
		const bool bLegacy = Request.UsesLegacyCycleLength();
		double WeightedSum = 0.0;
		double AnimatingWeight = 0.0;

		for (uint32 SampleIndex = 0; SampleIndex < Request.GetNumSamples(); ++SampleIndex)
		{
			const double Weight = Request.GetSampleWeight(SampleIndex).GetFloat();
			const double Length = GetSequenceLength(Request.GetSampleSequenceIndex(SampleIndex));
			if (bLegacy)
			{
				WeightedSum += Weight * Length;
			}
			else
			{
				WeightedSum += Length > 0.0 ? Weight / Length : 0.0;
			}
			AnimatingWeight += Weight;
		}

		if (WeightedSum <= 0.0 || AnimatingWeight <= 0.0)
		{
			return 0.0f;
		}
		return static_cast<float>(bLegacy ? WeightedSum / AnimatingWeight : AnimatingWeight / WeightedSum);
	}

	inline double GetBlendSpacePhase(EAnimSequenceTrackLoopMode LoopMode, double CycleTime, double CycleLength)
	{
		const double Cycles = CycleTime / CycleLength;
		return LoopMode == EAnimSequenceTrackLoopMode::Loop ? Cycles - FMath::FloorToDouble(Cycles) : FMath::Clamp(Cycles, 0.0, 1.0);
	}

	inline double GetBlendSpaceSampleTime(const FAnimSequenceTrackPackedData& Request, double CycleTime, double CycleLength, float SampleLength)
	{
		return CycleLength > 0.0 ? GetBlendSpacePhase(Request.GetLoopMode(), CycleTime, CycleLength) * SampleLength : CycleTime;
	}

	inline void ReanchorBlendSpace(FAnimSequenceTrackPackedData& InOutResolved, const FAnimSequenceTrackPackedData& Displayed, double AnchorTime, TFunctionRef<float(uint16 SequenceIndex)> GetSequenceLength)
	{
		if (EnumHasAnyFlags(InOutResolved.GetPatchFlags(), EAnimSequenceTrackPatchFlags::Replace))
		{
			return;
		}

		const float DisplayedCycleLength = GetBlendSpaceCycleLength(Displayed, GetSequenceLength);
		const float ResolvedCycleLength = GetBlendSpaceCycleLength(InOutResolved, GetSequenceLength);
		if (DisplayedCycleLength <= 0.0f || ResolvedCycleLength <= 0.0f || DisplayedCycleLength == ResolvedCycleLength)
		{
			return;
		}

		const double Phase = GetBlendSpacePhase(InOutResolved.GetLoopMode(), InOutResolved.GetTimePosition(AnchorTime), DisplayedCycleLength);
		InOutResolved.SetBlendSpaceCycleTime(AnchorTime, Phase * ResolvedCycleLength);
	}
}

class FAnimSequenceTrackRenderData
{
public:
	FAnimSequenceTrackRenderData() = default;

	explicit FAnimSequenceTrackRenderData(const FAnimSequenceTrackPackedData& InTarget)
		: Target(InTarget)
	{
	}

	const FAnimSequenceTrackPackedData& GetTarget() const
	{
		return Target;
	}

private:
	static constexpr uint32 NoBlendState = (1u << 31) - 1;

	FAnimSequenceTrackPackedData Target;

	// Evaluation window of the latest patch, and whether the pose displayed before that window is unknown because the
	// track was activated or patched more than once in it.
	uint32 PatchWindow = 0;
	uint32 BlendStateIndex : 31 = NoBlendState;
	uint32 bNoPreviousPose : 1 = 0;

	friend class FAnimSequenceTransformProviderRenderData;
};

using FAnimSequenceTrackRenderPool = TAnimTrackPool<FAnimSequenceTrackRenderData>;

enum class EAnimSequenceSlotBoundsState : uint8
{
	// No bounds: the variant is not tracked or has not been resolved.
	Unresolved,
	// Cooked, cached, or produced by a completed GPU fit.
	Exact,
	// Provisional seed waiting on the GPU fit for its generation.
	Pending,
	// Provisional seed kept because its fit was rejected; no further fit is requested.
	Approximate,
};

/** Bounds of one slot variant. Only the factories and ApplyFitResult change it, so invalid state combinations cannot be written. */
struct FAnimSequenceSlotBounds
{
	static FAnimSequenceSlotBounds MakeExact(const FBoxSphereBounds& InBounds)
	{
		FAnimSequenceSlotBounds Result;
		Result.Bounds = InBounds;
		Result.State = EAnimSequenceSlotBoundsState::Exact;
		return Result;
	}

	static FAnimSequenceSlotBounds MakePending(const FBoxSphereBounds& Seed, uint32 InGeneration)
	{
		check(InGeneration != 0u);
		FAnimSequenceSlotBounds Result;
		Result.Bounds = Seed;
		Result.Generation = InGeneration;
		Result.State = EAnimSequenceSlotBoundsState::Pending;
		return Result;
	}

	/** Applies the one result of this variant's fit; null bounds mean the fit was rejected. False for a stale or unknown fit. */
	bool ApplyFitResult(uint32 ResultGeneration, const FBoxSphereBounds* AcceptedBounds)
	{
		if (State != EAnimSequenceSlotBoundsState::Pending || Generation != ResultGeneration)
		{
			return false;
		}

		Generation = 0;
		if (AcceptedBounds)
		{
			Bounds = *AcceptedBounds;
			State = EAnimSequenceSlotBoundsState::Exact;
		}
		else
		{
			State = EAnimSequenceSlotBoundsState::Approximate;
		}
		return true;
	}

	EAnimSequenceSlotBoundsState GetState() const { return State; }
	const FBoxSphereBounds& GetBounds() const { return Bounds; }
	bool IsResolved() const { return State != EAnimSequenceSlotBoundsState::Unresolved; }
	bool IsExact() const { return State == EAnimSequenceSlotBoundsState::Exact; }
	bool IsPending() const { return State == EAnimSequenceSlotBoundsState::Pending; }

	/** Zero unless a fit is pending. */
	uint32 GetPendingGeneration() const { return Generation; }

private:
	FBoxSphereBounds Bounds = FBoxSphereBounds(ForceInitToZero);
	uint32 Generation = 0;
	EAnimSequenceSlotBoundsState State = EAnimSequenceSlotBoundsState::Unresolved;
};

struct FAnimSequenceSlotData
{
	// Bounds of the entry's pose as declared.
	FAnimSequenceSlotBounds Bounds;

	// Bounds of the opposite mirror state, tracked only when pose mirroring can mirror.
	FAnimSequenceSlotBounds OppositeMirrorBounds;

	bool bUserAllocated = false;

	void SetData(const FAnimSequenceSlotData& Other)
	{
		*this = Other;
	}

	friend FArchive& operator<<(FArchive& Ar, FAnimSequenceSlotData& Data)
	{
		// Ownership is authoritative. Bounds are rebuilt from snapshot inputs.
		Ar << Data.bUserAllocated;
		return Ar;
	}
};

struct FAnimSequenceBoundsCacheKey
{
	TObjectKey<UAnimSequence> Sequence;
	EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;

	/** Whether the swept pose was actually mirrored, not whether mirroring was requested. */
	bool bMirrored = false;

	bool operator==(const FAnimSequenceBoundsCacheKey& Other) const
	{
		return Sequence == Other.Sequence && RootMotionMode == Other.RootMotionMode && bMirrored == Other.bMirrored;
	}

	friend uint32 GetTypeHash(const FAnimSequenceBoundsCacheKey& Key)
	{
		return HashCombine(GetTypeHash(Key.Sequence), HashCombine(uint32(Key.RootMotionMode), uint32(Key.bMirrored)));
	}
};

/** One completed GPU fit. It targets a slot, a variant and a generation; generations are unique per instance, so a result for a released or re-resolved slot never matches. */
struct FAnimSequenceTransformProviderBoundsResult
{
	FBoxSphereBounds Bounds = FBoxSphereBounds(ForceInitToZero);
	int32 SequenceIndex = INDEX_NONE;
	uint32 Generation = 0;

	// The requested mirror state, which routes the result to its slot variant.
	bool bMirrored = false;

	// Whether the fitted pose was actually mirrored, which keys the exact bounds cache.
	bool bPoseMirrored = false;

	bool bHasAcceptedShapes = false;
};

/** Decides the bounds of instance slots: source precedence, fit generations, and the cache of exact bounds. */
class FAnimSequenceBoundsCache
{
public:
	struct FContext
	{
		// Whether the mirror table resolves against the skinned asset (FAnimSequenceMirrorSnapshot::CanResolve).
		bool bCanMirror = false;
		bool bPoseMirroring = false;

		// Provisional bounds for variants without exact bounds.
		FBoxSphereBounds Seed = FBoxSphereBounds(ForceInitToZero);
	};

	static FAnimSequenceBoundsCacheKey MakeKey(const UAnimSequence* Sequence, EAnimSequenceRootMotionMode RootMotionMode, bool bPoseMirrored);

	void ResetCache() { ExactBoundsByKey.Reset(); }
	void AddExactBounds(const FAnimSequenceBoundsCacheKey& Key, const FBoxSphereBounds& InBounds) { ExactBoundsByKey.Add(Key, InBounds); }
	const FBoxSphereBounds* FindExactBounds(const FAnimSequenceBoundsCacheKey& Key) const { return ExactBoundsByKey.Find(Key); }

	/**
	 * With ApplyFitResult, the only writer of slot bounds. Resolves both variants: exact from the cache, otherwise the seed
	 * with a new generation for the GPU fit. Returns false when the declared variant has neither.
	 */
	bool ResolveSlot(FAnimSequenceSlotData& Slot, const FAnimSequenceTransformProviderSequence& Entry, const FContext& Context);

	/** Applies one fit result to the variant it targets. Returns whether the slot changed. */
	bool ApplyFitResult(FAnimSequenceSlotData& Slot, const FAnimSequenceTransformProviderSequence& Entry, const FContext& Context, const FAnimSequenceTransformProviderBoundsResult& Result);

	/** The next generation to hand out. Serialized by the instance so generations stay unique across reloads. */
	uint32 GetNextGeneration() const { return NextGeneration; }

	/** Restores a serialized counter. It never moves backwards, so a stale value cannot reissue a generation still in flight. */
	void RestoreNextGeneration(uint32 InNextGeneration) { NextGeneration = FMath::Max(NextGeneration, InNextGeneration); }

private:
	uint32 NextGeneration = 1;

	FAnimSequenceSlotBounds ResolveVariant(const FAnimSequenceTransformProviderSequence& Entry, bool bPoseMirrored, const FContext& Context);

	TMap<FAnimSequenceBoundsCacheKey, FBoxSphereBounds> ExactBoundsByKey;
};

using FAnimSequenceSlotPool = TAnimTrackPool<FAnimSequenceSlotData>;

UCLASS(BlueprintType, MinimalAPI)
class UAnimSequenceTransformProviderLayerStack : public UDataAsset
{
	GENERATED_BODY()

public:
	UAnimSequenceTransformProviderLayerStack()
	{
		Layers.Emplace();
	}

	const TArray<FAnimSequenceTransformProviderLayer>& GetLayers() const
	{
		return Layers;
	}

	void SetLayers(const TArray<FAnimSequenceTransformProviderLayer>& InLayers)
	{
		Layers = InLayers;
	}

	int32 GetNumLayers() const
	{
		return Layers.Num();
	}

#if WITH_EDITOR
	virtual FText GetDisplayNameText() const override
	{
		return NSLOCTEXT("AnimSequenceTransformProvider", "LayerStackDesc", "Animation Layer Stack");
	}

	ENGINE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Layers, meta = (AllowPrivateAccess = "true"))
	TArray<FAnimSequenceTransformProviderLayer> Layers;
};

UCLASS(BlueprintType, MinimalAPI)
class UAnimSequenceTransformProviderSequenceList : public UDataAsset
{
	GENERATED_BODY()

public:
	const TArray<FAnimSequenceTransformProviderSequence>& GetSequences() const
	{
		return Sequences;
	}

	void SetSequences(const TArray<FAnimSequenceTransformProviderSequence>& InSequences)
	{
		Sequences = InSequences;
	}

#if WITH_EDITOR
	virtual FText GetDisplayNameText() const override
	{
		return NSLOCTEXT("AnimSequenceTransformProvider", "SequenceListDesc", "Animation Sequence List");
	}

	ENGINE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Sequences, meta = (AllowPrivateAccess = "true"))
	TArray<FAnimSequenceTransformProviderSequence> Sequences;
};

UCLASS(BlueprintType, MinimalAPI)
class UAnimSequenceTransformProviderBlendSpaceList : public UDataAsset
{
	GENERATED_BODY()

public:
	const TArray<FAnimSequenceTransformProviderBlendSpace>& GetBlendSpaces() const
	{
		return BlendSpaces;
	}

	void SetBlendSpaces(const TArray<FAnimSequenceTransformProviderBlendSpace>& InBlendSpaces)
	{
		BlendSpaces = InBlendSpaces;
	}

#if WITH_EDITOR
	virtual FText GetDisplayNameText() const override
	{
		return NSLOCTEXT("AnimSequenceTransformProvider", "BlendSpaceListDesc", "Animation Blend Space List");
	}

	ENGINE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = BlendSpaces, meta = (AllowPrivateAccess = "true"))
	TArray<FAnimSequenceTransformProviderBlendSpace> BlendSpaces;
};

struct FAnimSequenceTransformProviderRenderLayer
{
	FAnimSequenceTrackRenderPool Tracks;
	FAnimSequenceTransformProviderLayer Layer;
	float Weight = 1.0f;
};

class FAnimSequenceTransformProviderRenderData
{
public:
	ENGINE_API ~FAnimSequenceTransformProviderRenderData();

	TArrayView<FAnimSequenceTransformProviderRenderLayer> GetLayers()
	{
		return Layers;
	}

	TConstArrayView<FAnimSequenceTransformProviderRenderLayer> GetLayers() const
	{
		return Layers;
	}

	int32 GetNumLayers() const
	{
		return Layers.Num();
	}

	uint32 GetMeshSpaceMask() const
	{
		return MeshSpaceMask;
	}

	uint32 GetLayerModeMask() const
	{
		return LayerModeMask;
	}

	bool IsTrackActive(int32 TrackIndex, int32 LayerIndex) const
	{
		return (LayerIndex == 0 || Layers[LayerIndex].Weight > 0.0f) && Layers[LayerIndex].Tracks.IsActiveIndex(TrackIndex);
	}

	int32 GetNumActiveLayers(int32 TrackIndex) const
	{
		int32 Count = 0;
		for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); LayerIndex++)
		{
			Count += IsTrackActive(TrackIndex, LayerIndex) ? 1 : 0;
		}
		return Count;
	}

	void Patch(TArray<FAnimSequenceTrackPool::FPatch>&& InPatches, TArray<FAnimSequenceTransformProviderRenderLayer>&& InLayers, double AnchorTime);

	// Repeated renders of the same frame keep its times, but a patch between them still starts a new patch window.
	void BeginEvaluation(double Time, uint64 FrameNumber)
	{
		const FEvaluationStep Step = GetEvaluationStep(FrameNumber);
		PreviousEvaluationTime = Step.PreviousTime;
		EvaluationWindow = Step.Window;

		if (Step.bNewFrame)
		{
			EvaluationTime = Time;
			EvaluationFrameNumber = FrameNumber;
			RetireBlendStates(PreviousEvaluationTime);
		}
		bPatchedSinceEvaluation = false;
	}

	int32 GetNumBlendStates() const
	{
		return BlendStates.Num();
	}

	// Null when the active track layer has no blend.
	const FAnimSequenceTrackBlendState* FindBlendState(int32 TrackIndex, int32 LayerIndex) const
	{
		return FindBlendState(Layers[LayerIndex].Tracks.GetData(TrackIndex));
	}

	// A blend whose Source plays the sequence index and may be read by the next evaluation of the frame, or null.
	const FAnimSequenceTrackBlendState* FindBlendFromSequence(int32 SequenceIndex, uint64 FrameNumber) const;

	double GetEvaluationTime() const
	{
		return EvaluationTime;
	}

	double GetPreviousEvaluationTime() const
	{
		return PreviousEvaluationTime;
	}

	FAnimSequenceTrackEvaluation EvaluateTrack(int32 TrackIndex, int32 LayerIndex, bool bPrevious) const
	{
		const FAnimSequenceTrackRenderData& Track = Layers[LayerIndex].Tracks.GetData(TrackIndex);
		const FAnimSequenceTrackBlendState* BlendState = FindBlendState(Track);

		return UE::AnimSequenceTrack::Evaluate(
			GetTarget(Track, BlendState, bPrevious),
			BlendState ? &BlendState->Source : nullptr,
			BlendState ? BlendState->StartTime : 0.0,
			BlendState ? BlendState->Duration.GetFloat() : 0.0f,
			bPrevious ? PreviousEvaluationTime : EvaluationTime,
			bPrevious && IsPatchedThisWindow(Track));
	}

	uint32 GetNumSamples(int32 TrackIndex, int32 LayerIndex, bool bPrevious) const
	{
		const FAnimSequenceTrackRenderData& Track = Layers[LayerIndex].Tracks.GetData(TrackIndex);
		const FAnimSequenceTrackBlendState* BlendState = FindBlendState(Track);
		const uint32 NumTargetSamples = GetTarget(Track, BlendState, bPrevious).GetNumSamples();
		if (!BlendState)
		{
			return NumTargetSamples;
		}

		const double Time = bPrevious ? PreviousEvaluationTime : EvaluationTime;
		const float BlendWeight = UE::AnimSequenceTrack::GetBlendWeight(true, BlendState->StartTime, BlendState->Duration.GetFloat(), Time, bPrevious && IsPatchedThisWindow(Track));
		return (BlendWeight < 1.0f ? BlendState->Source.GetNumSamples() : 0u) + (BlendWeight > 0.0f ? NumTargetSamples : 0u);
	}

	bool HasPreviousPose(int32 TrackIndex, int32 LayerIndex) const
	{
		return HasPreviousPose(Layers[LayerIndex].Tracks.GetData(TrackIndex), EvaluationWindow, PreviousEvaluationTime);
	}

	// The previous pose of a track is evaluated only when every active layer has one.
	bool HasPreviousPose(int32 TrackIndex) const
	{
		return HasPreviousPose(TrackIndex, EvaluationWindow, PreviousEvaluationTime);
	}

	// Patched since the previous evaluation.
	bool IsPatchedThisWindow(int32 TrackIndex, int32 LayerIndex) const
	{
		return IsPatchedThisWindow(Layers[LayerIndex].Tracks.GetData(TrackIndex));
	}

	// The latest patch started a new blend from the displayed Target instead of keeping a running one.
	bool HasBlendStartedThisWindow(int32 TrackIndex, int32 LayerIndex) const
	{
		const FAnimSequenceTrackRenderData& Track = Layers[LayerIndex].Tracks.GetData(TrackIndex);
		const FAnimSequenceTrackBlendState* BlendState = FindBlendState(Track);
		return IsPatchedThisWindow(Track) && BlendState && !BlendState->bHasPrevTarget && BlendState->StartTime + UE::AnimSequenceTrack::AnchorTimeTolerance >= PreviousEvaluationTime;
	}

private:
	// The previous time and patch window an evaluation of the frame number uses.
	struct FEvaluationStep
	{
		double PreviousTime = UnsetTime;
		uint32 Window = 0;
		bool bNewFrame = false;
	};

	FEvaluationStep GetEvaluationStep(uint64 FrameNumber) const
	{
		const bool bNewFrame = FrameNumber != EvaluationFrameNumber;

		FEvaluationStep Step;
		Step.PreviousTime = bNewFrame ? EvaluationTime : PreviousEvaluationTime;
		Step.Window = (bNewFrame || bPatchedSinceEvaluation) ? EvaluationWindow + 1 : EvaluationWindow;
		Step.bNewFrame = bNewFrame;
		return Step;
	}

	static bool HasPreviousPose(const FAnimSequenceTrackRenderData& Track, uint32 Window, double PreviousTime)
	{
		return PreviousTime != UnsetTime && !(Track.PatchWindow == Window && Track.bNoPreviousPose);
	}

	bool HasPreviousPose(int32 TrackIndex, uint32 Window, double PreviousTime) const
	{
		for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); ++LayerIndex)
		{
			if (IsTrackActive(TrackIndex, LayerIndex) && !HasPreviousPose(Layers[LayerIndex].Tracks.GetData(TrackIndex), Window, PreviousTime))
			{
				return false;
			}
		}

		return true;
	}

	bool IsPatchedThisWindow(const FAnimSequenceTrackRenderData& Track) const
	{
		return Track.PatchWindow == EvaluationWindow;
	}

	const FAnimSequenceTrackPackedData& GetTarget(const FAnimSequenceTrackRenderData& Track, const FAnimSequenceTrackBlendState* BlendState, bool bPrevious) const
	{
		return (bPrevious && BlendState && BlendState->bHasPrevTarget && IsPatchedThisWindow(Track)) ? BlendState->PrevTarget : Track.GetTarget();
	}

	const FAnimSequenceTrackBlendState* FindBlendState(const FAnimSequenceTrackRenderData& Track) const
	{
		return Track.BlendStateIndex != FAnimSequenceTrackRenderData::NoBlendState ? &BlendStates[Track.BlendStateIndex] : nullptr;
	}

	ENGINE_API void RetireBlendStates(double PreviousTime);
	void PatchTrack(int32 LayerIndex, int32 TrackIndex, FAnimSequenceTrackRenderData& Track, const FAnimSequenceTrackPackedData& Request, double AnchorTime, bool bWasActive, bool bBlendingEnabled);
	void FreeBlendState(FAnimSequenceTrackRenderData& Track);
	void PatchSequenceSlots(const FAnimSequenceSlotPool::FPatch& Patch, TConstArrayView<FAnimSequenceTransformProviderRenderSequence> Entries);
	void InsertProxy(FInstancedSkinningSceneExtensionProxy* Proxy);
	void RemoveProxy(FInstancedSkinningSceneExtensionProxy* Proxy);
	void InsertProviderProxy(FAnimSequenceTransformProviderProxy* Proxy);
	void RemoveProviderProxy(FAnimSequenceTransformProviderProxy* Proxy);

	static constexpr double UnsetTime = -DBL_MAX;

	TArray<FAnimSequenceTransformProviderRenderLayer> Layers;
	Experimental::TRobinHoodHashSet<FInstancedSkinningSceneExtensionProxy*> ExtensionProxies;
	Experimental::TRobinHoodHashSet<FAnimSequenceTransformProviderProxy*> ProviderProxies;
	double EvaluationTime = UnsetTime;
	double PreviousEvaluationTime = UnsetTime;
	uint64 EvaluationFrameNumber = MAX_uint64;
	uint32 EvaluationWindow = 0;
	bool bPatchedSinceEvaluation = false;
	TSparseArray<FAnimSequenceTrackBlendState> BlendStates;
	uint32 MeshSpaceMask = 0;
	uint32 LayerModeMask = 0;
	std::atomic<uint64> AppliedSubmitSerial{ 0 };

	friend class FAnimSequenceTransformProviderProxy;
	friend class UAnimSequenceTransformProviderDataInstance;
};

class FAnimSequenceTransformProviderProxy : public FTransformProviderRenderProxy
{
	ENGINE_API FAnimSequenceTransformProviderProxy(TConstArrayView<FAnimSequenceTransformProviderRenderSequence> Sequences, FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy, FAnimSequenceMirrorSnapshot&& MirrorSnapshot, bool bEnablePoseMirroring, EAnimSequenceBoundsQuality BoundsQuality, UAnimSequenceTransformProviderDataInstance* BoundsOwner);
	ENGINE_API FAnimSequenceTransformProviderProxy(TConstArrayView<FAnimSequenceTransformProviderRenderSequence> Sequences, FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy, FAnimSequenceTransformProviderRenderData& RenderData, FAnimSequenceMirrorSnapshot&& MirrorSnapshot, bool bEnablePoseMirroring, EAnimSequenceBoundsQuality BoundsQuality, UAnimSequenceTransformProviderDataInstance* BoundsOwner);
	ENGINE_API ~FAnimSequenceTransformProviderProxy();

public:
	virtual void CreateRenderThreadResources(FSceneInterface& Scene, FRHICommandListBase& RHICmdList) override;
	virtual void DestroyRenderThreadResources() override;

	TConstArrayView<FAnimSequenceTransformProviderRenderSequence> GetSequences() const
	{
		return Sequences;
	}

	FInstancedSkinningSceneExtensionProxy* GetSceneExtensionProxy() const
	{
		return SceneExtensionProxy;
	}

	const FAnimSequenceMirrorSnapshot& GetMirrorSnapshot() const
	{
		return MirrorSnapshot;
	}

	bool IsPoseMirroringEnabled() const
	{
		return bEnablePoseMirroring;
	}

	FAnimSequenceTransformProviderRenderData* GetRenderData() const
	{
		return RenderData;
	}

	EAnimSequenceBoundsQuality GetBoundsQuality() const
	{
		return BoundsQuality;
	}

	UAnimSequenceTransformProviderDataInstance* GetBoundsOwner() const
	{
		return BoundsOwner;
	}

	TConstArrayView<FAnimSequenceTransformProviderRenderLayer> GetLayers() const
	{
		return RenderData->GetLayers();
	}

	int32 GetNumLayers() const
	{
		return RenderData->GetNumLayers();
	}

private:
	void ApplySlotPatch(const FAnimSequenceSlotPool::FPatch& Patch, TConstArrayView<FAnimSequenceTransformProviderRenderSequence> Entries);

	TArray<FAnimSequenceTransformProviderRenderSequence> Sequences;
	FAnimSequenceTransformProviderRenderData* RenderData = nullptr;
	FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy = nullptr;
	const USkinnedAsset* SkinnedAsset = nullptr;
	IAnimSequenceTransformProvider* AnimSequenceTransformProvider = nullptr;
	FAnimSequenceMirrorSnapshot MirrorSnapshot;
	const bool bEnablePoseMirroring = false;
	bool bOwnsRenderData = false;
	EAnimSequenceBoundsQuality BoundsQuality = EAnimSequenceBoundsQuality::Conservative;
	UAnimSequenceTransformProviderDataInstance* BoundsOwner = nullptr;

	friend class UAnimSequenceTransformProviderDataInstance;
	friend class UAnimSequenceTransformProviderData;
	friend class FAnimSequenceTransformProviderRenderData;
};

class IAnimSequenceTransformProvider
{
public:
	virtual ~IAnimSequenceTransformProvider() = default;

	virtual void RegisterProxy(FAnimSequenceTransformProviderProxy* Proxy) {}
	virtual void UnregisterProxy(FAnimSequenceTransformProviderProxy* Proxy) {}

	virtual void RegisterProxySequence(FAnimSequenceTransformProviderProxy* Proxy, int32 SequenceIndex) {}
	virtual void UnregisterProxySequence(FAnimSequenceTransformProviderProxy* Proxy, int32 SequenceIndex) {}
};

struct FAnimSequenceTransformProviderCachedData
{
	TArray<FBoxSphereBounds> SequenceBounds;
	FBoxSphereBounds ConservativeBounds = FBoxSphereBounds(ForceInit);
};

inline FArchive& operator<<(FArchive& Ar, FAnimSequenceTransformProviderCachedData& CachedData)
{
	Ar << CachedData.SequenceBounds;

	// Derive conservative bounds from sequence bounds on load.
	if (Ar.IsLoading())
	{
		CachedData.ConservativeBounds = FBoxSphereBounds(ForceInit);
		for (int32 Index = 0; Index < CachedData.SequenceBounds.Num(); Index++)
		{
			CachedData.ConservativeBounds = (Index == 0)
				? CachedData.SequenceBounds[Index]
				: CachedData.ConservativeBounds + CachedData.SequenceBounds[Index];
		}
	}
	return Ar;
}

UCLASS(config = Engine, hidecategories = Object, MinimalAPI, BlueprintType)
class UAnimSequenceTransformProviderData : public UTransformProviderData
{
	GENERATED_BODY()

public:
	virtual bool IsEnabled() const override;
	virtual bool IsGpuOnly() const override { return true; }
	virtual const FGuid& GetTransformProviderID() const override;
	virtual uint32 GetUniqueAnimationCount(const USkinnedAsset* SkinnedAsset) const override;
	virtual bool UsesSkeletonBatching() const override;
	virtual bool HasAnimationBounds() const override;
	virtual bool GetAnimationBounds(uint32 AnimationIndex, FRenderBounds& OutBounds) const override;
	virtual bool HasDynamicInstanceBounds() const override;
	virtual bool IsCompiling() const override;
	virtual uint32 GetSkinningDataOffset(int32 InstanceIndex, const FTransform& ComponentTransform, const FSkinnedMeshInstanceData& InstanceData) const override;
	virtual FTransformProviderRenderProxy* CreateRenderProxy(FInstancedSkinningSceneExtensionProxy* ExtensionProxy) const override;
	virtual void BeginDestroy() override;
	virtual bool IsReadyForFinishDestroy() override;
	virtual UTransformProviderData* GetRootTransformProvider() override;
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
	virtual void BeginCacheForCookedPlatformData(const ITargetPlatform* TargetPlatform) override;
	virtual bool IsCachedCookedPlatformDataLoaded(const ITargetPlatform* TargetPlatform) override;
	virtual void ClearAllCachedCookedPlatformData() override;

	/** Try to cancel any pending async tasks. Returns true if there is no more async tasks pending, false otherwise. */
	bool TryCancelAsyncTasks();

	/** Returns false if there is currently an async task running */
	bool IsAsyncTaskComplete() const;

	/** Wait until all async tasks are complete, up to a time limit. Returns true if all tasks are completed. */
	bool WaitForAsyncTasks(float TimeLimitSeconds);
#endif

public:
	// Returns the skinned asset for the transform provider.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	USkinnedAsset* GetSkinnedAsset() const
	{
		return SkinnedAsset;
	}

	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	const TArray<struct FAnimSequenceTransformProviderSequence>& GetSequences() const
	{
		return Sequences;
	}

	// Returns the play length for a sequence.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API float GetSequencePlayLength(int32 SequenceIndex) const;

	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	const TArray<struct FAnimSequenceTransformProviderLayer>& GetLayers() const
	{
		return Layers;
	}

	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	const TArray<FAnimSequenceTransformProviderBlendSpace>& GetBlendSpaces() const
	{
		return BlendSpaces;
	}

#if WITH_EDITORONLY_DATA
	UAnimSequenceTransformProviderLayerStack* GetLayerStack() const
	{
		return LayerStack;
	}

	UAnimSequenceTransformProviderSequenceList* GetSequenceList() const
	{
		return SequenceList;
	}
#endif

	// Returns the number of layers. Always >= 1.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	int32 GetNumLayers() const
	{
		return GetLayers().Num();
	}

	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	EAnimSequenceBoundsQuality GetBoundsQuality() const
	{
		return BoundsQuality;
	}

	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	bool IsPoseMirroringEnabled() const
	{
		return bEnablePoseMirroring;
	}

#if WITH_EDITOR
	// Creates a transform provider data asset from an AnimBankData asset.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence", meta = (DevelopmentOnly))
	static ENGINE_API UAnimSequenceTransformProviderData* CreateFromAnimBankData(UAnimBankData* InAnimBankData);

	// Creates a transform provider data asset from an AnimBank asset.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence", meta = (DevelopmentOnly))
	static ENGINE_API UAnimSequenceTransformProviderData* CreateFromAnimBank(UAnimBank* InAnimBank);
#endif

protected:
	bool IsValidFor(FInstancedSkinningSceneExtensionProxy* ExtensionProxy, const FAnimSequenceMirrorSnapshot& MirrorSnapshot) const;

	/** Whether the provider contains a valid sequence entry. */
	virtual bool IsSequenceValid(int32 SequenceIndex) const;
	virtual bool IsSequenceSlotActive(int32 SequenceIndex) const;

	/** Whether the asset declares anything to play. An instance may legitimately hold none. */
	virtual bool HasAnySequences() const;

	/** Whether mirrored Blend Space samples can use the provider's mirror table. */
	bool AreBlendSpaceMirrorsCompatible() const;

	/** Flattens the sequence list into what the render proxy consumes. */
	virtual TArray<FAnimSequenceTransformProviderRenderSequence> BuildRenderSequences() const;

private:
#if WITH_EDITOR
	static void ForEachReferencingProvider(
		TFunctionRef<bool(const UAnimSequenceTransformProviderData*)> Predicate,
		TFunctionRef<void(UAnimSequenceTransformProviderData*)> Action,
		EPropertyChangeType::Type ChangeType);
	static void RebuildDependencies(TConstArrayView<UAnimSequenceTransformProviderData*> Providers);
#endif

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = TransformProvider, meta = (AllowPrivateAccess = "true", ShowOnlyInnerProperties))
	TObjectPtr<USkinnedAsset> SkinnedAsset;

	const UMirrorDataTable* GetMirrorDataTable() const
	{
		return MirrorDataTable;
	}

	UMirrorDataTable* GetMirrorDataTable()
	{
		return MirrorDataTable;
	}

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimSequenceTransformProviderSequenceList> SequenceList;
#endif

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true", EditCondition = "SequenceList == nullptr", EditConditionHides))
	TArray<struct FAnimSequenceTransformProviderSequence> Sequences;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimSequenceTransformProviderLayerStack> LayerStack;
#endif

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true", EditCondition = "LayerStack == nullptr", EditConditionHides))
	TArray<FAnimSequenceTransformProviderLayer> Layers;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAnimSequenceTransformProviderBlendSpaceList> BlendSpaceList;
#endif

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true", EditCondition = "BlendSpaceList == nullptr", EditConditionHides))
	TArray<FAnimSequenceTransformProviderBlendSpace> BlendSpaces;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMirrorDataTable> MirrorDataTable;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	bool bEnablePoseMirroring = false;

	// Enable game-thread playback tracking for blend state queries via GetPosition.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	bool bEnableBlendTracking = false;

	// Computes how far each track's animation moves the character every frame, so the caller can move the instances
	// (see PrepareRootMotion). Only sequences with Enable Root Motion and the RefPose root motion mode contribute.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = RootMotion, meta = (AllowPrivateAccess = "true"))
	bool bEnableRootMotion = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = TransformProvider, meta = (AllowPrivateAccess = "true"))
	EAnimSequenceBoundsQuality BoundsQuality = EAnimSequenceBoundsQuality::PerSequence;

	uint32 BoundsRevision = 0;

	double GetWorldTime() const;
	double GetPreviousWorldTime() const;

	FRenderCommandFence DestroyFence;

	FAnimSequenceTransformProviderCachedData CachedData;

#if WITH_EDITOR
	FIoHash CreateDerivedDataKeyHash(const ITargetPlatform* TargetPlatform, FAnimSequenceMirrorSnapshot* OutMirrorSnapshot = nullptr);
	FIoHash BeginCacheDerivedData(const ITargetPlatform* TargetPlatform);
	FAnimSequenceTransformProviderCachedData* CacheDerivedData(const ITargetPlatform* TargetPlatform);
	bool PollCacheDerivedData(const FIoHash& KeyHash) const;
	bool PollCacheDerivedData() const;
	void EndCacheDerivedData(const FIoHash& KeyHash);
	void FinishCacheDerivedData();

	FIoHash DataKeyHash;
	TMap<FIoHash, TUniquePtr<FAnimSequenceTransformProviderCachedData>> DataByPlatformKeyHash;
	TMap<FIoHash, TPimplPtr<FAnimSequenceTransformProviderBuildAsyncCacheTask>> CacheTasksByKeyHash;
	TMap<const ITargetPlatform*, FIoHash> CookedPlatformKeyHashes;
#endif

	friend class UAnimSequenceTransformProviderDataInstance;
	friend class UAnimSequenceTransformProviderBuilder;
	friend class FAnimSequenceTransformProviderBuildAsyncCacheTask;
	friend class FAnimSequenceTransformProviderCompilingManager;
	friend class UAnimSequenceTransformProviderLayerStack;
	friend class UAnimSequenceTransformProviderSequenceList;
	friend class UAnimSequenceTransformProviderBlendSpaceList;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAnimSequenceTransformProviderSnapshotTest;
	friend class FAnimSequenceTransformProviderMirrorBoundsTest;
	friend class FAnimSequenceTransformProviderSlotTombstoneTest;
	friend class FAnimSequenceTransformProviderEnableStateTest;
	friend class FAnimSequenceTransformProviderParentBoundsTest;
	friend class FAnimSequenceTransformProviderEffectiveMirrorTest;
	friend class FAnimSequenceTransformProviderBoundsMatrixTest;
	friend class FAnimSequenceTrackRootMotionLoadTest;
	friend class FAnimSequenceTrackRootMotionPoseMirrorTest;
#endif
};

UCLASS(config = Engine, hidecategories = Object, MinimalAPI, BlueprintType, Within = InstancedSkinnedMeshComponent, NotBlueprintable, NotPlaceable)
class UAnimSequenceTransformProviderDataInstance : public UAnimSequenceTransformProviderData
{
	GENERATED_BODY()

public:
	virtual bool IsEnabled() const override;
	virtual uint32 GetUniqueAnimationCount(const USkinnedAsset* SkinnedAsset) const override;
	virtual uint32 GetSkinningDataOffset(int32 InstanceIndex, const FTransform& ComponentTransform, const FSkinnedMeshInstanceData& InstanceData) const override;
	virtual bool HasAnimationBounds() const override;
	virtual bool GetAnimationBounds(uint32 AnimationIndex, FRenderBounds& OutBounds) const override;
	virtual bool IsSequenceValid(int32 SequenceIndex) const override;
	virtual bool IsSequenceSlotActive(int32 SequenceIndex) const override;
	virtual TArray<FAnimSequenceTransformProviderRenderSequence> BuildRenderSequences() const override;
	virtual bool IsCompiling() const override;
	virtual UTransformProviderData* GetRootTransformProvider() override;
	virtual FTransformProviderRenderProxy* CreateRenderProxy(FInstancedSkinningSceneExtensionProxy* ExtensionProxy) const override;
	virtual void BeginDestroy() override;
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	// Runs in the owner's deferred render update or proxy creation, never concurrently with game-thread API calls, so
	// state it shares with setters and getters needs no lock. The mutex only serializes components sharing this instance.
	virtual void SubmitChanges() override;

	// Creates an instance from a provider data asset.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	static ENGINE_API UAnimSequenceTransformProviderDataInstance* CreateAnimSequenceTransformProviderDataInstance(UAnimSequenceTransformProviderData* ProviderData, UInstancedSkinnedMeshComponent* Owner);

	// Sets the per-track weight for a layer. Multiplied with the asset's layer weight.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetLayerWeight(int32 TrackIndex, int32 LayerIndex, float Weight);

	// Returns the per-track weight for a layer, or 1.0 if invalid.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API float GetLayerWeight(int32 TrackIndex, int32 LayerIndex) const;

	// Sets the mirror table used by mirrored sequence entries and rebuilds render resources.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetMirrorDataTable(UMirrorDataTable* InMirrorDataTable);

	// Allocates a track slot across all layer pools with no animation data.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 AllocateTrack();

	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetTrackMirrored(int32 TrackIndex, bool bMirrored);

	UFUNCTION(BlueprintPure, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool IsTrackMirrored(int32 TrackIndex) const;

	// Adds a sequence and requests bounds generation. INDEX_NONE means the sequence was rejected.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 AllocateSequence(const FAnimSequenceTransformProviderSequence& Sequence);

	// Adds a sequence at an inactive slot and requests bounds generation.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool AllocateSequenceAt(int32 SequenceIndex, const FAnimSequenceTransformProviderSequence& Sequence);

	// Reassigns an existing sequence entry and requests new bounds generation.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetSequence(int32 SequenceIndex, const FAnimSequenceTransformProviderSequence& Sequence);

	// Releases a sequence added by AllocateSequence. The index remains a stable tombstone and may be reused.
	// No track may play the index or blend from it when it is released:
	// release only after a frame has been rendered past the end of such blends.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool DeallocateSequence(int32 SequenceIndex);

	// Deallocates a track across all layer pools.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool DeallocateTrack(int32 TrackIndex);

	// Sets auto play animation data on a track layer.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetAutoPlayData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackAutoPlayData& Data);

	// Sets manual animation data on a track layer.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetManualData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackManualData& Data);

	// Sets the blend space data for a track layer. The blend space index must reference a valid entry in the BlendSpaces array.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetBlendSpaceData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackBlendSpaceData& Data);

	// Updates the blend space 2D position on a track layer without resetting the animation.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetBlendSpacePosition(int32 TrackIndex, int32 LayerIndex, FVector2f Position);

	// Updates the manual position on a track layer without resetting the animation.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetManualPosition(int32 TrackIndex, int32 LayerIndex, float Position);

	// Sets the play rate on a track layer. Works for auto-play and blend space modes.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetPlayRate(int32 TrackIndex, int32 LayerIndex, float PlayRate);

	// Returns the play rate for a track layer, or 0.0 for manual mode, or 1.0 if invalid.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API float GetPlayRate(int32 TrackIndex, int32 LayerIndex) const;

	// Marks a track layer as dirty without changing any data.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void DirtyTrackLayer(int32 TrackIndex, int32 LayerIndex);

	// Sets the loop mode on a track layer.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool SetLoopMode(int32 TrackIndex, int32 LayerIndex, EAnimSequenceTrackLoopMode LoopMode);

	// Returns the loop mode for a track layer.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API EAnimSequenceTrackLoopMode GetLoopMode(int32 TrackIndex, int32 LayerIndex) const;

	// Returns the current playback position state for a track layer. Source/target blend info requires bEnableBlendTracking or bEnableRootMotion.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API FAnimSequenceTrackPosition GetPosition(int32 TrackIndex, int32 LayerIndex) const;

	// Returns the 2D blend space position for a track layer, or zero if not in blend space mode.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API FVector2f GetBlendSpacePosition(int32 TrackIndex, int32 LayerIndex) const;

	// Returns the blend space index for a track layer, or INDEX_NONE if not in blend space mode.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 GetBlendSpaceIndex(int32 TrackIndex, int32 LayerIndex) const;

	// Returns the sequence index for a track layer. Returns INDEX_NONE for blend space mode.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 GetSequenceIndex(int32 TrackIndex, int32 LayerIndex) const;

	// Returns the current playback mode for a track layer.
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API EAnimSequenceTrackMode GetTrackMode(int32 TrackIndex, int32 LayerIndex) const;

	// Whether this instance computes root motion (bEnableRootMotion on the provider data).
	UFUNCTION(BlueprintPure, Category = "TransformProviders|AnimSequence|RootMotion")
	bool IsRootMotionEnabled() const
	{
		return bEnableRootMotion;
	}

	/**
	 * Prepares this frame's root motion queries (GetRootMotion, GetRootMotions). Call it once per frame, after this
	 * frame's track changes.
	 *
	 * Every frame must follow this order: make all track changes (play, blend, scrub...), call PrepareRootMotion, query
	 * root motion, then let the instance submit its changes for rendering. Root motion depends on that submit: the
	 * instance must belong to a registered instanced skinned mesh component whose render state updates every frame.
	 * Changing a track after PrepareRootMotion in the same frame is not supported: that frame's pose would include the
	 * change but its root motion would not, and the instance would end up offset by one frame of motion.
	 */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence|RootMotion")
	ENGINE_API void PrepareRootMotion();

	/**
	 * How far a track moved during the last frame (from the previous frame's time to the current time), relative to the
	 * instance. Apply it with NewInstanceTransform = RootMotion * InstanceTransform. Computed on each call from the state
	 * set by PrepareRootMotion, and safe to call from several threads at once. A frame without queries loses that frame's
	 * motion. Returns identity (no movement) for an invalid track or when root motion is off.
	 */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence|RootMotion")
	ENGINE_API FTransform GetRootMotion(int32 TrackIndex) const;

	// GetRootMotion for every track, computed in parallel into OutRootMotions (indexed by track).
	ENGINE_API void GetRootMotions(TArray<FAnimSequenceRootMotion>& OutRootMotions) const;

	/**
	 * How far a sequence moves between two positions (in seconds, no looping), for example the movement left until the
	 * end of a section when warping toward a target. Mirrored if the sequence entry is mirrored, but not by a track's
	 * SetTrackMirrored: for a mirrored track, mirror the result with UE::AnimSequenceTrack::MirrorRootMotion.
	 *
	 * Returns identity if root motion is off, if the sequence has no root motion, or while its data is still being
	 * prepared (editor compression). In the editor, a sequence's root motion is read once and shared; later edits to that
	 * sequence (for example recompression) apply after the instances using it are recreated or reloaded.
	 */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence|RootMotion")
	ENGINE_API FTransform GetSequenceRootMotion(int32 SequenceIndex, float StartPosition, float EndPosition) const;

private:
	void MarkOwnerRenderStateDirty();
	void RecreateOwnerRenderState();
	void InitLayerPools(bool bMarkDirty = true);
	void InitializeSnapshotFromProvider(UAnimSequenceTransformProviderData* ProviderData);
	void ReconcileSnapshotDeclarationSlots();
	void RebuildSnapshotDerivedState();
#if WITH_EDITOR
	void RebuildEditedSnapshot();
#endif
	bool IsValidTrackAndLayer(int32 TrackIndex, int32 LayerIndex) const;
	bool IsAdditiveCompatible(int32 LayerIndex, const UAnimationAsset* Animation) const;
	bool IsValidSequenceInput(const UAnimSequence* Sequence, const FBoxSphereBounds& Bounds) const;
	void MarkOwnerBoundsDirty();
	void MarkSequenceDataChanged();
	ENGINE_API void EnqueueBoundsFromRenderThread(TConstArrayView<FAnimSequenceTransformProviderBoundsResult> Results);
	void DrainPendingBounds(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	bool RebuildSequenceSlotSummary();
	FBoxSphereBounds GetProvisionalBoundsSeed() const;
	bool CanMirror() const;
	FAnimSequenceBoundsCache::FContext MakeBoundsContext() const;
	void CommitSequenceSlot(int32 SlotIndex, const FAnimSequenceTransformProviderSequence& Sequence, const FAnimSequenceSlotData& SlotData);

	/** Rebuilds every slot's bounds from scratch: clears the exact cache, seeds it from the parent, then resolves each active slot. */
	void RebuildSnapshotBounds();
	void SeedBoundsFromParent();

	/** Visits the parent's cooked bounds this snapshot may reuse, keyed like the exact cache. Visits nothing while the parent compiles. */
	void ForEachParentCookedBounds(TFunctionRef<void(const FAnimSequenceBoundsCacheKey&, const FBoxSphereBounds&)> Visit) const;
	void RefreshSnapshotSequenceBounds();
	void ValidateBoundsParity(const FAnimSequenceTransformProviderSequence& Entry, const FAnimSequenceTransformProviderBoundsResult& Result) const;

	/** Source provenance only. It never overwrites snapshot state after creation. */
	UPROPERTY()
	TObjectPtr<UAnimSequenceTransformProviderData> ParentProvider;

	/** Provisional bounds for slots without exact bounds: the mesh bounds, unioned with the parent's cooked conservative bounds when usable. */
	UPROPERTY(Transient)
	FBoxSphereBounds ConservativeBoundsSeed = FBoxSphereBounds(ForceInit);

	UInstancedSkinnedMeshComponent* CachedOwnerComponent = nullptr;
	TArray<FAnimSequenceTrackPool> TrackPools;
	FAnimSequenceSlotPool SequenceSlots;
	TUniquePtr<FAnimSequenceTransformProviderRenderData> RenderData{ new FAnimSequenceTransformProviderRenderData };

	/** Cached union of runtime slot bounds, recomputed when slot occupancy changes. */
	FBoxSphereBounds SequenceBoundsUnion = FBoxSphereBounds(ForceInit);
	FAnimSequenceBoundsCache BoundsCache;

	TArray<FAnimSequenceTransformProviderBoundsResult> PendingBoundsResults;
	FDelegateHandle WorldTickEndHandle;

	/** Retains replaced sequence roots until the render-thread release patch executes. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> PendingSequenceReleases;

	/** Entries [0, FencedReleaseCount) are released once the render thread has applied submit FencedReleaseSerial. */
	int32 FencedReleaseCount = 0;
	uint64 FencedReleaseSerial = 0;
	uint64 SubmitSerial = 0;
#if !UE_BUILD_SHIPPING
	TArray<int32> SequenceSlotsReleasedSinceSubmit;
#endif

	void QueueSequenceRelease(int32 SlotIndex);
	void SignalSequenceReleaseFence();
	void CompleteSequenceReleaseFence();

	UE::FMutex SubmitChangesMutex;

	// Game-thread copy of the render-side track state. Created when bEnableBlendTracking or bEnableRootMotion is set.
	TUniquePtr<FAnimSequenceTransformProviderRenderData> TrackerData;

	struct FTrackLayerState
	{
		UE_NONCOPYABLE(FTrackLayerState);
		FTrackLayerState() = default;

		const FAnimSequenceTrackPackedData* Target = nullptr;
		const FAnimSequenceTrackBlendState* BlendState = nullptr;
		const FAnimSequenceTrackPackedData* PreviousTarget = nullptr;

		TOptional<FAnimSequenceTrackBlendState> PreviewBlendState;
	};

	void ResolveTrackLayerState(int32 TrackIndex, int32 LayerIndex, double AnchorTime, FTrackLayerState& OutState) const;

	FAnimSequenceTrackPosition DerivePosition(const FAnimSequenceTrackPackedData& Target, const FAnimSequenceTrackBlendState* BlendState, double WorldTime) const;
	float DeriveRequestPosition(const FAnimSequenceTrackPackedData& Request, double WorldTime) const;

	TPimplPtr<FAnimSequenceRootMotionState> RootMotionState;

	void InitializeLoadedTracks(double AnchorTime);
	void PrepareRootMotionAt(double AnchorTime, double EndTime);
	void BuildRootMotionState();
	void UpdateRootMotionSlot(int32 SlotIndex);
	void RetryPendingRootMotionSlots();
	FTransform EvaluateTrackRootMotion(int32 TrackIndex, double AnchorTime, double EndTime) const;

	void BuildBlendSpaceCaches();
	bool ResolveBlendSpaceSamples(FAnimSequenceTrackPackedData& Data) const;
	FAnimSequenceTrackPackedData ResolvePendingBlendSpace(const FAnimSequenceTrackPackedData& Data, double AnchorTime) const;
	bool IsBlendSpaceResolved(int32 BlendSpaceIndex) const;

	// Per-blend-space resolution data (one per BlendSpaces entry)
	struct FBlendSpaceCache
	{
		TArray<uint16> SampleToSequenceIndex;
		TArray<TWeakObjectPtr<UAnimationAsset>> SampleAnimations;
		TBitArray<> SampleMirrored;
		bool bValid = false;
	};
	TArray<FBlendSpaceCache> BlendSpaceCaches;

	bool bTrackPoolsDirty = false;
	bool bNeedsPostLoadInit = false;
	bool bAllActiveSlotsPlayable = false;

	friend class FAnimSequenceTransformProviderCompilingManager;
	friend class UAnimSequenceTransformProviderData;
	friend class UAnimSequenceTransformProviderSequenceList;
	friend class UAnimSequenceTransformProviderBuilder;
	friend class FAnimSequenceTransformProvider;
	friend class UAnimSequenceTransformProviderLayerStack;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FAnimSequenceTransformProviderSnapshotTest;
	friend class FAnimSequenceTransformProviderMirrorBoundsTest;
	friend class FAnimSequenceTransformProviderSlotTombstoneTest;
	friend class FAnimSequenceTransformProviderEnableStateTest;
	friend class FAnimSequenceTransformProviderParentBoundsTest;
	friend class FAnimSequenceTransformProviderEffectiveMirrorTest;
	friend class FAnimSequenceTransformProviderBoundsMatrixTest;
	friend class FAnimSequenceTrackRootMotionLoadTest;
	friend class FAnimSequenceTrackRootMotionPoseMirrorTest;
#endif
};
