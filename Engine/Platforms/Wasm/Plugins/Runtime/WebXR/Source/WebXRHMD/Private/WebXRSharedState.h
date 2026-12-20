// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Matrix.h"
#include "Math/Plane.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"

#include <atomic>
#include <cstddef>
#include <type_traits>

/**
 * Shared lock-free Wasm heap layout between BrowserMainThread (library_wasm_webxr.js)
 * and GameThread / RenderThread / WebGPUExecutor (WebXRHMD).
 *
 * Every field uses fixed-width 32/64-bit types (zero pointers) so Wasm32 and Wasm64 (Memory64 >4 GiB)
 * share identical byte and word offsets. All offsets are enforced via static_assert below.
 */
namespace WebXRConstants
{
	static constexpr uint32 SharedStateMagic = 0x57585231u; // 'WXR1'
	static constexpr uint32 SharedStateVersion = 1u;
	static constexpr uint32 NumEyes = 2u;
	static constexpr uint32 NumControllers = 2u;
	static constexpr uint32 MaxControllerButtons = 7u;
	static constexpr uint32 NumControllerButtonSlots = 8u;
	static constexpr uint32 NumControllerAxes = 4u;
	static constexpr uint32 NumHandJoints = 25u; // WebXR Hand Input Level 1 (0=wrist .. 24=pinky-finger-tip)
	static constexpr uint32 DefaultEyeWidth = 1440u;
	static constexpr uint32 DefaultEyeHeight = 1584u;
}

namespace EWebXRCapabilityFlags
{
	enum Type : uint32
	{
		None                  = 0u,
		NavigatorXRPresent    = (1u << 0),
		VRProbeComplete       = (1u << 1),
		VRSupported           = (1u << 2),
		ARProbeComplete       = (1u << 3),
		ARSupported           = (1u << 4),
		XRGPUBindingAvailable = (1u << 5),
		HandTrackingActive    = (1u << 6),
	};
}

enum class EWebXRSessionState : uint32
{
	Idle           = 0u,
	Requesting     = 1u,
	Visible        = 2u,
	VisibleBlurred = 3u,
	Hidden         = 4u,
	Ending         = 5u,
};

namespace EWebXRPoseFlags
{
	enum Type : uint32
	{
		None             = 0u,
		OrientationValid = (1u << 0),
		PositionValid    = (1u << 1),
		EmulatedPosition = (1u << 2),
	};
}

namespace EWebXRFrameFlags
{
	enum Type : uint32
	{
		None            = 0u,
		ViewerPoseValid = (1u << 0),
		ViewsValid      = (1u << 1),
		BoundsValid     = (1u << 2),
		IsAR            = (1u << 3),
		HasFloorOrigin  = (1u << 4),
	};
}

namespace EWebXRFeatureRequestFlags
{
	enum Type : uint32
	{
		None         = 0u,
		LocalFloor   = (1u << 0),
		BoundedFloor = (1u << 1),
		HandTracking = (1u << 2),
		Layers       = (1u << 3),
		WebGPU       = (1u << 4),
	};
}

enum class EWebXRTrackingSpace : uint32
{
	Local        = 0u,
	LocalFloor   = 1u,
	BoundedFloor = 2u,
};

enum class EWebXRInteractionProfile : uint32
{
	Generic       = 0u,
	OculusTouch   = 1u,
	ValveIndex    = 2u,
	HTCVive       = 3u,
	MixedReality  = 4u,
	HandPinch     = 5u,
};

/** 32-byte pose in WebXR right-handed meters (-Z forward, +Y up, +X right). */
struct FWebXRPosef
{
	float Position[3];
	float Orientation[4]; // [x, y, z, w]
	uint32 ValidFlags;    // EWebXRPoseFlags
};
static_assert(sizeof(FWebXRPosef) == 32, "FWebXRPosef size mismatch");

