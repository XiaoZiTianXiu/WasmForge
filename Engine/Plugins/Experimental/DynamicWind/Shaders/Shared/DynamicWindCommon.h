// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#define DYNAMIC_WIND_INVALID_BONE_INDEX 65535

#define DYNAMIC_WIND_DIRECTIONALITY_SLICES 8

// One occupancy uint covers a BLOCK_X * BLOCK_Y * BLOCK_Z region of cells, one bit per cell, so the block
// dimensions must multiply to 32.
#define DYNAMIC_WIND_OCCUPANCY_BLOCK_X 4
#define DYNAMIC_WIND_OCCUPANCY_BLOCK_Y 4
#define DYNAMIC_WIND_OCCUPANCY_BLOCK_Z 2
#define DYNAMIC_WIND_OCCUPANCY_MAX_LEVELS 10
#define DYNAMIC_WIND_MAX_EXTERNAL_VOLUMES 4
#define DYNAMIC_WIND_MAX_EXTERNAL_LEVEL_INFO (DYNAMIC_WIND_MAX_EXTERNAL_VOLUMES * DYNAMIC_WIND_OCCUPANCY_MAX_LEVELS)

// Branch flutter is allowed to overshoot the authored bend ceiling by this factor; trunks clamp at 1.0.
#define DYNAMIC_WIND_FLUTTER_MAX_BEND_MULTIPLIER 1.2f

// Bitmask of all valid cardinal directions (low DYNAMIC_WIND_DIRECTIONALITY_SLICES bits set).
#define DYNAMIC_WIND_DIRECTIONALITY_MASK ((1u << DYNAMIC_WIND_DIRECTIONALITY_SLICES) - 1u)

// Per-group stride into the shared dispatch-indirect-args buffer used by both the Integrate
// and ConcatenateScatter passes. Each group holds *two* indirect dispatch arg tuples (X,Y,Z):
//   [0..2] = integrate.X/Y/Z
//   [3]    = padding (reserved for 128-byte alignment)
//   [4..6] = scatter.X/Y/Z
//   [7]    = padding (reserved for 128-byte alignment)
#define DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS         8u
#define DYNAMIC_WIND_INDIRECT_ARGS_SCATTER_OFFSET_UINTS 4u

// Number of global vortex-shedding phase bands. Each band is a fixed-frequency, phase-continuous
// accumulator; a bone crossfades the two bands bracketing its (velocity-ramped) shedding frequency,
// giving glitch-free phase under frequency ramps without per-bone phase state. Log-spaced over
// [ShedBandFmin, ShedBandFmax] (from FDynamicWindParameters Min/MaxFlutterFrequency).
#define DYNAMIC_WIND_NUM_SHED_BANDS 64

// Per-slot caps for force/capsule ranges packed into FDynamicWindTrackSlot::PackedRanges:
// 12-bit offset (max 4095) and 4-bit count (max 15) for each kind.
#define DYNAMIC_WIND_MAX_RANGE_OFFSET 0xFFFu
#define DYNAMIC_WIND_MAX_RANGE_COUNT  0xFu

#define DYNAMIC_WIND_FORCE_BASIS_RADIAL      0u
#define DYNAMIC_WIND_FORCE_BASIS_DIRECTIONAL 1u
#define DYNAMIC_WIND_FORCE_BASIS_SWIRL       2u
#define DYNAMIC_WIND_FORCE_BASIS_CONE        3u
#define DYNAMIC_WIND_FORCE_BASIS_MASK        0x3u
#define DYNAMIC_WIND_FORCE_HISTORY_OFFSET_SHIFT 2u
#define DYNAMIC_WIND_FORCE_HISTORY_OFFSET_MASK  0x003FFFFCu
#define DYNAMIC_WIND_FORCE_HISTORY_COUNT_SHIFT               24u
#define DYNAMIC_WIND_FORCE_HISTORY_COUNT_MASK                0xFF000000u

#define DYNAMIC_WIND_TEMPORAL_EVENT_FRIEDLANDER 0u
#define DYNAMIC_WIND_TEMPORAL_EVENT_PULSE       1u
#define DYNAMIC_WIND_TEMPORAL_EVENT_BURST       2u

// Upper bound on per-asset MaxActiveInstances. HashCapacity = RoundUpToPowerOfTwo(N * 2)
// is packed into the high 16 bits of FDynamicWindAssetInfo::PackedMaxActiveAndHashCap;
// 16384 is the largest N whose HashCapacity (32768) still fits in 16 bits.
#define DYNAMIC_WIND_MAX_ACTIVE_INSTANCES_LIMIT 16384

#define DYNAMIC_WIND_TRANSFORM_PROVIDER_GUID 0x0F3A1C4E, 0xB2A14C9F, 0x91D5F207, 0x4E6AB8D3

// Sentinel for FDynamicWindLeafPathNode::UnifiedBoneIndex (and FDynamicWindLeafPathHeader::RootUnifiedBoneIndex):
// the bone exists in the path for math purposes but has no unified slot, so its transform is not written.
#define DYNAMIC_WIND_INVALID_UNIFIED_BONE_INDEX 0x7FFFu

// Reserved value for the 7-bit simulation-group field; valid groups are 0..0x7E.
#define DYNAMIC_WIND_INVALID_SIMULATION_GROUP_INDEX 0x7Fu

