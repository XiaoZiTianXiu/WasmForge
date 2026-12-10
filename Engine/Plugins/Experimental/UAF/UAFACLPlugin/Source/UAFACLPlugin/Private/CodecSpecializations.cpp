// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodecSpecializations.h"

#include "Animation/AnimBoneDecompressionData.h"
#include "AnimBoneCompressionCodec_ACL.h"
#include "AnimBoneCompressionCodec_ACLCustom.h"
#include "AnimBoneCompressionCodec_ACLDatabase.h"
#include "AnimBoneCompressionCodec_ACLSafe.h"
#include "UAF/ValueRuntime/BoundValueMap.h"

namespace UE::UAF
{
	// ACL pose writer adapter
	template<bool bUseBindPose, class TransformType>
	struct FUAFOutputWriter final : public acl::track_writer
	{
		// Raw pointer for performance reasons, caller is responsible for ensuring data is valid

		// The bind pose
		const FTransform* RefPoses;

		// Maps track indices to bone indices
		const FTrackToSkeletonMap* TrackToBoneMapping;

		// The track to output transform index map
		const FAtomIndices* TrackToAtomsMap;

		// The output transforms we write
		TransformType* Atoms;

		FUAFOutputWriter(const FAtomIndices* TrackToAtomsMap_, TArrayView<TransformType>& Atoms_)
			: RefPoses(nullptr)
			, TrackToBoneMapping(nullptr)
			, TrackToAtomsMap(TrackToAtomsMap_)
			, Atoms(static_cast<TransformType*>(Atoms_.GetData()))
		{}

		FUAFOutputWriter(const TArrayView<const FTransform>& RefPoses_, const TArrayView<const FTrackToSkeletonMap>& TrackToSkeletonMap, const FAtomIndices* TrackToAtomsMap_, TArrayView<TransformType>& Atoms_)
			: RefPoses(RefPoses_.GetData())
			, TrackToBoneMapping(TrackToSkeletonMap.GetData())
			, TrackToAtomsMap(TrackToAtomsMap_)
			, Atoms(static_cast<TransformType*>(Atoms_.GetData()))
		{}

		//////////////////////////////////////////////////////////////////////////
		// Override the OutputWriter behavior
		// If we use the bind pose, each default sub-track will grab the bind pose value
		// Otherwise we output the constant default values
		FORCEINLINE_DEBUGGABLE bool skip_track_rotation(uint32_t BoneIndex) const { return TrackToAtomsMap[BoneIndex].Rotation == 0xFFFF; }
		FORCEINLINE_DEBUGGABLE bool skip_track_translation(uint32_t BoneIndex) const { return TrackToAtomsMap[BoneIndex].Translation == 0xFFFF; }
		FORCEINLINE_DEBUGGABLE bool skip_track_scale(uint32_t BoneIndex) const { return TrackToAtomsMap[BoneIndex].Scale == 0xFFFF; }

		static constexpr acl::default_sub_track_mode get_default_rotation_mode() { return bUseBindPose ? acl::default_sub_track_mode::variable : acl::default_sub_track_mode::constant; }
		static constexpr acl::default_sub_track_mode get_default_translation_mode() { return bUseBindPose ? acl::default_sub_track_mode::variable : acl::default_sub_track_mode::constant; }
		static constexpr acl::default_sub_track_mode get_default_scale_mode() { return bUseBindPose ? acl::default_sub_track_mode::variable : acl::default_sub_track_mode::legacy; }

		// TODO: There is a performance impact here because the ref pose might use doubles on PC
		FORCEINLINE_DEBUGGABLE rtm::quatf RTM_SIMD_CALL get_variable_default_rotation(uint32_t TrackIndex) const
		{
			return UEQuatToACL(RefPoses[TrackToBoneMapping[TrackIndex].BoneTreeIndex].GetRotation());
		}

		FORCEINLINE_DEBUGGABLE rtm::vector4f RTM_SIMD_CALL get_variable_default_translation(uint32_t TrackIndex) const
		{
			return UEVector3ToACL(RefPoses[TrackToBoneMapping[TrackIndex].BoneTreeIndex].GetTranslation());
		}

		FORCEINLINE_DEBUGGABLE rtm::vector4f RTM_SIMD_CALL get_variable_default_scale(uint32_t TrackIndex) const
		{
			return UEVector3ToACL(RefPoses[TrackToBoneMapping[TrackIndex].BoneTreeIndex].GetScale3D());
		}

		//////////////////////////////////////////////////////////////////////////
		// Called by the decoder to write out a quaternion rotation value for a specified bone index
		FORCEINLINE_DEBUGGABLE void RTM_SIMD_CALL write_rotation(uint32_t BoneIndex, rtm::quatf_arg0 Rotation)
		{
			const uint32 AtomIndex = TrackToAtomsMap[BoneIndex].Rotation;

			TransformType& BoneAtom = Atoms[AtomIndex];
			BoneAtom.SetRotationRegister(VectorRegisterCast<typename TransformType::RegisterType, VectorRegister4Float>(Rotation));
		}

		//////////////////////////////////////////////////////////////////////////
		// Called by the decoder to write out a translation value for a specified bone index
		FORCEINLINE_DEBUGGABLE void RTM_SIMD_CALL write_translation(uint32_t BoneIndex, rtm::vector4f_arg0 Translation)
		{
			const uint32 AtomIndex = TrackToAtomsMap[BoneIndex].Translation;

			TransformType& BoneAtom = Atoms[AtomIndex];
			BoneAtom.SetTranslationRegister(VectorRegisterCast<typename TransformType::RegisterType, VectorRegister4Float>(Translation));
		}