/** 64-byte per-eye view snapshot. */
struct FWebXREyeViewf
{
	FWebXRPosef Pose;     // Eye pose in active WebXR referenceSpace
	float FovTan[4];      // [TanLeft, TanRight, TanUp, TanDown], signed tangents (TanLeft < 0, TanDown < 0)
	int32 Viewport[4];    // [X, Y, Width, Height]
};
static_assert(sizeof(FWebXREyeViewf) == 64, "FWebXREyeViewf size mismatch");

/** 144-byte per-hand motion controller snapshot (index 0 = Left, index 1 = Right). */
struct FWebXRControllerSnapshot
{
	uint32 Connected;
	uint32 Handedness;        // 1 = Left, 2 = Right
	uint32 TargetRayMode;     // 0 = tracked-pointer, 1 = gaze, 2 = screen, 3 = transient-pointer
	uint32 ProfileId;         // EWebXRInteractionProfile
	FWebXRPosef GripPose;     // 32 bytes (offset 16)
	FWebXRPosef AimPose;      // 32 bytes (offset 48)
	uint32 NumButtons;        // offset 80 (up to 7: trigger, squeeze, touchpad, thumbstick, primaryA/X, secondaryB/Y, menu)
	uint32 NumAxes;           // offset 84 (up to 4)
	uint32 ButtonPressedMask; // offset 88
	uint32 ButtonTouchedMask; // offset 92
	float ButtonValues[WebXRConstants::NumControllerButtonSlots]; // offset 96 (32 bytes)
	float Axes[WebXRConstants::NumControllerAxes];                // offset 128 (16 bytes: [TouchpadX, TouchpadY, ThumbstickX, ThumbstickY])
};
static_assert(sizeof(FWebXRControllerSnapshot) == 144, "FWebXRControllerSnapshot size mismatch");

/** 32-byte articulated hand joint in WebXR right-handed meters. */
struct FWebXRJointPosef
{
	float Position[3];
	float Radius;
	float Orientation[4]; // [x, y, z, w]
};
static_assert(sizeof(FWebXRJointPosef) == 32, "FWebXRJointPosef size mismatch");

/** 808-byte per-hand 25-joint snapshot (index 0 = Left, index 1 = Right). */
struct FWebXRHandSnapshot
{
	uint32 Active;
	uint32 JointValidMask; // Bits 0..24
	FWebXRJointPosef Joints[WebXRConstants::NumHandJoints];
};
static_assert(sizeof(FWebXRHandSnapshot) == 808, "FWebXRHandSnapshot size mismatch");

/** 2112-byte trivially-copyable POD payload inside each double-buffered frame slot. */
struct FWebXRFramePayload
{
	double PredictedDisplayTimeMs;                                      // slot offset 8  (payload offset 0)
	uint32 FrameNumber;                                                 // slot offset 16 (payload offset 8)
	uint32 EyeWidth;                                                    // slot offset 20 (payload offset 12)
	uint32 EyeHeight;                                                   // slot offset 24 (payload offset 16)
	uint32 ViewCount;                                                   // slot offset 28 (payload offset 20)
	uint32 Flags;                                                       // slot offset 32 (payload offset 24)
	uint32 TrackingSpaceType;                                           // slot offset 36 (payload offset 28)
	FWebXRPosef ViewerPose;                                             // slot offset 40 (payload offset 32, 32 B)
	FWebXREyeViewf Eyes[WebXRConstants::NumEyes];                       // slot offset 72 (payload offset 64, 128 B)
	float BoundsExtent[2];                                              // slot offset 200 (payload offset 192, 8 B)
	uint32 InteractionProfileId;                                        // slot offset 208 (payload offset 200)
	uint32 PayloadReserved0;                                            // slot offset 212 (payload offset 204)
	FWebXRControllerSnapshot Controllers[WebXRConstants::NumControllers]; // slot offset 216 (payload offset 208, 288 B)
	FWebXRHandSnapshot Hands[WebXRConstants::NumControllers];           // slot offset 504 (payload offset 496, 1616 B)
};
static_assert(sizeof(FWebXRFramePayload) == 2112, "FWebXRFramePayload size mismatch");
static_assert(std::is_trivially_copyable_v<FWebXRFramePayload>, "FWebXRFramePayload must remain trivially copyable");