#ifdef __cplusplus
#include "HLSLTypeAliases.h"
#include "Math/Float16.h"
namespace UE::HLSL
{
#endif //__cplusplus

struct FDynamicWindSkeletonData
{
	uint BoneDataOffset;
	float SkeletonHeight;
	float GustAttenuation;
	uint PackedSimGroupAndGroundCover;
	uint LeafBonePathBufferOffset;
	uint NumLeafBones;
	uint NumBones;
	uint CardinalStateBase;
};

struct FDynamicWindBoneData
{
	float3 BindPosePosition;
	uint   PackedParentAndFlags;
	uint2  PackedBindPoseRotation;
	uint2  PackedCenterOfPressureOffset;
	uint   PackedAuthored1;
	uint   PackedAuthored2;
	uint   PackedAuthored3;
	float  InverseEquilibriumRigidity;
	float  Damping;
	float  InvInertia;
	float  DragArea;
	float  NaturalFreqHz;
};

struct FDynamicWindBoneDirectionalData
{
	uint4  PackedDirectionalAero0;
	uint4  PackedDirectionalAero1;
	uint4  PackedOcclusionSH0;
	uint4  PackedOcclusionSH1;
};

#ifdef __cplusplus
static_assert(sizeof(FDynamicWindBoneData) == 64, "Base bone data is 64B; the directional split owns the rest.");
static_assert(sizeof(FDynamicWindBoneDirectionalData) == 64, "Directional bone data is one 64B record per bone.");
#endif

struct FDynamicWindDebugBoneData
{
	float CrossSectionRadius;
	float Mass;
	float DragArea;
	uint2 PackedCenterOfMassOffset;
	float MassRadius;
	float _Pad0;
	float _Pad1;
};

struct FDynamicWindForce
{
	float3 Origin;
	float  Strength;
	float  Radius;
	uint   TemporalEventOffset;
	uint   TemporalEventCount;
	float  Reserved0;
	float3 LobeDirection;
	float  LobeAmount;
	float  HalfHeight;
	uint   PackedFlags;
	uint   PackedFalloffAndLobe;
	uint   PackedTurbulence;
};

struct FDynamicWindForceHistorySample
{
	float3 Origin;
	float  Strength;
	float3 LobeDirection;
	float  Radius;
	float  HalfHeight;
	uint   PackedFalloffAndLobe;
	float  SampleTime;
	float  PropagationSpeed;
	uint   PackedCompression;
	float3 SourceVelocity;
};

struct FDynamicWindForceTemporalEventData
{
	float3 Origin;
	float  StartTime;
	float  Strength;
	float  PropagationSpeed;
	float  Duration;
	float  SuctionStrength;
	float  AttackTime;
	float  HoldTime;
	float  DecayTime;
	uint   Type;
};

#ifdef __cplusplus
static_assert(sizeof(FDynamicWindForce) == 64, "Force records remain one 64-byte cache line.");
static_assert(sizeof(FDynamicWindForceHistorySample) == 64, "Force history records must match the structured-buffer stride.");
static_assert(sizeof(FDynamicWindForceTemporalEventData) == 48, "Temporal event data must match the structured-buffer stride.");
#endif

struct FDynamicWindPushCapsule
{
	float3 A;
	float  Radius;
	float3 B;
	float  Strength;
	float  PenetrationFalloff;
	float  _Pad0;
	float  _Pad1;
	float  _Pad2;
};

#ifndef DYNAMIC_WIND_BEND_STATE_FP32
#define DYNAMIC_WIND_BEND_STATE_FP32 0   // 1 = full float3 bend state (debug/precision); 0 = packed fp16
#endif

#if DYNAMIC_WIND_BEND_STATE_FP32
	#define DYNAMIC_WIND_BEND_VEC3        float3
	#define DYNAMIC_WIND_PACK_BEND3(V)    (V)
	#define DYNAMIC_WIND_UNPACK_BEND3(P)  (P)
#else
	#define DYNAMIC_WIND_BEND_VEC3        uint2
	#define DYNAMIC_WIND_PACK_BEND3(V)    PackHalf3(V)
	#define DYNAMIC_WIND_UNPACK_BEND3(P)  UnpackHalf3(P)
#endif

struct FDynamicWindBendState
{
	DYNAMIC_WIND_BEND_VEC3 PackedBendDir;
	DYNAMIC_WIND_BEND_VEC3 PackedBendVel;
	DYNAMIC_WIND_BEND_VEC3 PackedBendDirH;
	DYNAMIC_WIND_BEND_VEC3 PackedBendVelH;
};

struct FDynamicWindWorldState
{
	uint2  PackedPrevGlobalRot;
	float3 BoneVelocity;
	float3 PrevGlobalDelta;
};

struct FDynamicWindIntegrateOutput
{
	float4 LocalRotation;
	float3 PrevGlobalDelta;
	uint   _Pad;
};

struct FDynamicWindLeafTrackHeader
{
	uint SkeletonDataIndex;
	uint CurrentTransformOffset;
	uint PreviousTransformOffset;
	uint DirectionalityIndex;
	uint BoneStateBaseIndex;
	uint LocalRotationBaseIndex;
	uint TotalTransformCount;
	uint PackedFlags;
};

struct FDynamicWindLeafPathNode
{
	uint SkeletonBoneIndex : 15;
	uint UnifiedBoneIndex  : 15;
	uint bIsLeaf           : 1;
	uint bIsOwned          : 1;
};

struct FDynamicWindLeafPathHeader
{
	uint PathDepth            : 16;
	uint RootUnifiedBoneIndex : 15;
	uint bIsRootOwned         : 1;
};

struct FDynamicWindIntegrateTrackHeader
{
	uint SkeletonDataIndex;
	uint BoneStateBaseIndex;
	uint LocalRotationBaseIndex;
	uint DirectionalityIndex;
	uint PackedForceRange;
	uint PackedPushCapsuleRange;
	uint PackedFlags;
	uint PackedFadeAlpha;
	float4 InstanceToWorld0;
	float4 InstanceToWorld1;
	float4 InstanceToWorld2;
};

#define DYNAMIC_WIND_HASH_EMPTY                  0u
#define DYNAMIC_WIND_INVALID_SLOT                0xFFFFFFFFu

#define DYNAMIC_WIND_SLOT_FLAG_ALIVE             (1u << 0)
#define DYNAMIC_WIND_SLOT_FLAG_NEEDS_SEED        (1u << 1)
#define DYNAMIC_WIND_SLOT_FLAG_FADING            (1u << 5)
#define DYNAMIC_WIND_SLOT_DIRECTIONALITY_SHIFT   2u
#define DYNAMIC_WIND_SLOT_DIRECTIONALITY_MASK    (0x7u << DYNAMIC_WIND_SLOT_DIRECTIONALITY_SHIFT)

#define DYNAMIC_WIND_PACKED_FLAG_FIRST_FRAME       (1u << 0)
#define DYNAMIC_WIND_PACKED_FLAG_WRITE_PREVIOUS    (1u << 1)
#define DYNAMIC_WIND_PACKED_FLAG_IS_NANITE         (1u << 2)
#define DYNAMIC_WIND_COUNTER_VISIBLE_COUNT       0
#define DYNAMIC_WIND_COUNTER_PER_SLOT_FORCES     1
#define DYNAMIC_WIND_COUNTER_PER_SLOT_CAPSULES   2
#define DYNAMIC_WIND_COUNTER_ALIVE_SLOTS         3
#define DYNAMIC_WIND_COUNTER_CARDINALS_EMITTED   4
#define DYNAMIC_WIND_NUM_DISPATCH_COUNTERS       5
#define DYNAMIC_WIND_PER_ASSET_DEMAND_UNMET      0u
#define DYNAMIC_WIND_PER_ASSET_DEMAND_STRIDE     2u
#define DYNAMIC_WIND_PER_ASSET_DEMAND_HIGHWATER  1u

// Debug pipeline diagnostics (DYNAMIC_WIND_DEBUG_PIPELINE permutation only). The debug counter buffer holds
// the global stage counters first, then DYNAMIC_WIND_DEBUG_ASSET_STRIDE entries per asset.
#define DYNAMIC_WIND_DEBUG_CHUNKS_SURVIVED       0
#define DYNAMIC_WIND_DEBUG_CANDIDATES            1
#define DYNAMIC_WIND_DEBUG_LOOKUP_MISSES         2
#define DYNAMIC_WIND_DEBUG_DEFORMING_REJECTED    3
#define DYNAMIC_WIND_DEBUG_VISIBLE               4
#define DYNAMIC_WIND_DEBUG_VISIBLE_OVERFLOW      5
#define DYNAMIC_WIND_DEBUG_PROMOTABLE            6
#define DYNAMIC_WIND_DEBUG_HASH_HITS             7
#define DYNAMIC_WIND_DEBUG_ALLOC_OK              8
#define DYNAMIC_WIND_DEBUG_ALLOC_FAILED          9
#define DYNAMIC_WIND_DEBUG_HASH_INSERT_FAILED    10
#define DYNAMIC_WIND_DEBUG_HASH_RACE_LOST        11
#define DYNAMIC_WIND_DEBUG_TRIM_EVICTED          12
#define DYNAMIC_WIND_DEBUG_SWEEP_DEMOTED         13
#define DYNAMIC_WIND_DEBUG_NUM_COUNTERS          14

#define DYNAMIC_WIND_DEBUG_ASSET_OCCUPIED_BITS   0
#define DYNAMIC_WIND_DEBUG_ASSET_LEAKED_BITS     1
#define DYNAMIC_WIND_DEBUG_ASSET_STRIDE          2

// Per-instance outcome written for the instance-state overlay.
#define DYNAMIC_WIND_DEBUG_STATE_EMPTY               0u
#define DYNAMIC_WIND_DEBUG_STATE_DEFORMING_REJECTED  1u
#define DYNAMIC_WIND_DEBUG_STATE_PAIRING_ONLY        2u
#define DYNAMIC_WIND_DEBUG_STATE_ALLOC_FAILED        3u
#define DYNAMIC_WIND_DEBUG_STATE_HASH_FAILED         4u
#define DYNAMIC_WIND_DEBUG_STATE_TRACKED             5u
#define DYNAMIC_WIND_DEBUG_STATE_TRIM_EVICTED        6u

// Gizmo drawn by the debug view's FocusBoneVS.
#define DYNAMIC_WIND_FOCUS_MODE_SWAY         0u
#define DYNAMIC_WIND_FOCUS_MODE_FLUTTER      1u
#define DYNAMIC_WIND_FOCUS_MODE_JOINT_RING   2u
#define DYNAMIC_WIND_FOCUS_MODE_AREA_RING    3u
#define DYNAMIC_WIND_FOCUS_MODE_MASS_RING    4u
#define DYNAMIC_WIND_FOCUS_MODE_FREQ_HEAT    5u
#define DYNAMIC_WIND_FOCUS_MODE_SETTLE_HEAT  6u

struct FDynamicWindTrackSlot
{
	uint  InstanceKey;
	uint  AssetId;
	uint  BoneStateOffset;
	uint  PackedFrameCounters;
	float SecondsSinceLastSeen;
	uint  Flags;
	uint  SkinningDataOffset;
	uint  PackedRanges;
	float4 InstanceToWorld0;
	float4 InstanceToWorld1;
	float4 InstanceToWorld2;
};

struct FDynamicWindHashEntry
{
	uint Key;
	uint Slot;
};

struct FDynamicWindAssetInfo
{
	uint SlotPoolBaseOffset;
	uint SlotBitmapBaseOffset;
	uint HashBaseOffset;
	uint CardinalStateBase;
	uint PackedBonesAndLeaf;
	uint PackedMaxActiveAndHashCap;
	uint BoneBlockMapBase;
	uint NumCommittedSlots;
};

struct FDynamicWindVisibleInstance
{
	uint InstanceId;
	uint bCanPromote;
};

struct FDynamicWindCullVolume
{
	float4 PairingStart;
	float4 PairingEnd;
	float4 PromotionStart;
	float4 PromotionEnd;
};

struct FDynamicWindHeaderEmitDesc
{
	uint SkeletonDataIndex;
	uint CardinalCurrentOffset;
	uint CardinalPreviousOffset;
	uint SlotStrideBytes;
	uint NumBones;
	uint TotalTransformCount;
	uint CardinalHeaderBaseIndex;
	uint PerSlotHeaderBaseIndex;
	uint CardinalStateBase;
	uint CardinalLocalRotationBase;
	uint PerSlotLocalRotationBase;
	uint AssetEntryIndex;
	uint PackedFlags;
	uint BatchIndex;
	uint _Pad1;
	uint _Pad2;
};

#ifdef __cplusplus
inline uint32 GetBonesPerSlot       (const FDynamicWindAssetInfo& I) { return I.PackedBonesAndLeaf & 0xFFFFu; }
inline uint32 GetNumLeafBones       (const FDynamicWindAssetInfo& I) { return I.PackedBonesAndLeaf >> 16; }
inline uint32 GetMaxActiveInstances (const FDynamicWindAssetInfo& I) { return I.PackedMaxActiveAndHashCap & 0xFFFFu; }
inline uint32 GetHashCapacity       (const FDynamicWindAssetInfo& I) { return I.PackedMaxActiveAndHashCap >> 16; }

inline void SetBonesPerSlotAndLeaf      (FDynamicWindAssetInfo& I, uint32 BonesPerSlot, uint32 NumLeafBones)
{
	I.PackedBonesAndLeaf = (BonesPerSlot & 0xFFFFu) | ((NumLeafBones & 0xFFFFu) << 16);
}
inline void SetMaxActiveAndHashCap      (FDynamicWindAssetInfo& I, uint32 MaxActive, uint32 HashCapacity)
{
	I.PackedMaxActiveAndHashCap = (MaxActive & 0xFFFFu) | ((HashCapacity & 0xFFFFu) << 16);
}
#else
uint GetBonesPerSlot       (FDynamicWindAssetInfo I) { return I.PackedBonesAndLeaf & 0xFFFFu; }
uint GetNumLeafBones       (FDynamicWindAssetInfo I) { return I.PackedBonesAndLeaf >> 16; }
uint GetMaxActiveInstances (FDynamicWindAssetInfo I) { return I.PackedMaxActiveAndHashCap & 0xFFFFu; }
uint GetHashCapacity       (FDynamicWindAssetInfo I) { return I.PackedMaxActiveAndHashCap >> 16; }
#endif

#ifdef __cplusplus
} // namespace UE::HLSL