		//////////////////////////////////////////////////////////////////////////
		// Called by the decoder to write out a scale value for a specified bone index
		FORCEINLINE_DEBUGGABLE void RTM_SIMD_CALL write_scale(uint32_t BoneIndex, rtm::vector4f_arg0 Scale)
		{
			const uint32 AtomIndex = TrackToAtomsMap[BoneIndex].Scale;

			TransformType& BoneAtom = Atoms[AtomIndex];
			BoneAtom.SetScaleRegister(VectorRegisterCast<typename TransformType::RegisterType, VectorRegister4Float>(Scale));
		}
	};

	template<class CodecObjectType>
	static void ACLCodec_DecompressPose_UAF(const UAnimBoneCompressionCodec_ACLBase* Codec, FAnimSequenceDecompressionContext& DecompContext, const UE::Anim::FAnimPoseDecompressionData& DecompressionData)
	{
		if (DecompressionData.GetPoseBufferData() == nullptr)
		{
			// If we have no pose buffer data, we must have the old UAF format (FLODPose), fallback to the base implementation
			Codec->UAnimBoneCompressionCodec::DecompressPose(DecompContext, DecompressionData);
			return;
		}

		using DecompressionSettingsType = typename CodecObjectType::DecompressionSettingsType;

		const CodecObjectType* ThisCodec = static_cast<const CodecObjectType*>(Codec);
		const FACLCompressedAnimDataBase& AnimData = static_cast<const FACLCompressedAnimDataBase&>(DecompContext.CompressedAnimData);

		acl::decompression_context<DecompressionSettingsType> ACLContext;
		if (!ThisCodec->InitializeDecompressionContext(AnimData, ACLContext))
		{
			return;
		}

		const float Time = DecompContext.GetEvaluationTime();

		// Seek first, we'll start prefetching ahead right away
		ACLContext.seek(Time, get_rounding_policy(DecompContext.Interpolation));

		TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = (TBoundValueMap<FBoneTransformAnimationAttribute>*)DecompressionData.GetPoseBufferData();
		const EBoneTransformType TransformType = BoneTransforms->GetTransformType();

		const acl::compressed_tracks* CompressedClipData = ACLContext.get_compressed_tracks();
		check(CompressedClipData != nullptr && CompressedClipData->is_valid(false).empty());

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

			switch (TransformType)
			{
			case EBoneTransformType::VQSf:
			{
				TArrayView<FVQSTransformf> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQSTransformf>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQSTransformf> PoseWriter(DecompContext.GetRefLocalPoses(), DecompContext.GetTrackToSkeletonMap(), TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			case EBoneTransformType::VQSd:
			{
				TArrayView<FVQSTransformd> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQSTransformd>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQSTransformd> PoseWriter(DecompContext.GetRefLocalPoses(), DecompContext.GetTrackToSkeletonMap(), TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			case EBoneTransformType::VQVf:
			{
				TArrayView<FVQVTransformf> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQVTransformf>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQVTransformf> PoseWriter(DecompContext.GetRefLocalPoses(), DecompContext.GetTrackToSkeletonMap(), TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			case EBoneTransformType::VQVd:
			{
				TArrayView<FVQVTransformd> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQVTransformd>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQVTransformd> PoseWriter(DecompContext.GetRefLocalPoses(), DecompContext.GetTrackToSkeletonMap(), TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			default:
				checkNoEntry();
				break;
			}
		}
		else
		{
			// Additive anim sequences have the identity stripped out, we'll output it.
			// We also output the regular identity if bind pose stripping isn't enabled.
			constexpr bool bUseBindPose = false;

			switch (TransformType)
			{
			case EBoneTransformType::VQSf:
			{
				TArrayView<FVQSTransformf> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQSTransformf>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQSTransformf> PoseWriter(TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			case EBoneTransformType::VQSd:
			{
				TArrayView<FVQSTransformd> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQSTransformd>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQSTransformd> PoseWriter(TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			case EBoneTransformType::VQVf:
			{
				TArrayView<FVQVTransformf> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQVTransformf>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQVTransformf> PoseWriter(TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			case EBoneTransformType::VQVd:
			{
				TArrayView<FVQVTransformd> OutAtoms = MakeArrayView(BoneTransforms->GetData<FVQVTransformd>(), BoneTransforms->Num());
				FUAFOutputWriter<bUseBindPose, FVQVTransformd> PoseWriter(TrackToAtomsMap, OutAtoms);
				ACLContext.decompress_tracks(PoseWriter);
				break;
			}
			default:
				checkNoEntry();
				break;
			}
		}
	}

	void RegisterACLCodecSpecializations()
	{
		UAnimBoneCompressionCodec_ACL::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = &ACLCodec_DecompressPose_UAF<UAnimBoneCompressionCodec_ACL>;
		UAnimBoneCompressionCodec_ACLCustom::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = &ACLCodec_DecompressPose_UAF<UAnimBoneCompressionCodec_ACLCustom>;
		UAnimBoneCompressionCodec_ACLDatabase::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = &ACLCodec_DecompressPose_UAF<UAnimBoneCompressionCodec_ACLDatabase>;
		UAnimBoneCompressionCodec_ACLSafe::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = &ACLCodec_DecompressPose_UAF<UAnimBoneCompressionCodec_ACLSafe>;
	}

	void UnregisterACLCodecSpecializations()
	{
		UAnimBoneCompressionCodec_ACL::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = nullptr;
		UAnimBoneCompressionCodec_ACLCustom::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = nullptr;
		UAnimBoneCompressionCodec_ACLDatabase::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = nullptr;
		UAnimBoneCompressionCodec_ACLSafe::DecompressionFunMap[(uint8)EAnimationPoseFormatType::UAF] = nullptr;
	}
}