/** 2128-byte sequence-locked frame slot (532 32-bit words). */
struct FWebXRFrameSlot
{
	std::atomic<uint32> SequenceBegin; // offset 0 (odd = writing, even != 0 = quiescent)
	uint32 SlotReserved0;              // offset 4
	FWebXRFramePayload Payload;        // offset 8..2119
	std::atomic<uint32> SequenceEnd;   // offset 2120 (matches SequenceBegin when commit finishes)
	uint32 SlotReserved1;              // offset 2124
};
static_assert(sizeof(std::atomic<uint32>) == 4, "atomic<uint32> must be 4 bytes");
static_assert(offsetof(FWebXRFrameSlot, Payload) == 8, "FWebXRFrameSlot::Payload offset mismatch");
static_assert(offsetof(FWebXRFrameSlot, SequenceEnd) == 2120, "FWebXRFrameSlot::SequenceEnd offset mismatch");
static_assert(sizeof(FWebXRFrameSlot) == 2128, "FWebXRFrameSlot size mismatch");

/**
 * 4352-byte 64-byte-aligned shared state block allocated in Wasm linear memory.
 */
struct alignas(64) FWebXRSharedState
{
	uint32 Magic;                                // offset 0  (word 0)
	uint32 Version;                              // offset 4  (word 1)
	std::atomic<uint32> CapabilityFlags;         // offset 8  (word 2)
	std::atomic<uint32> SessionState;            // offset 12 (word 3)
	std::atomic<uint32> SessionActive;           // offset 16 (word 4)
	std::atomic<uint32> IsAR;                    // offset 20 (word 5)
	std::atomic<uint32> ActiveSlot;              // offset 24 (word 6)
	std::atomic<uint32> FrameSerial;             // offset 28 (word 7)
	std::atomic<uint32> SubmittedFrameSerial;    // offset 32 (word 8)
	std::atomic<uint32> RecommendedEyeWidth;     // offset 36 (word 9)
	std::atomic<uint32> RecommendedEyeHeight;    // offset 40 (word 10)
	std::atomic<uint32> SubmissionMode;          // offset 44 (word 11: 0=XRWebGLLayer, 1=XRGPUBinding)
	std::atomic<uint32> LastErrorCode;           // offset 48 (word 12)
	std::atomic<uint32> ButtonArmed;             // offset 52 (word 13)
	uint32 ReservedHeader[2];                    // offset 56 (words 14..15)
	FWebXRFrameSlot Slots[2];                    // offset 64 (word 16) and offset 2192 (word 548)
	uint32 ReservedCacheLinePad[8];              // offset 4320..4351