using FDynamicWindSkeletonData         = UE::HLSL::FDynamicWindSkeletonData;
using FDynamicWindBoneData             = UE::HLSL::FDynamicWindBoneData;
using FDynamicWindBoneDirectionalData  = UE::HLSL::FDynamicWindBoneDirectionalData;
using FDynamicWindDebugBoneData        = UE::HLSL::FDynamicWindDebugBoneData;
using FDynamicWindLeafTrackHeader      = UE::HLSL::FDynamicWindLeafTrackHeader;
using FDynamicWindLeafPathNode         = UE::HLSL::FDynamicWindLeafPathNode;
using FDynamicWindForce                = UE::HLSL::FDynamicWindForce;
using FDynamicWindForceHistorySample   = UE::HLSL::FDynamicWindForceHistorySample;
using FDynamicWindForceTemporalEventData  = UE::HLSL::FDynamicWindForceTemporalEventData;
using FDynamicWindPushCapsule          = UE::HLSL::FDynamicWindPushCapsule;
using FDynamicWindBendState            = UE::HLSL::FDynamicWindBendState;
using FDynamicWindWorldState           = UE::HLSL::FDynamicWindWorldState;
using FDynamicWindIntegrateOutput      = UE::HLSL::FDynamicWindIntegrateOutput;
using FDynamicWindLeafPathHeader       = UE::HLSL::FDynamicWindLeafPathHeader;
using FDynamicWindIntegrateTrackHeader = UE::HLSL::FDynamicWindIntegrateTrackHeader;
using FDynamicWindTrackSlot            = UE::HLSL::FDynamicWindTrackSlot;
using FDynamicWindHashEntry            = UE::HLSL::FDynamicWindHashEntry;
using FDynamicWindAssetInfo            = UE::HLSL::FDynamicWindAssetInfo;
using FDynamicWindVisibleInstance      = UE::HLSL::FDynamicWindVisibleInstance;
using FDynamicWindCullVolume           = UE::HLSL::FDynamicWindCullVolume;
using FDynamicWindHeaderEmitDesc       = UE::HLSL::FDynamicWindHeaderEmitDesc;

