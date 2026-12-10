// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// Copyright 2018 Nicholas Frechette. All Rights Reserved.

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Animation/AnimBoneCompressionCodec.h"

#include "ACLImpl.h"
#include "ACLDecompressionImpl.h"

THIRD_PARTY_INCLUDES_START
#if WITH_EDITORONLY_DATA
#include <acl/compression/compression_settings.h>
#include <acl/compression/track_array.h>
#include <acl/core/compressed_database.h>
#include <acl/core/iallocator.h>
#endif

#include <acl/core/compressed_tracks.h>
THIRD_PARTY_INCLUDES_END

#include "AnimBoneCompressionCodec_ACLBase.generated.h"

struct FACLCompressedAnimDataBase : public ICompressedAnimData
{
	/** Whether or not compression failed */
	bool bCompressionFailed = false;

	// ICompressedAnimData implementation
	virtual void SerializeCompressedData(UObject* DataOwner, FArchive& Ar) override;
};

struct FACLCompressedAnimData final : public FACLCompressedAnimDataBase
{
	/** Holds the compressed_tracks instance */
	TArrayView<uint8> CompressedByteStream;

	const acl::compressed_tracks* GetCompressedTracks() const { return acl::make_compressed_tracks(CompressedByteStream.GetData()); }

	// ICompressedAnimData implementation
	virtual void Bind(const TArrayView<uint8> BulkData) override { CompressedByteStream = BulkData; }
	virtual int64 GetApproxCompressedSize() const override { return CompressedByteStream.Num(); }
	virtual bool IsValid() const override;
};

/** The base codec implementation for ACL support. */
UCLASS(abstract, MinimalAPI)
class UAnimBoneCompressionCodec_ACLBase : public UAnimBoneCompressionCodec
{
	GENERATED_UCLASS_BODY()

#if WITH_EDITORONLY_DATA
	/** The compression level to use. Higher levels will be slower to compress but yield a lower memory footprint. */
	UPROPERTY(EditAnywhere, Category = "ACL Options")
	TEnumAsByte<ACLCompressionLevel> CompressionLevel;

	/** How to treat phantom tracks. Phantom tracks are not mapped to a skeleton bone. */
	UPROPERTY(EditAnywhere, Category = "ACL Options")
	ACLPhantomTrackMode PhantomTrackMode;

	/** The default virtual vertex distance for normal bones. */
	UPROPERTY(EditAnywhere, Category = "ACL Options", meta = (ClampMin = "0"))
	float DefaultVirtualVertexDistance;

	/** The virtual vertex distance for bones that requires extra accuracy. */
	UPROPERTY(EditAnywhere, Category = "ACL Options", meta = (ClampMin = "0"))
	float SafeVirtualVertexDistance;

	/** The error threshold to use when optimizing and compressing the animation sequence. */
	UPROPERTY(EditAnywhere, Category = "ACL Options", meta = (ClampMin = "0"))
	float ErrorThreshold;

	// UAnimBoneCompressionCodec implementation
	virtual bool IsHighFidelity(const FCompressibleAnimData& CompressibleAnimData) const override;
	virtual bool Compress(const FCompressibleAnimData& CompressibleAnimData, FCompressibleAnimDataResult& OutResult) override;
	virtual void PopulateDDCKey(const UE::Anim::Compression::FAnimDDCKeyArgs& KeyArgs, FArchive& Ar) override;
	virtual int64 EstimateCompressionMemoryUsage(const UAnimSequence& AnimSequence) const override;

	// Our implementation
	virtual void PostCompression(const FCompressibleAnimData& CompressibleAnimData, FCompressibleAnimDataResult& OutResult) const {}
	virtual void GetCompressionSettings(const class ITargetPlatform* TargetPlatform, acl::compression_settings& OutSettings) const PURE_VIRTUAL(UAnimBoneCompressionCodec_ACLBase::GetCompressionSettings, );
	virtual TArray<class USkeletalMesh*> GetOptimizationTargets() const { return TArray<class USkeletalMesh*>(); }
#endif

	// UAnimBoneCompressionCodec implementation
	virtual TUniquePtr<ICompressedAnimData> AllocateAnimData() const override;
	virtual void ByteSwapIn(ICompressedAnimData& AnimData, TArrayView<uint8> CompressedData, FMemoryReader& MemoryStream) const override;
	virtual void ByteSwapOut(ICompressedAnimData& AnimData, TArrayView<uint8> CompressedData, FMemoryWriter& MemoryStream) const override;