	void InitializeDefaults()
	{
		Magic = WebXRConstants::SharedStateMagic;
		Version = WebXRConstants::SharedStateVersion;
		CapabilityFlags.store(0u, std::memory_order_relaxed);
		SessionState.store(static_cast<uint32>(EWebXRSessionState::Idle), std::memory_order_relaxed);
		SessionActive.store(0u, std::memory_order_relaxed);
		IsAR.store(0u, std::memory_order_relaxed);
		ActiveSlot.store(0u, std::memory_order_relaxed);
		FrameSerial.store(0u, std::memory_order_relaxed);
		SubmittedFrameSerial.store(0u, std::memory_order_relaxed);
		RecommendedEyeWidth.store(WebXRConstants::DefaultEyeWidth, std::memory_order_relaxed);
		RecommendedEyeHeight.store(WebXRConstants::DefaultEyeHeight, std::memory_order_relaxed);
		SubmissionMode.store(0u, std::memory_order_relaxed);
		LastErrorCode.store(0u, std::memory_order_relaxed);
		ButtonArmed.store(0u, std::memory_order_relaxed);
		ReservedHeader[0] = 0u;
		ReservedHeader[1] = 0u;
		for (uint32 i = 0; i < 2u; ++i)
		{
			Slots[i].SequenceBegin.store(0u, std::memory_order_relaxed);
			Slots[i].SlotReserved0 = 0u;
			FMemory::Memzero(Slots[i].Payload);
			Slots[i].Payload.EyeWidth = WebXRConstants::DefaultEyeWidth;
			Slots[i].Payload.EyeHeight = WebXRConstants::DefaultEyeHeight;
			Slots[i].Payload.ViewCount = WebXRConstants::NumEyes;
			for (uint32 Eye = 0; Eye < WebXRConstants::NumEyes; ++Eye)
			{
				Slots[i].Payload.Eyes[Eye].Pose.Orientation[3] = 1.0f;
				Slots[i].Payload.Eyes[Eye].FovTan[0] = -1.0f;
				Slots[i].Payload.Eyes[Eye].FovTan[1] = 1.0f;
				Slots[i].Payload.Eyes[Eye].FovTan[2] = 1.0f;
				Slots[i].Payload.Eyes[Eye].FovTan[3] = -1.0f;
			}
			Slots[i].Payload.ViewerPose.Orientation[3] = 1.0f;
			Slots[i].SequenceEnd.store(0u, std::memory_order_relaxed);
			Slots[i].SlotReserved1 = 0u;
		}
		FMemory::Memzero(ReservedCacheLinePad);
	}

	/**
	 * Lock-free sequence-checked snapshot reader safe on GameThread and RenderThread simultaneously.
	 * Never blocks BrowserMainThread: if the primary slot is mid-write (odd sequence), falls back immediately to the alternate slot.
	 */
	bool TryReadLatestFrame(FWebXRFramePayload& OutPayload) const
	{
		const uint32 Preferred = ActiveSlot.load(std::memory_order_acquire) & 1u;
		for (uint32 Attempt = 0; Attempt < 4u; ++Attempt)
		{
			const uint32 SlotIndex = (Attempt & 1u) == 0u ? Preferred : (Preferred ^ 1u);
			const FWebXRFrameSlot& Slot = Slots[SlotIndex];
			const uint32 Seq1 = Slot.SequenceBegin.load(std::memory_order_acquire);
			if (Seq1 == 0u || (Seq1 & 1u) != 0u)
			{
				continue;
			}
			FMemory::Memcpy(&OutPayload, &Slot.Payload, sizeof(FWebXRFramePayload));
			std::atomic_thread_fence(std::memory_order_acquire);
			const uint32 SeqEnd = Slot.SequenceEnd.load(std::memory_order_acquire);
			const uint32 Seq2 = Slot.SequenceBegin.load(std::memory_order_acquire);
			if (Seq1 == Seq2 && Seq1 == SeqEnd)
			{
				return true;
			}
		}
		return false;
	}
};

static_assert(offsetof(FWebXRSharedState, CapabilityFlags) == 8, "CapabilityFlags offset mismatch");
static_assert(offsetof(FWebXRSharedState, SessionState) == 12, "SessionState offset mismatch");
static_assert(offsetof(FWebXRSharedState, SessionActive) == 16, "SessionActive offset mismatch");
static_assert(offsetof(FWebXRSharedState, IsAR) == 20, "IsAR offset mismatch");
static_assert(offsetof(FWebXRSharedState, ActiveSlot) == 24, "ActiveSlot offset mismatch");
static_assert(offsetof(FWebXRSharedState, FrameSerial) == 28, "FrameSerial offset mismatch");
static_assert(offsetof(FWebXRSharedState, SubmittedFrameSerial) == 32, "SubmittedFrameSerial offset mismatch");
static_assert(offsetof(FWebXRSharedState, RecommendedEyeWidth) == 36, "RecommendedEyeWidth offset mismatch");
static_assert(offsetof(FWebXRSharedState, RecommendedEyeHeight) == 40, "RecommendedEyeHeight offset mismatch");
static_assert(offsetof(FWebXRSharedState, SubmissionMode) == 44, "SubmissionMode offset mismatch");
static_assert(offsetof(FWebXRSharedState, LastErrorCode) == 48, "LastErrorCode offset mismatch");
static_assert(offsetof(FWebXRSharedState, ButtonArmed) == 52, "ButtonArmed offset mismatch");
static_assert(offsetof(FWebXRSharedState, Slots) == 64, "Slots offset mismatch");
static_assert(sizeof(FWebXRSharedState) == 4352, "FWebXRSharedState size mismatch");