static_assert(sizeof(FDynamicWindCullVolume) == 64, "Cull volume record must remain one 64-byte cache line.");

// C++ setters for packed fields

inline void SetMaxSimulationGroupIndex(FDynamicWindSkeletonData& S, uint32 V) { S.PackedSimGroupAndGroundCover = (S.PackedSimGroupAndGroundCover & 0x80000000u) | (V & 0x7FFFFFFFu); }
inline void SetIsGroundCover(FDynamicWindSkeletonData& S, uint32 V) { S.PackedSimGroupAndGroundCover = (S.PackedSimGroupAndGroundCover & 0x7FFFFFFFu) | (V << 31); }


inline void SetTotalTransformCount(FDynamicWindLeafTrackHeader& H, uint32 V)    { H.TotalTransformCount = V; }
inline void SetLeafIsCardinal(FDynamicWindLeafTrackHeader& H, uint32 V)         { H.PackedFlags = (H.PackedFlags & ~1u)        | (V & 1u); }
inline void SetLeafIsNewlyActivated(FDynamicWindLeafTrackHeader& H, uint32 V)   { H.PackedFlags = (H.PackedFlags & ~(1u << 1)) | ((V & 1u) << 1); }
inline void SetLeafWritePrevious(FDynamicWindLeafTrackHeader& H, uint32 V)      { H.PackedFlags = (H.PackedFlags & ~(1u << 2)) | ((V & 1u) << 2); }

inline void SetIntegrateForceOffset(FDynamicWindIntegrateTrackHeader& H, uint32 V)       { H.PackedForceRange       = (H.PackedForceRange       & 0xFFFF0000u) | (V & 0xFFFFu); }
inline void SetIntegrateForceCount(FDynamicWindIntegrateTrackHeader& H, uint32 V)        { H.PackedForceRange       = (H.PackedForceRange       & 0x0000FFFFu) | ((V & 0xFFFFu) << 16); }
inline void SetIntegratePushCapsuleOffset(FDynamicWindIntegrateTrackHeader& H, uint32 V) { H.PackedPushCapsuleRange = (H.PackedPushCapsuleRange & 0xFFFF0000u) | (V & 0xFFFFu); }
inline void SetIntegratePushCapsuleCount(FDynamicWindIntegrateTrackHeader& H, uint32 V)  { H.PackedPushCapsuleRange = (H.PackedPushCapsuleRange & 0x0000FFFFu) | ((V & 0xFFFFu) << 16); }
inline void SetIntegrateIsCardinal(FDynamicWindIntegrateTrackHeader& H, uint32 V)        { H.PackedFlags            = (H.PackedFlags            & ~1u)        | (V & 1u); }
inline void SetIntegrateIsNewlyActivated(FDynamicWindIntegrateTrackHeader& H, uint32 V)  { H.PackedFlags            = (H.PackedFlags            & ~2u)        | ((V & 1u) << 1); }
inline void SetIntegrateFadeAlpha(FDynamicWindIntegrateTrackHeader& H, float V) { H.PackedFadeAlpha = FMath::AsUInt(V); }