	// Indirection function pointer to support multiple output pose formats
	// Codecs that derive from this type must expose a DecompressionSettingsType for their ACL decompression settings type as well as
	// a AnimDataType.
	// and implement InitializeDecompressionContext to initialize it. They must also specify an array of function pointers for each pose type.
	// UAnimBoneCompressionCodec::SupportsPoseFormat should also be implemented.
	// Example signature:
	// ACLPLUGIN_API bool InitializeDecompressionContext(const FACLCompressedAnimDataBase& AnimData, acl::decompression_context<DecompressionSettingsType>& ACLContext) const;
	// static ACLPLUGIN_API FDecompressionFun DecompressionFunMap[NUM_ANIMATION_POSE_FORMAT_TYPES];
	using FDecompressionFun = void(*)(const UAnimBoneCompressionCodec_ACLBase* Codec, FAnimSequenceDecompressionContext& DecompContext, const UE::Anim::FAnimPoseDecompressionData& DecompressionData);

	// Default implementation for the AnimBP pose format
	template<class CodecObjectType>
	static void DecompressPose_AnimBP(const UAnimBoneCompressionCodec_ACLBase* Codec, FAnimSequenceDecompressionContext& DecompContext, const UE::Anim::FAnimPoseDecompressionData& DecompressionData);
};

template<class CodecObjectType>
inline void UAnimBoneCompressionCodec_ACLBase::DecompressPose_AnimBP(const UAnimBoneCompressionCodec_ACLBase* Codec, FAnimSequenceDecompressionContext& DecompContext, const UE::Anim::FAnimPoseDecompressionData& DecompressionData)
{
	using DecompressionSettingsType = typename CodecObjectType::DecompressionSettingsType;
	using AnimDataType = typename CodecObjectType::AnimDataType;

	const CodecObjectType* ThisCodec = static_cast<const CodecObjectType*>(Codec);
	const AnimDataType& AnimData = static_cast<const AnimDataType&>(DecompContext.CompressedAnimData);

	acl::decompression_context<DecompressionSettingsType> ACLContext;
	if (!ThisCodec->InitializeDecompressionContext(AnimData, ACLContext))
	{
		return;
	}

	const acl::compressed_tracks* CompressedClipData = ACLContext.get_compressed_tracks();
	check(CompressedClipData != nullptr && CompressedClipData->is_valid(false).empty());

	const float Time = DecompContext.GetEvaluationTime();

	// Seek first, we'll start prefetching ahead right away
	ACLContext.seek(Time, get_rounding_policy(DecompContext.Interpolation));

	TArrayView<FTransform> OutAtoms = MakeArrayView((FTransform*)DecompressionData.GetPoseBufferData(), DecompressionData.GetNumBones());

	const FAtomIndices* TrackToAtomsMap = BuildTrackToAtomsMap(CompressedClipData, DecompressionData.GetRotationPairs(), DecompressionData.GetTranslationPairs(), DecompressionData.GetScalePairs());

	// We will decompress the whole pose even if we only care about a smaller subset of bone tracks.
	// This ensures we read the compressed pose data once, linearly.

	// See [Bind pose stripping] for details
	// Are we non-additive?
	if (CompressedClipData->get_default_scale() != 0)
	{
		// Non-additive anim sequences must write out the bind pose for default sub-tracks since they
		// have been stripped from the data. Additive anim sequences always have the additive identity
		// stripped, no need for the bind pose.
		constexpr bool bUseBindPose = true;

		FUEOutputWriter<bUseBindPose> PoseWriter(DecompContext.GetRefLocalPoses(), DecompContext.GetTrackToSkeletonMap(), TrackToAtomsMap, OutAtoms);
		ACLContext.decompress_tracks(PoseWriter);
	}
	else
	{
		// Additive anim sequences have the identity stripped out, we'll output it.
		// We also output the regular identity if bind pose stripping isn't enabled.
		constexpr bool bUseBindPose = false;

		FUEOutputWriter<bUseBindPose> PoseWriter(TrackToAtomsMap, OutAtoms);
		ACLContext.decompress_tracks(PoseWriter);
	}
}