namespace WebXRMath
{
	/**
	 * Converts a WebXR right-handed quaternion (-Z forward, +Y up, +X right)
	 * to an Unreal left-handed quaternion (+X forward, +Z up, +Y right), matching OpenXRCore.h ToFQuat.
	 */
	inline FQuat ToUEQuat(const float Quat[4])
	{
		FQuat Result(-Quat[2], Quat[0], Quat[1], -Quat[3]);
		if (!Result.ContainsNaN() && Result.SizeSquared() > UE_SMALL_NUMBER)
		{
			Result.Normalize();
			return Result;
		}
		return FQuat::Identity;
	}

	/**
	 * Converts a WebXR right-handed position in meters (-Z forward, +Y up, +X right)
	 * to an Unreal left-handed position in centimeters (+X forward, +Z up, +Y right), scaled by WorldToMetersScale.
	 */
	inline FVector ToUEPosition(const float Pos[3], float WorldToMetersScale)
	{
		const FVector Result(
			-static_cast<double>(Pos[2]) * static_cast<double>(WorldToMetersScale),
			 static_cast<double>(Pos[0]) * static_cast<double>(WorldToMetersScale),
			 static_cast<double>(Pos[1]) * static_cast<double>(WorldToMetersScale));
		return Result.ContainsNaN() ? FVector::ZeroVector : Result;
	}

	inline FTransform ToUETransform(const FWebXRPosef& Pose, float WorldToMetersScale)
	{
		const FQuat Rot = (Pose.ValidFlags & EWebXRPoseFlags::OrientationValid) ? ToUEQuat(Pose.Orientation) : FQuat::Identity;
		const FVector Loc = (Pose.ValidFlags & EWebXRPoseFlags::PositionValid) ? ToUEPosition(Pose.Position, WorldToMetersScale) : FVector::ZeroVector;
		return FTransform(Rot, Loc, FVector::OneVector);
	}

	/**
	 * Constructs Unreal Engine's Reverse-Z infinite perspective projection matrix from signed asymmetric FOV tangents
	 * [TanLeft, TanRight, TanUp, TanDown] (where TanLeft < 0 and TanDown < 0 for a centered frustum), matching OpenXRHMD.cpp.
	 */
	inline FMatrix BuildReverseZProjectionMatrix(float TanLeft, float TanRight, float TanUp, float TanDown, float NearClipPlaneCm)
	{
		if (!FMath::IsFinite(TanLeft) || !FMath::IsFinite(TanRight) || (TanRight - TanLeft) <= 1e-4f)
		{
			TanLeft = -1.0f;
			TanRight = 1.0f;
		}
		if (!FMath::IsFinite(TanUp) || !FMath::IsFinite(TanDown) || (TanUp - TanDown) <= 1e-4f)
		{
			TanDown = -1.0f;
			TanUp = 1.0f;
		}

		const float ZNear = FMath::Max(NearClipPlaneCm, 0.1f);
		const float SumRL = TanRight + TanLeft;
		const float SumTB = TanUp + TanDown;
		const float InvRL = 1.0f / (TanRight - TanLeft);
		const float InvTB = 1.0f / (TanUp - TanDown);

		return FMatrix(
			FPlane(2.0f * InvRL, 0.0f, 0.0f, 0.0f),
			FPlane(0.0f, 2.0f * InvTB, 0.0f, 0.0f),
			FPlane(SumRL * -InvRL, SumTB * -InvTB, 0.0f, 1.0f),
			FPlane(0.0f, 0.0f, ZNear, 0.0f)
		);
	}
}