// Packed layout: ParentIndex (16) | bIsTrunkBone (1) | SimulationGroupIndex (7). Bits 24-31 unused.
inline void SetBoneParentIndex(FDynamicWindBoneData& B, uint32 V) { B.PackedParentAndFlags = (B.PackedParentAndFlags & ~0xFFFFu) | (V & 0xFFFFu); }
inline void SetBoneIsTrunkBone(FDynamicWindBoneData& B, uint32 V) { B.PackedParentAndFlags = (B.PackedParentAndFlags & ~(1u << 16)) | ((V & 1u) << 16); }
inline void SetBoneSimulationGroupIndex(FDynamicWindBoneData& B, uint32 V) { B.PackedParentAndFlags = (B.PackedParentAndFlags & ~(0x7Fu << 17)) | ((V & 0x7Fu) << 17); }
inline void SetForceBasis(FDynamicWindForce& F, uint32 V) { F.PackedFlags = (F.PackedFlags & ~DYNAMIC_WIND_FORCE_BASIS_MASK) | (V & DYNAMIC_WIND_FORCE_BASIS_MASK); }

inline void SetForceHistoryRange(FDynamicWindForce& F, uint32 Offset, uint32 Count)
{
	check(Offset <= (DYNAMIC_WIND_FORCE_HISTORY_OFFSET_MASK >> DYNAMIC_WIND_FORCE_HISTORY_OFFSET_SHIFT));
	check(Count <= 0xFFu);
	F.PackedFlags = (F.PackedFlags & ~(DYNAMIC_WIND_FORCE_HISTORY_OFFSET_MASK | DYNAMIC_WIND_FORCE_HISTORY_COUNT_MASK))
		| (Offset << DYNAMIC_WIND_FORCE_HISTORY_OFFSET_SHIFT)
		| (Count << DYNAMIC_WIND_FORCE_HISTORY_COUNT_SHIFT);
}

inline void SetForceFalloffAndLobe(FDynamicWindForce& F, float FalloffPower, float SuctionStrength) { F.PackedFalloffAndLobe = FFloat16(FalloffPower).Encoded | (uint32(FFloat16(SuctionStrength).Encoded) << 16); }
inline void SetForceHistoryFalloffAndLobe(FDynamicWindForceHistorySample& F, float FalloffPower, float LobeAmount) { F.PackedFalloffAndLobe = FFloat16(FalloffPower).Encoded | (uint32(FFloat16(LobeAmount).Encoded) << 16); }

inline float DecodeDynamicWindHalf(uint16 Bits)
{
	// FFloat16(float) converts a numeric value; encoded bits must be assigned explicitly.
	FFloat16 Value;
	Value.Encoded = Bits;
	return Value.GetFloat();
}

inline uint32 GetForceBasis(const FDynamicWindForce& F) { return F.PackedFlags & DYNAMIC_WIND_FORCE_BASIS_MASK; }
inline uint32 GetForceHistoryOffset(const FDynamicWindForce& F) { return (F.PackedFlags & DYNAMIC_WIND_FORCE_HISTORY_OFFSET_MASK) >> DYNAMIC_WIND_FORCE_HISTORY_OFFSET_SHIFT; }
inline uint32 GetForceHistoryCount(const FDynamicWindForce& F) { return (F.PackedFlags & DYNAMIC_WIND_FORCE_HISTORY_COUNT_MASK) >> DYNAMIC_WIND_FORCE_HISTORY_COUNT_SHIFT; }
inline float GetForceFalloffPower(const FDynamicWindForce& F) { return DecodeDynamicWindHalf(uint16(F.PackedFalloffAndLobe)); }
inline float GetForceSuctionStrength(const FDynamicWindForce& F) { return DecodeDynamicWindHalf(uint16(F.PackedFalloffAndLobe >> 16)); }
inline float GetForceTurbulenceScale(const FDynamicWindForce& F) { return DecodeDynamicWindHalf(uint16(F.PackedTurbulence)); }
inline float GetForceTurbulenceRate(const FDynamicWindForce& F) { return DecodeDynamicWindHalf(uint16(F.PackedTurbulence >> 16)); }
inline float GetForceHistoryFalloffPower(const FDynamicWindForceHistorySample& F) { return DecodeDynamicWindHalf(uint16(F.PackedFalloffAndLobe)); }
inline float GetForceHistoryLobeAmount(const FDynamicWindForceHistorySample& F) { return DecodeDynamicWindHalf(uint16(F.PackedFalloffAndLobe >> 16)); }
inline float GetForceHistoryCompressionStrength(const FDynamicWindForceHistorySample& F) { return DecodeDynamicWindHalf(uint16(F.PackedCompression)); }

inline void SetForceHistoryCompression(FDynamicWindForceHistorySample& F, float Strength)
{
	F.PackedCompression = FFloat16(Strength).Encoded;
}

inline void SetForceTurbulence(FDynamicWindForce& F, float TurbulenceScale, float TurbulenceRate) { F.PackedTurbulence = FFloat16(TurbulenceScale).Encoded | (uint32(FFloat16(TurbulenceRate).Encoded) << 16); }


inline void SetBoneUseHardBendClamp    (FDynamicWindBoneData& B, uint32 V) { B.PackedParentAndFlags = (B.PackedParentAndFlags & ~(1u    << 24)) | ((V & 1u)    << 24); }

inline void SetBoneSimulationGroupIndex(FDynamicWindBoneData& B, int32 SignedIndex)
{
	constexpr uint32 UnsetSentinel = DYNAMIC_WIND_INVALID_SIMULATION_GROUP_INDEX;
	constexpr int32  MaxValue      = DYNAMIC_WIND_INVALID_SIMULATION_GROUP_INDEX - 1u;
	const uint32 Packed = (SignedIndex == INDEX_NONE) ? UnsetSentinel : uint32(FMath::Clamp(SignedIndex, 0, MaxValue));
	SetBoneSimulationGroupIndex(B, Packed);
}

inline uint32 PackHalf2_CPU(float Low, float High)
{
	return FFloat16(Low).Encoded | (uint32(FFloat16(High).Encoded) << 16);
}

