// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef __cplusplus
#include "HLSLTypeAliases.h"

namespace UE::HLSL
{
#define ASTP_STATIC_ASSERT(Condition, Message) static_assert(Condition, Message)
#else
#define ASTP_STATIC_ASSERT(Condition, Message)
#endif

struct FBoneRetargetingData
{
	uint AnimBoneIndex : 16;
	uint RetargetMode : 14;
	uint bRequiresRefPoseRetarget : 1;
	uint bLockRootBone : 1;
};
ASTP_STATIC_ASSERT(sizeof(FBoneRetargetingData) == 4, "FBoneRetargetingData must be 4 bytes");

#define ASTP_MAX_ANIM_SEQUENCE_LAYERS 4
#define ASTP_LAYER_MODE_OVERRIDE 0
#define ASTP_LAYER_MODE_ADDITIVE 1
#define ASTP_MAX_KEY_INDEX 65535
#define ASTP_LAYER_MODE_BITS_PER_LAYER 2
#define ASTP_LAYER_MODE_MASK_PER_LAYER ((1 << ASTP_LAYER_MODE_BITS_PER_LAYER) - 1)
#define ASTP_INVALID_BONE_MASK_OFFSET 0x3FFFFFF
#define ASTP_MAX_BONES_PER_GROUP 1024
#define ASTP_MAX_BONES_PER_GROUP_MESHSPACE 256
#define ASTP_MAX_DYNAMIC_BOUNDS_COMPACT_BONES 256
#define ASTP_MAX_DYNAMIC_BOUNDS_INSTANCES_PER_GROUP 32
#define ASTP_MIRROR_PARTNER_WORD_COUNT(NumBones) (((NumBones) + 1u) / 2u)
#define ASTP_MIRROR_ROTATION_WORD_COUNT(NumBones) ((NumBones) * 2u)
#define ASTP_MIRROR_DATA_WORD_COUNT(NumBones) (ASTP_MIRROR_PARTNER_WORD_COUNT(NumBones) + ASTP_MIRROR_ROTATION_WORD_COUNT(NumBones))

struct FEvaluateLayerHeader
{
	uint BoneMapBufferOffsetAndMirrorAxis;
	uint DstTransformBufferOffset1;
	uint DstTransformBufferOffset2;
	uint SampleDataOffset;
	float BlendWeight;
	float LayerWeight;
	uint BoneMaskAndSampleCounts;
	uint InvGlobalRefPoseTransformBufferOffset;
};
ASTP_STATIC_ASSERT(sizeof(FEvaluateLayerHeader) == 32, "FEvaluateLayerHeader must be 32 bytes");

struct FSamplePoseData
{
	float Alpha;
	uint KeyIndex0;
	uint KeyIndex1;
	uint SequenceTransformBufferOffset;
	uint RetargetingTransformBufferOffset;
	uint RetargetingDataBufferOffset;
	uint NumAnimBones;
	float Weight;
};
ASTP_STATIC_ASSERT(sizeof(FSamplePoseData) == 32, "FSamplePoseData must be 32 bytes");

#define ASTP_SAMPLE_MIRRORED_BIT 0x80000000u
#define ASTP_SAMPLE_NUM_ANIM_BONES_MASK 0x7FFFFFFFu
#define ASTP_MIRROR_AXIS_MASK 0x3u
#define ASTP_BONE_MAP_BUFFER_OFFSET_MASK 0xFFFFFFFCu
#define ASTP_INV_GLOBAL_REF_POSE_TRANSFORM_OFFSET_MASK 0x7FFFFFFFu
#define ASTP_POSE_MIRRORED_BIT 0x80000000u

#ifdef __cplusplus
inline void SetSampleNumAnimBonesAndMirrored(FSamplePoseData& Sample, uint32 NumAnimBones, bool bMirrored)
{
	Sample.NumAnimBones = (NumAnimBones & ASTP_SAMPLE_NUM_ANIM_BONES_MASK) | (bMirrored ? ASTP_SAMPLE_MIRRORED_BIT : 0u);
}
#else
uint GetSampleNumAnimBones(FSamplePoseData Sample)
{
	return Sample.NumAnimBones & ASTP_SAMPLE_NUM_ANIM_BONES_MASK;
}

bool IsSampleMirrored(FSamplePoseData Sample)
{
	return (Sample.NumAnimBones & ASTP_SAMPLE_MIRRORED_BIT) != 0u;
}
#endif

struct FBoneHierarchyData
{
	uint ParentIndex : 16;
	uint TransformIndex : 16;
};
ASTP_STATIC_ASSERT(sizeof(FBoneHierarchyData) == 4, "FBoneHierarchyData must be 4 bytes");

struct FBoundsShapeRange
{
	uint FirstShape : 16;
	uint NumShapes : 16;
};
ASTP_STATIC_ASSERT(sizeof(FBoundsShapeRange) == 4, "FBoundsShapeRange must be 4 bytes");

#define ASTP_BOUNDS_SHAPE_SPHERE 0
#define ASTP_BOUNDS_SHAPE_BOX 1
#define ASTP_BOUNDS_SHAPE_SPHYL 2
#define ASTP_BOUNDS_SHAPE_TAPERED_CAPSULE 3
#define ASTP_BOUNDS_SHAPE_CONVEX 4

struct FBoundsShapeData
{
	float Rotation[4];
	float Center[3];
	uint BoneIndexAndType;
	float Scale[3];
	float Unused;
	float Params0[4];
	float Params1[4];
};
ASTP_STATIC_ASSERT(sizeof(FBoundsShapeData) == 80, "FBoundsShapeData must be 80 bytes");

struct FBoundsResult
{
	float Min[3];
	float Max[3];
	uint Padding[2];
};
ASTP_STATIC_ASSERT(sizeof(FBoundsResult) == 32, "FBoundsResult must be 32 bytes");

struct FBoundsTrackResult
{
	float Min[3];
	float Max[3];
	uint Valid;
	uint Padding;
};
ASTP_STATIC_ASSERT(sizeof(FBoundsTrackResult) == 32, "FBoundsTrackResult must be 32 bytes");

struct FBoundsSequenceData
{
	uint MinStore[3];
	uint MaxStore[3];
	uint Valid;
	uint Padding;
};
ASTP_STATIC_ASSERT(sizeof(FBoundsSequenceData) == 32, "FBoundsSequenceData must be 32 bytes");

#define ASTP_BOUNDS_MAX_SEQUENCE_REFERENCES 6
#define ASTP_BOUNDS_SEQUENCE_REFERENCES_INVALID 0xFFFFu

#define ASTP_INVALID_BOUNDS_SEQUENCE_OFFSET 0xFFFFFFFFu

struct FBoundsSequenceReference
{
	uint NumReferences;
	uint PackedSequenceIndices0;
	uint PackedSequenceIndices1;
	uint PackedSequenceIndices2;
};
ASTP_STATIC_ASSERT(sizeof(FBoundsSequenceReference) == 16, "FBoundsSequenceReference must be 16 bytes");

#ifdef __cplusplus
inline void SetBoundsSequenceReferenceIndex(FBoundsSequenceReference& Reference, uint32 Slot, uint32 SequenceIndex)
{
	const uint32 Packed = SequenceIndex & 0xFFFFu;
	uint32* Dest = Slot < 2 ? &Reference.PackedSequenceIndices0 : (Slot < 4 ? &Reference.PackedSequenceIndices1 : &Reference.PackedSequenceIndices2);
	const uint32 Shift = (Slot & 1u) * 16u;
	*Dest = (*Dest & ~(0xFFFFu << Shift)) | (Packed << Shift);
}

inline uint32 GetBoundsSequenceReferenceIndex(const FBoundsSequenceReference& Reference, uint32 Slot)
{
	const uint32 Packed = Slot < 2 ? Reference.PackedSequenceIndices0 : (Slot < 4 ? Reference.PackedSequenceIndices1 : Reference.PackedSequenceIndices2);
	return (Packed >> ((Slot & 1u) * 16u)) & 0xFFFFu;
}
#else
uint GetBoundsSequenceReferenceIndex(FBoundsSequenceReference Reference, uint Slot)
{
	const uint Packed = Slot < 2 ? Reference.PackedSequenceIndices0 : (Slot < 4 ? Reference.PackedSequenceIndices1 : Reference.PackedSequenceIndices2);
	return (Packed >> ((Slot & 1u) * 16u)) & 0xFFFFu;
}
#endif

struct FBoundsHeaderData
{
	uint ShapeRangeOffset;
	uint ShapeBufferOffset;
	uint TrackResultSlot;
	uint Padding;
};
ASTP_STATIC_ASSERT(sizeof(FBoundsHeaderData) == 16, "FBoundsHeaderData must be 16 bytes");

struct FBoundsRequest
{
	uint SequenceTransformBufferOffset;
	uint RetargetingTransformBufferOffset;
	uint RetargetingDataBufferOffset;
	uint DenseBoneBufferOffset;
	uint ShapeBufferOffset;
	uint NumAnimBonesAndNumDenseBones;
	uint NumShapesAndFirstFrame;
	uint SequenceBoundsOffset;
	uint BoneMapBufferOffsetAndMirrorAxis;
	uint NumCompactBones;
};
ASTP_STATIC_ASSERT(sizeof(FBoundsRequest) == 40, "FBoundsRequest must be 40 bytes");

#ifdef __cplusplus
inline uint32 PackBoneMapBufferOffsetAndMirrorAxis(uint32 BoneMapBufferOffset, uint32 MirrorAxis)
{
	check((BoneMapBufferOffset & ASTP_MIRROR_AXIS_MASK) == 0u);
	check((MirrorAxis & ~ASTP_MIRROR_AXIS_MASK) == 0u);
	return BoneMapBufferOffset | MirrorAxis;
}

inline void SetBoundsRequestBoneCounts(FBoundsRequest& Request, uint32 NumAnimBones, uint32 NumDenseBones)
{
	check(NumAnimBones <= 0xFFFFu && NumDenseBones <= 0xFFFFu);
	Request.NumAnimBonesAndNumDenseBones = NumAnimBones | (NumDenseBones << 16u);
}

inline void SetBoundsRequestShapeData(FBoundsRequest& Request, uint32 NumShapes, uint32 FirstFrame)
{
	check(NumShapes <= 0xFFFFu && FirstFrame <= 0xFFFFu);
	Request.NumShapesAndFirstFrame = NumShapes | (FirstFrame << 16u);
}

inline void SetBoundsShapeBoneIndexAndType(FBoundsShapeData& Shape, uint32 BoneIndex, uint32 ShapeType)
{
	Shape.BoneIndexAndType = (BoneIndex & 0xFFFFu) | ((ShapeType & 0xFFu) << 16);
}

inline uint32 GetBoundsShapeBoneIndex(const FBoundsShapeData& Shape)
{
	return Shape.BoneIndexAndType & 0xFFFFu;
}

inline uint32 GetBoundsShapeType(const FBoundsShapeData& Shape)
{
	return (Shape.BoneIndexAndType >> 16) & 0xFFu;
}
#else
uint GetBoundsShapeBoneIndex(FBoundsShapeData Shape)
{
	return Shape.BoneIndexAndType & 0xFFFFu;
}

uint GetBoundsShapeType(FBoundsShapeData Shape)
{
	return (Shape.BoneIndexAndType >> 16) & 0xFFu;
}
#endif

#ifdef __cplusplus
inline void SetBoneMapBufferOffsetAndMirrorAxis(FEvaluateLayerHeader& Header, uint32 BoneMapBufferOffset, uint32 MirrorAxis)
{
	Header.BoneMapBufferOffsetAndMirrorAxis = PackBoneMapBufferOffsetAndMirrorAxis(BoneMapBufferOffset, MirrorAxis);
}

inline void SetInvGlobalRefPoseTransformBufferOffsetAndPoseMirrored(FEvaluateLayerHeader& Header, uint32 Offset, bool bPoseMirrored)
{
	check((Offset & ~ASTP_INV_GLOBAL_REF_POSE_TRANSFORM_OFFSET_MASK) == 0u);
	Header.InvGlobalRefPoseTransformBufferOffset = Offset | (bPoseMirrored ? ASTP_POSE_MIRRORED_BIT : 0u);
}

inline void SetBoneMaskAndSampleCounts(FEvaluateLayerHeader& Header, uint32 BoneMask, uint32 NumSource, uint32 NumTarget)
{
	Header.BoneMaskAndSampleCounts = (BoneMask & 0x3FFFFFF) | (NumSource << 26) | (NumTarget << 29);
}
#else
uint GetInvGlobalRefPoseTransformBufferOffset(FEvaluateLayerHeader Header)
{
	return Header.InvGlobalRefPoseTransformBufferOffset & ASTP_INV_GLOBAL_REF_POSE_TRANSFORM_OFFSET_MASK;
}

bool IsPoseMirrored(FEvaluateLayerHeader Header)
{
	return (Header.InvGlobalRefPoseTransformBufferOffset & ASTP_POSE_MIRRORED_BIT) != 0u;
}

uint GetBoneMapBufferOffset(FEvaluateLayerHeader Header)
{
	return Header.BoneMapBufferOffsetAndMirrorAxis & ASTP_BONE_MAP_BUFFER_OFFSET_MASK;
}

uint GetMirrorAxis(FEvaluateLayerHeader Header)
{
	return Header.BoneMapBufferOffsetAndMirrorAxis & ASTP_MIRROR_AXIS_MASK;
}

uint GetBoundsRequestBoneMapBufferOffset(FBoundsRequest Request)
{
	return Request.BoneMapBufferOffsetAndMirrorAxis & ASTP_BONE_MAP_BUFFER_OFFSET_MASK;
}

uint GetBoundsRequestMirrorAxis(FBoundsRequest Request)
{
	return Request.BoneMapBufferOffsetAndMirrorAxis & ASTP_MIRROR_AXIS_MASK;
}

uint GetBoundsRequestNumAnimBones(FBoundsRequest Request)
{
	return Request.NumAnimBonesAndNumDenseBones & 0xFFFFu;
}

uint GetBoundsRequestNumDenseBones(FBoundsRequest Request)
{
	return Request.NumAnimBonesAndNumDenseBones >> 16u;
}

uint GetBoundsRequestNumShapes(FBoundsRequest Request)
{
	return Request.NumShapesAndFirstFrame & 0xFFFFu;
}

uint GetBoundsRequestFirstFrame(FBoundsRequest Request)
{
	return Request.NumShapesAndFirstFrame >> 16u;
}

bool IsBoundsRequestMirrored(FBoundsRequest Request)
{
	return GetBoundsRequestMirrorAxis(Request) != 0u;
}

uint GetBoneMaskOffset(FEvaluateLayerHeader Header)
{
	return Header.BoneMaskAndSampleCounts & 0x3FFFFFF;
}

uint GetNumSourceSamples(FEvaluateLayerHeader Header)
{
	return (Header.BoneMaskAndSampleCounts >> 26) & 0x7;
}

uint GetNumTargetSamples(FEvaluateLayerHeader Header)
{
	return (Header.BoneMaskAndSampleCounts >> 29) & 0x7;
}

bool HasBoneMask(FEvaluateLayerHeader Header)
{
	return GetBoneMaskOffset(Header) != ASTP_INVALID_BONE_MASK_OFFSET;
}
#endif

#ifdef __cplusplus
#undef ASTP_STATIC_ASSERT
} // namespace UE::HLSL
#else
#undef ASTP_STATIC_ASSERT
#endif