inline void SetBoneInfluence(FDynamicWindBoneData& B, float Influence) { B.PackedAuthored1 = (B.PackedAuthored1 & 0xFFFF0000u) | FFloat16(Influence).Encoded; }
inline void SetBoneDragCoeff(FDynamicWindBoneData& B, float DragCoeff) { B.PackedAuthored1 = (B.PackedAuthored1 & 0x0000FFFFu) | (uint32(FFloat16(DragCoeff).Encoded) << 16); }
inline void SetBoneMaxBendAngle(FDynamicWindBoneData& B, float MaxBendAngle) { B.PackedAuthored2 = (B.PackedAuthored2 & 0xFFFF0000u) | FFloat16(MaxBendAngle).Encoded; }
inline void SetBoneSheddingCoefficient(FDynamicWindBoneData& B, float Shedding) { B.PackedAuthored2 = (B.PackedAuthored2 & 0x0000FFFFu) | (uint32(FFloat16(Shedding).Encoded) << 16); }
inline void SetBoneChainLength(FDynamicWindBoneData& B, float ChainLength) { B.PackedAuthored3 = (B.PackedAuthored3 & 0xFFFF0000u) | FFloat16(ChainLength).Encoded; }
inline void SetBoneFlutterFrequency(FDynamicWindBoneData& B, float Mult) { B.PackedAuthored3 = (B.PackedAuthored3 & 0x0000FFFFu) | (uint32(FFloat16(Mult).Encoded) << 16); }

inline void SetBoneBindPoseRotation(FDynamicWindBoneData& B, FVector4f Q)
{
	if (Q.W < 0.0f) { Q = -Q; }
	B.PackedBindPoseRotation.X = PackHalf2_CPU(Q.X, Q.Y);
	B.PackedBindPoseRotation.Y = PackHalf2_CPU(Q.Z, Q.W);
}

inline void SetBoneDirectionalAerodynamics(
	FDynamicWindBoneDirectionalData& B,
	FVector3f Diagonal,
	FVector3f OffDiagonal,
	FVector3f CoPX,
	FVector3f CoPY,
	FVector3f CoPZ)
{
	B.PackedDirectionalAero0.X = PackHalf2_CPU(Diagonal.X,    Diagonal.Y);
	B.PackedDirectionalAero0.Y = PackHalf2_CPU(Diagonal.Z,    OffDiagonal.X);
	B.PackedDirectionalAero0.Z = PackHalf2_CPU(OffDiagonal.Y, OffDiagonal.Z);
	B.PackedDirectionalAero0.W = PackHalf2_CPU(CoPX.X,        CoPX.Y);
	B.PackedDirectionalAero1.X = PackHalf2_CPU(CoPX.Z,        CoPY.X);
	B.PackedDirectionalAero1.Y = PackHalf2_CPU(CoPY.Y,        CoPY.Z);
	B.PackedDirectionalAero1.Z = PackHalf2_CPU(CoPZ.X,        CoPZ.Y);
	B.PackedDirectionalAero1.W = PackHalf2_CPU(CoPZ.Z,        0.0f);
}

inline void SetBoneTorsionInertiaSqrtRatio(FDynamicWindBoneDirectionalData& B, float SqrtRatio)
{
	B.PackedDirectionalAero1.W = (B.PackedDirectionalAero1.W & 0x0000FFFFu) | (uint32(FFloat16(SqrtRatio).Encoded) << 16);
}

inline void SetBoneDirectionalOcclusionSH(FDynamicWindBoneDirectionalData& B, const float SH[9], float PhysicalAreaRatio)
{
	B.PackedOcclusionSH0.X = PackHalf2_CPU(SH[0], SH[1]);
	B.PackedOcclusionSH0.Y = PackHalf2_CPU(SH[2], SH[3]);
	B.PackedOcclusionSH0.Z = PackHalf2_CPU(SH[4], SH[5]);
	B.PackedOcclusionSH0.W = PackHalf2_CPU(SH[6], SH[7]);
	B.PackedOcclusionSH1.X = PackHalf2_CPU(SH[8], PhysicalAreaRatio);
}

inline void SetBoneCenterOfPressureOffset(FDynamicWindBoneData& B, FVector3f V)
{
	B.PackedCenterOfPressureOffset.X = PackHalf2_CPU(V.X, V.Y);
	B.PackedCenterOfPressureOffset.Y = PackHalf2_CPU(V.Z, 0.0f);
}

inline void SetBoneDebugCenterOfMassOffset(FDynamicWindDebugBoneData& B, FVector3f V)
{
	B.PackedCenterOfMassOffset.X = PackHalf2_CPU(V.X, V.Y);
	B.PackedCenterOfMassOffset.Y = PackHalf2_CPU(V.Z, 0.0f);
}

#else // HLSL accessors for packed fields

uint GetMaxSimulationGroupIndex(FDynamicWindSkeletonData S) { return S.PackedSimGroupAndGroundCover & 0x7FFFFFFFu; }
uint GetIsGroundCover(FDynamicWindSkeletonData S) { return S.PackedSimGroupAndGroundCover >> 31; }


uint GetTotalTransformCount(FDynamicWindLeafTrackHeader H) { return H.TotalTransformCount; }
uint GetLeafIsCardinal(FDynamicWindLeafTrackHeader H)       { return  H.PackedFlags        & 1u; }
uint GetLeafIsNewlyActivated(FDynamicWindLeafTrackHeader H) { return (H.PackedFlags >> 1) & 1u; }
uint GetLeafWritePrevious(FDynamicWindLeafTrackHeader H)    { return (H.PackedFlags >> 2) & 1u; }

uint GetIntegrateForceOffset(FDynamicWindIntegrateTrackHeader H)       { return  H.PackedForceRange       & 0xFFFFu; }
uint GetIntegrateForceCount(FDynamicWindIntegrateTrackHeader H)        { return  H.PackedForceRange       >> 16; }
uint GetIntegratePushCapsuleOffset(FDynamicWindIntegrateTrackHeader H) { return  H.PackedPushCapsuleRange & 0xFFFFu; }
uint GetIntegratePushCapsuleCount(FDynamicWindIntegrateTrackHeader H)  { return  H.PackedPushCapsuleRange >> 16; }
uint GetIntegrateIsCardinal(FDynamicWindIntegrateTrackHeader H)        { return  H.PackedFlags            & 1u; }
uint GetIntegrateIsNewlyActivated(FDynamicWindIntegrateTrackHeader H)  { return (H.PackedFlags >> 1)      & 1u; }
float GetIntegrateFadeAlpha(FDynamicWindIntegrateTrackHeader H) { return asfloat(H.PackedFadeAlpha); }

void SetLeafIsCardinalInPlace      (inout FDynamicWindLeafTrackHeader H,      uint V) { H.PackedFlags = (H.PackedFlags & ~1u)        | (V & 1u); }
void SetLeafIsNewlyActivatedInPlace(inout FDynamicWindLeafTrackHeader H,      uint V) { H.PackedFlags = (H.PackedFlags & ~(1u << 1)) | ((V & 1u) << 1); }
void SetLeafWritePreviousInPlace   (inout FDynamicWindLeafTrackHeader H,      uint V) { H.PackedFlags = (H.PackedFlags & ~(1u << 2)) | ((V & 1u) << 2); }
void SetIntegrateIsCardinalInPlace       (inout FDynamicWindIntegrateTrackHeader H, uint V) { H.PackedFlags = (H.PackedFlags & ~1u)        | (V & 1u); }
void SetIntegrateIsNewlyActivatedInPlace (inout FDynamicWindIntegrateTrackHeader H, uint V) { H.PackedFlags = (H.PackedFlags & ~(1u << 1)) | ((V & 1u) << 1); }

uint GetForceBasis(FDynamicWindForce F) { return F.PackedFlags & DYNAMIC_WIND_FORCE_BASIS_MASK; }
uint GetForceHistoryOffset(FDynamicWindForce F) { return (F.PackedFlags & DYNAMIC_WIND_FORCE_HISTORY_OFFSET_MASK) >> DYNAMIC_WIND_FORCE_HISTORY_OFFSET_SHIFT; }
uint GetForceHistoryCount(FDynamicWindForce F) { return (F.PackedFlags & DYNAMIC_WIND_FORCE_HISTORY_COUNT_MASK) >> DYNAMIC_WIND_FORCE_HISTORY_COUNT_SHIFT; }
float GetForceFalloffPower(FDynamicWindForce F) { return f16tof32(F.PackedFalloffAndLobe & 0xFFFFu); }
float GetForceSuctionStrength(FDynamicWindForce F) { return f16tof32(F.PackedFalloffAndLobe >> 16); }
float GetForceTurbulenceScale(FDynamicWindForce F) { return f16tof32(F.PackedTurbulence & 0xFFFFu); }
float GetForceTurbulenceRate(FDynamicWindForce F) { return f16tof32(F.PackedTurbulence >> 16); }
float GetForceHistoryFalloffPower(FDynamicWindForceHistorySample F) { return f16tof32(F.PackedFalloffAndLobe & 0xFFFFu); }
float GetForceHistoryLobeAmount(FDynamicWindForceHistorySample F) { return f16tof32(F.PackedFalloffAndLobe >> 16); }
float GetForceHistoryCompressionStrength(FDynamicWindForceHistorySample F) { return f16tof32(F.PackedCompression & 0xFFFFu); }

uint GetBoneParentIndex(FDynamicWindBoneData B) { return B.PackedParentAndFlags & 0xFFFFu; }
uint GetBoneIsTrunkBone(FDynamicWindBoneData B) { return (B.PackedParentAndFlags >> 16) & 1u; }
uint GetBoneSimulationGroupIndex(FDynamicWindBoneData B) { return (B.PackedParentAndFlags >> 17) & 0x7Fu; }
uint GetBoneUseHardBendClamp    (FDynamicWindBoneData B) { return (B.PackedParentAndFlags >> 24) & 1u; }

float4 GetBoneBindPoseRotation(FDynamicWindBoneData B)
{
	const float4 Q = float4(
		f16tof32(B.PackedBindPoseRotation.x & 0xFFFFu),
		f16tof32(B.PackedBindPoseRotation.x >> 16),
		f16tof32(B.PackedBindPoseRotation.y & 0xFFFFu),
		f16tof32(B.PackedBindPoseRotation.y >> 16));
	const float LenSq = dot(Q, Q);
	return (LenSq > 1e-8f) ? Q * rsqrt(LenSq) : float4(0, 0, 0, 1);
}

float3 GetBoneCenterOfPressureOffset(FDynamicWindBoneData B)
{
	return float3(
		f16tof32(B.PackedCenterOfPressureOffset.x & 0xFFFFu),
		f16tof32(B.PackedCenterOfPressureOffset.x >> 16),
		f16tof32(B.PackedCenterOfPressureOffset.y & 0xFFFFu));
}

float3 GetBoneDebugCenterOfMassOffset(FDynamicWindDebugBoneData B)
{
	return float3(
		f16tof32(B.PackedCenterOfMassOffset.x & 0xFFFFu),
		f16tof32(B.PackedCenterOfMassOffset.x >> 16),
		f16tof32(B.PackedCenterOfMassOffset.y & 0xFFFFu));
}

float GetBoneInfluence(FDynamicWindBoneData B) { return f16tof32(B.PackedAuthored1 & 0xFFFFu); }
float GetBoneDragCoeff(FDynamicWindBoneData B) { return f16tof32(B.PackedAuthored1 >> 16); }
float GetBoneMaxBendAngle(FDynamicWindBoneData B) { return f16tof32(B.PackedAuthored2 & 0xFFFFu); }
float GetBoneSheddingCoefficient(FDynamicWindBoneData B) { return f16tof32(B.PackedAuthored2 >> 16); }
float GetBoneChainLength(FDynamicWindBoneData B) { return f16tof32(B.PackedAuthored3 & 0xFFFFu); }
float GetBoneFlutterFrequency(FDynamicWindBoneData B) { return f16tof32(B.PackedAuthored3 >> 16); }

float DynamicWindUnpackLo(uint Packed) { return f16tof32(Packed & 0xFFFFu); }
float DynamicWindUnpackHi(uint Packed) { return f16tof32(Packed >> 16); }

float3 GetBoneDirectionalTensorDiagonal(FDynamicWindBoneDirectionalData B)
{
	return float3(
		DynamicWindUnpackLo(B.PackedDirectionalAero0.x),
		DynamicWindUnpackHi(B.PackedDirectionalAero0.x),
		DynamicWindUnpackLo(B.PackedDirectionalAero0.y));
}

float3 GetBoneDirectionalTensorOffDiagonal(FDynamicWindBoneDirectionalData B)
{
	return float3(
		DynamicWindUnpackHi(B.PackedDirectionalAero0.y),
		DynamicWindUnpackLo(B.PackedDirectionalAero0.z),
		DynamicWindUnpackHi(B.PackedDirectionalAero0.z));
}

void GetBoneAxisCentersOfPressure(FDynamicWindBoneDirectionalData B, out float3 OutCoPX, out float3 OutCoPY, out float3 OutCoPZ)
{
	OutCoPX = float3(
		DynamicWindUnpackLo(B.PackedDirectionalAero0.w),
		DynamicWindUnpackHi(B.PackedDirectionalAero0.w),
		DynamicWindUnpackLo(B.PackedDirectionalAero1.x));
	OutCoPY = float3(
		DynamicWindUnpackHi(B.PackedDirectionalAero1.x),
		DynamicWindUnpackLo(B.PackedDirectionalAero1.y),
		DynamicWindUnpackHi(B.PackedDirectionalAero1.y));
	OutCoPZ = float3(
		DynamicWindUnpackLo(B.PackedDirectionalAero1.z),
		DynamicWindUnpackHi(B.PackedDirectionalAero1.z),
		DynamicWindUnpackLo(B.PackedDirectionalAero1.w));
}

float GetBoneTorsionInertiaSqrtRatio(FDynamicWindBoneDirectionalData B)
{
	return DynamicWindUnpackHi(B.PackedDirectionalAero1.w);
}

float EvaluateOcclusionOpticalDepthSH(float4 SH0, float4 SH1, float SH8, float3 D)
{
	const float Sum =
		  0.2820947918f                             * SH0.x
		+ 0.4886025119f * D.y                       * SH0.y
		+ 0.4886025119f * D.z                       * SH0.z
		+ 0.4886025119f * D.x                       * SH0.w
		+ 1.0925484306f * D.x * D.y                 * SH1.x
		+ 1.0925484306f * D.y * D.z                 * SH1.y
		+ 0.3153915653f * (3.0f * D.z * D.z - 1.0f) * SH1.z
		+ 1.0925484306f * D.x * D.z                 * SH1.w
		+ 0.5462742153f * (D.x * D.x - D.y * D.y)   * SH8;
	return max(Sum, 0.0f);
}

struct FDynamicWindBoneAero
{
	float3 TensorDiagonal;
	float3 TensorOffDiagonal;
	float3 CoPX;
	float3 CoPY;
	float3 CoPZ;
	float  PhysicalAreaRatio;
	float4 OcclusionSH0;
	float4 OcclusionSH1;
	float  OcclusionSH8;
};

FDynamicWindBoneAero DecodeBoneAero(FDynamicWindBoneDirectionalData B)
{
	FDynamicWindBoneAero A;
	A.TensorDiagonal    = GetBoneDirectionalTensorDiagonal(B);
	A.TensorOffDiagonal = GetBoneDirectionalTensorOffDiagonal(B);
	GetBoneAxisCentersOfPressure(B, A.CoPX, A.CoPY, A.CoPZ);
	A.PhysicalAreaRatio = DynamicWindUnpackHi(B.PackedOcclusionSH1.x);
	A.OcclusionSH0 = float4(
		DynamicWindUnpackLo(B.PackedOcclusionSH0.x), DynamicWindUnpackHi(B.PackedOcclusionSH0.x),
		DynamicWindUnpackLo(B.PackedOcclusionSH0.y), DynamicWindUnpackHi(B.PackedOcclusionSH0.y));
	A.OcclusionSH1 = float4(
		DynamicWindUnpackLo(B.PackedOcclusionSH0.z), DynamicWindUnpackHi(B.PackedOcclusionSH0.z),
		DynamicWindUnpackLo(B.PackedOcclusionSH0.w), DynamicWindUnpackHi(B.PackedOcclusionSH0.w));
	A.OcclusionSH8 = DynamicWindUnpackLo(B.PackedOcclusionSH1.x);
	return A;
}

float EvaluateProjectedAreaShape(FDynamicWindBoneAero A, float3 UnitDirection)
{
	const float3 D = UnitDirection;
	const float Quadratic =
		  D.x * D.x * A.TensorDiagonal.x
		+ D.y * D.y * A.TensorDiagonal.y
		+ D.z * D.z * A.TensorDiagonal.z
		+ 2.0f * (D.x * D.y * A.TensorOffDiagonal.x + D.x * D.z * A.TensorOffDiagonal.y + D.y * D.z * A.TensorOffDiagonal.z);

	return sqrt(max(Quadratic, 0.0f));
}

float3 EvaluateDirectionalCenterOfPressure(FDynamicWindBoneAero A, float3 UnitDirection)
{
	const float3 W   = UnitDirection * UnitDirection * A.TensorDiagonal;
	const float  Sum = W.x + W.y + W.z;
	return (A.CoPX * W.x + A.CoPY * W.y + A.CoPZ * W.z) / max(Sum, 1e-6f);
}

// State buffer pack/unpack helpers ===========================================================

uint2 PackHalf3(float3 V)
{
	return uint2(f32tof16(V.x) | (f32tof16(V.y) << 16), f32tof16(V.z));
}

float3 UnpackHalf3(uint2 Packed)
{
	return float3(f16tof32(Packed.x & 0xFFFFu), f16tof32(Packed.x >> 16), f16tof32(Packed.y & 0xFFFFu));
}

uint2 PackUnitQuat(float4 Q)
{
	if (Q.w < 0.0f) Q = -Q;
	return uint2(f32tof16(Q.x) | (f32tof16(Q.y) << 16), f32tof16(Q.z) | (f32tof16(Q.w) << 16));
}

float4 UnpackUnitQuat(uint2 Packed)
{
	const float4 Q = float4(
		f16tof32(Packed.x & 0xFFFFu),
		f16tof32(Packed.x >> 16),
		f16tof32(Packed.y & 0xFFFFu),
		f16tof32(Packed.y >> 16));
	const float LenSq = dot(Q, Q);
	return (LenSq > 1e-8f) ? Q * rsqrt(LenSq) : float4(0, 0, 0, 1);
}

#endif //__cplusplus
