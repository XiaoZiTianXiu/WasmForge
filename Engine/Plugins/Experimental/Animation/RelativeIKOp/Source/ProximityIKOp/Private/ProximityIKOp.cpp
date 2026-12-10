// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProximityIKOp.h"

#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Rig/IKRigDataTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Misc/FileHelper.h"

#if WITH_EDITOR
#include "PrimitiveDrawingUtils.h"
#include "Engine/EngineTypes.h"
#endif

#define LOCTEXT_NAMESPACE "ProximityIKOp"

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/** Returns the local aim axis direction for a pair. */
static FVector GetAimAxisDir(const FProximityEffectorPair& Pair)
{
	switch (Pair.AimAxisDirection)
	{
	case EAimAxisDirection::PlusX:  return FVector( 1, 0, 0);
	case EAimAxisDirection::MinusX: return FVector(-1, 0, 0);
	case EAimAxisDirection::PlusY:  return FVector( 0, 1, 0);
	case EAimAxisDirection::MinusY: return FVector( 0,-1, 0);
	case EAimAxisDirection::PlusZ:  return FVector( 0, 0, 1);
	case EAimAxisDirection::MinusZ: return FVector( 0, 0,-1);
	default:                        return FVector( 1, 0, 0);
	}
}

/** Hermite smoothstep: maps [0,1] → [0,1] with zero first derivative at endpoints. */
static FORCEINLINE double SmoothStep01(double T)
{
	return T * T * (3.0 - 2.0 * T);
}

/** Applies falloff curve to a 0-1 activation parameter T. */
static double ApplyFalloff(double T, EActivationFalloff Falloff)
{
	switch (Falloff)
	{
	case EActivationFalloff::Quadratic:  return T * T;
	case EActivationFalloff::SmoothStep: return SmoothStep01(T);
	default:                             return T;
	}
}

/** Build a temporary FCachedVolumeTransform from bone pose + volume shape (init-only helper). */
static FCachedVolumeTransform BuildTempVolume(
	const FTransform& BoneTfm, const FRetargetVolumeShape& Shape, ERetargetVolumeShapeType ShapeType)
{
	FCachedVolumeTransform V;
	const FQuat VolumeRot = BoneTfm.GetRotation() * FQuat(Shape.LocalRotationOffset);
	V.Center = BoneTfm.TransformPosition(Shape.LocalCenterOffset);
	V.AxisX = VolumeRot.GetAxisX();
	V.AxisY = VolumeRot.GetAxisY();
	V.AxisZ = VolumeRot.GetAxisZ();
	V.Extents = Shape.HalfExtents + FVector(Shape.Padding);
	V.MaxExtent = V.Extents.GetMax();
	V.ShapeType = ShapeType;
	return V;
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

const UClass* FIKRetargetProximityIKOpSettings::GetControllerType() const
{
	return UIKRetargetProximityIKController::StaticClass();
}

void FIKRetargetProximityIKOpSettings::CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom)
{
	// copy everything except structural arrays (which are ReinitializeOnEdit)
	static const TArray<FName> PropertiesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, Effectors),
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, TrackingVolumes),
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, PoleChains),
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, Landmarks),
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, EffectorPairs),
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, AttachPins),
		GET_MEMBER_NAME_CHECKED(FIKRetargetProximityIKOpSettings, CorrectionMode)};
	FIKRetargetOpBase::CopyStructProperties(
		FIKRetargetProximityIKOpSettings::StaticStruct(),
		InSettingsToCopyFrom,
		this,
		PropertiesToIgnore);

	// copy mutable sub-properties of each effector/tracking volume by index
	// (array count changes trigger reinit via ReinitializeOnEdit, so counts match here)
	const auto* NewSettings = reinterpret_cast<const FIKRetargetProximityIKOpSettings*>(InSettingsToCopyFrom);

	static const TArray<FName> BonesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FProximityEffector, SourceBone),
		GET_MEMBER_NAME_CHECKED(FProximityEffector, TargetBone),
		GET_MEMBER_NAME_CHECKED(FProximityEffector, Label),
		GET_MEMBER_NAME_CHECKED(FProximityEffector, Category),
		GET_MEMBER_NAME_CHECKED(FProximityEffector, EffectorPinLabels)};

	for (int32 i = 0; i < FMath::Min(Effectors.Num(), NewSettings->Effectors.Num()); ++i)
	{
		FIKRetargetOpBase::CopyStructProperties(
			FProximityEffector::StaticStruct(),
			&NewSettings->Effectors[i],
			&Effectors[i],
			BonesToIgnore);
	}

	for (int32 i = 0; i < FMath::Min(TrackingVolumes.Num(), NewSettings->TrackingVolumes.Num()); ++i)
	{
		FIKRetargetOpBase::CopyStructProperties(
			FProximityTrackingVolume::StaticStruct(),
			&NewSettings->TrackingVolumes[i],
			&TrackingVolumes[i],
			BonesToIgnore);
	}

	static const TArray<FName> PoleChainBonesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FProximityPoleChain, SourcePoleBone),
		GET_MEMBER_NAME_CHECKED(FProximityPoleChain, TargetPoleBone),
		GET_MEMBER_NAME_CHECKED(FProximityPoleChain, TargetChainStartBone),
		GET_MEMBER_NAME_CHECKED(FProximityPoleChain, TargetChainEndBone),
		GET_MEMBER_NAME_CHECKED(FProximityPoleChain, Label)};

	for (int32 i = 0; i < FMath::Min(PoleChains.Num(), NewSettings->PoleChains.Num()); ++i)
	{
		FIKRetargetOpBase::CopyStructProperties(
			FProximityPoleChain::StaticStruct(),
			&NewSettings->PoleChains[i],
			&PoleChains[i],
			PoleChainBonesToIgnore);
	}

	static const TArray<FName> LandmarkBonesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FProximityLandmark, SourceBone),
		GET_MEMBER_NAME_CHECKED(FProximityLandmark, TargetBone),
		GET_MEMBER_NAME_CHECKED(FProximityLandmark, LandmarkName),
		GET_MEMBER_NAME_CHECKED(FProximityLandmark, bPairRefinement)};

	for (int32 i = 0; i < FMath::Min(Landmarks.Num(), NewSettings->Landmarks.Num()); ++i)
	{
		FIKRetargetOpBase::CopyStructProperties(
			FProximityLandmark::StaticStruct(),
			&NewSettings->Landmarks[i],
			&Landmarks[i],
			LandmarkBonesToIgnore);
	}

	// EffectorPairs: skip ReinitializeOnEdit effector indices, copy all mutable properties per-element
	static const TArray<FName> PairIndicesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FProximityEffectorPair, EffectorA),
		GET_MEMBER_NAME_CHECKED(FProximityEffectorPair, EffectorB),
		GET_MEMBER_NAME_CHECKED(FProximityEffectorPair, Label)};

	for (int32 i = 0; i < FMath::Min(EffectorPairs.Num(), NewSettings->EffectorPairs.Num()); ++i)
	{
		FIKRetargetOpBase::CopyStructProperties(
			FProximityEffectorPair::StaticStruct(),
			&NewSettings->EffectorPairs[i],
			&EffectorPairs[i],
			PairIndicesToIgnore);
	}

	// AttachPins: skip ReinitializeOnEdit bone refs, copy all mutable properties per-element
	static const TArray<FName> AttachPinBonesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FProximityAttachPin, SourceBone),
		GET_MEMBER_NAME_CHECKED(FProximityAttachPin, TargetBone),
		GET_MEMBER_NAME_CHECKED(FProximityAttachPin, Label),
		GET_MEMBER_NAME_CHECKED(FProximityAttachPin, bEffectorRelative)};

	for (int32 i = 0; i < FMath::Min(AttachPins.Num(), NewSettings->AttachPins.Num()); ++i)
	{
		FIKRetargetOpBase::CopyStructProperties(
			FProximityAttachPin::StaticStruct(),
			&NewSettings->AttachPins[i],
			&AttachPins[i],
			AttachPinBonesToIgnore);
	}
}

#if WITH_EDITOR
USkeleton* FIKRetargetProximityIKOpSettings::GetSkeleton(const FName InPropertyName)
{
	// FProximityEffectors array subprop
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityEffector, SourceBone)
		|| InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityEffector, SourceToeBone))
	{
		return const_cast<USkeleton*>(SourceSkeletonAsset);
	}
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityEffector, TargetBone))
	{
		return const_cast<USkeleton*>(TargetSkeletonAsset);
	}
	
	// FProximityPoleChain
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityPoleChain, SourcePoleBone))
	{
		return const_cast<USkeleton*>(SourceSkeletonAsset);
	}
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityPoleChain, TargetPoleBone))
	{
		return const_cast<USkeleton*>(TargetSkeletonAsset);
	}
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityPoleChain, TargetChainStartBone))
	{
		return const_cast<USkeleton*>(TargetSkeletonAsset);
	}
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityPoleChain, TargetChainEndBone))
	{
		return const_cast<USkeleton*>(TargetSkeletonAsset);
	}

	//// FProximityTrackingVolume
	//if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityTrackingVolume, SourceBone))
	//{
	//	return const_cast<USkeleton*>(SourceSkeletonAsset);
	//}
	//if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityTrackingVolume, TargetBone))
	//{
	//	return const_cast<USkeleton*>(TargetSkeletonAsset);
	//}

	//// FProximityLandmark
	//if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityLandmark, SourceBone))
	//{
	//	return const_cast<USkeleton*>(SourceSkeletonAsset);
	//}
	//if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityLandmark, TargetBone))
	//{
	//	return const_cast<USkeleton*>(TargetSkeletonAsset);
	//}
	//
	//// FProximityAttachPin
	//if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityAttachPin, SourceBone))
	//{
	//	return const_cast<USkeleton*>(SourceSkeletonAsset);
	//}
	//if (InPropertyName == GET_MEMBER_NAME_CHECKED(FProximityAttachPin, TargetBone))
	//{
	//	return const_cast<USkeleton*>(TargetSkeletonAsset);
	//}
	
	ensureMsgf(false, TEXT("ProximityIKOp unable to get skeleton for UI widget."));
	return nullptr;
}

#endif //WITH_EDITOR

// ---------------------------------------------------------------------------
// Op — boilerplate
// ---------------------------------------------------------------------------

FIKRetargetOpSettingsBase* FIKRetargetProximityIKOp::GetSettings()
{
	return &Settings;
}

const UScriptStruct* FIKRetargetProximityIKOp::GetSettingsType() const
{
	return FIKRetargetProximityIKOpSettings::StaticStruct();
}

const UScriptStruct* FIKRetargetProximityIKOp::GetType() const
{
	return FIKRetargetProximityIKOp::StaticStruct();
}

const UScriptStruct* FIKRetargetProximityIKOp::GetParentOpType() const
{
	return FIKRetargetRunIKRigOp::StaticStruct();
}

// ---------------------------------------------------------------------------
// Support math
// ---------------------------------------------------------------------------

FVector FIKRetargetProximityIKOp::ComputeSupportPoint(
	const FTransform& BoneTransform,
	const FRetargetVolumeShape& Volume,
	ERetargetVolumeShapeType ShapeType,
	const FVector& Direction)
{
	const FQuat VolumeRot = BoneTransform.GetRotation() * FQuat(Volume.LocalRotationOffset);
	const FVector Center = BoneTransform.TransformPosition(Volume.LocalCenterOffset);

	const FVector AxisX = VolumeRot.GetAxisX();
	const FVector AxisY = VolumeRot.GetAxisY();
	const FVector AxisZ = VolumeRot.GetAxisZ();

	const FVector Extents = Volume.HalfExtents + FVector(Volume.Padding);

	const double DotX = Direction | AxisX;
	const double DotY = Direction | AxisY;
	const double DotZ = Direction | AxisZ;

	if (ShapeType == ERetargetVolumeShapeType::HalfEllipsoid)
	{
		// Dome faces +Z local. Flat disc at Z=0.
		if (DotZ >= 0.0)
		{
			// Direction faces dome — standard ellipsoid support (guaranteed on dome half)
			const double TermX = Extents.X * DotX;
			const double TermY = Extents.Y * DotY;
			const double TermZ = Extents.Z * DotZ;
			const double SumSq = TermX * TermX + TermY * TermY + TermZ * TermZ;
			if (SumSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
			{
				const double InvHalfSpan = FMath::InvSqrt(SumSq);
				const FVector Gradient =
					AxisX * (Extents.X * TermX) +
					AxisY * (Extents.Y * TermY) +
					AxisZ * (Extents.Z * TermZ);
				return Center + Gradient * InvHalfSpan;
			}
			return Center;
		}
		else
		{
			// Direction faces flat side — support on equatorial disc (2D ellipse at Z=0)
			const double TermX = Extents.X * DotX;
			const double TermY = Extents.Y * DotY;
			const double SumSq = TermX * TermX + TermY * TermY;
			if (SumSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
			{
				const double InvLen = FMath::InvSqrt(SumSq);
				return Center +
					AxisX * (Extents.X * TermX * InvLen) +
					AxisY * (Extents.Y * TermY * InvLen);
			}
			return Center; // straight down → center of flat face
		}
	}
	else if (ShapeType == ERetargetVolumeShapeType::Ellipsoid)
	{
		const double TermX = Extents.X * DotX;
		const double TermY = Extents.Y * DotY;
		const double TermZ = Extents.Z * DotZ;
		const double SumSq = TermX * TermX + TermY * TermY + TermZ * TermZ;

		if (SumSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
		{
			const double InvHalfSpan = FMath::InvSqrt(SumSq);
			const FVector Gradient =
				AxisX * (Extents.X * TermX) +
				AxisY * (Extents.Y * TermY) +
				AxisZ * (Extents.Z * TermZ);
			return Center + Gradient * InvHalfSpan;
		}
		return Center;
	}
	else if (ShapeType == ERetargetVolumeShapeType::Capsule)
	{
		const double HalfLen = Extents.X;
		const double Radius = Extents.Y;
		const FVector ShiftedCenter = Center + AxisX * (HalfLen * (DotX >= 0.0 ? 1.0 : -1.0));
		return ShiftedCenter + Direction * Radius;
	}
	else if (ShapeType == ERetargetVolumeShapeType::Sphere)
	{
		const double Radius = FMath::Max3(Extents.X, Extents.Y, Extents.Z);
		return Center + Direction * Radius;
	}
	else if (ShapeType == ERetargetVolumeShapeType::Cylinder)
	{
		const double HalfH = Extents.X;
		const double Radius = Extents.Y;
		const FVector CapShift = AxisX * (HalfH * (DotX >= 0.0 ? 1.0 : -1.0));
		const FVector LateralDir = Direction - AxisX * DotX;
		const double LateralLen = LateralDir.Size();
		const FVector LateralPt = (LateralLen > UE_KINDA_SMALL_NUMBER)
			? (LateralDir / LateralLen) * Radius
			: FVector::ZeroVector;
		return Center + CapShift + LateralPt;
	}
	else // Box (default)
	{
		const FVector SupportOffset =
			AxisX * Extents.X * (DotX >= 0.0 ? 1.0 : -1.0) +
			AxisY * Extents.Y * (DotY >= 0.0 ? 1.0 : -1.0) +
			AxisZ * Extents.Z * (DotZ >= 0.0 ? 1.0 : -1.0);
		return Center + SupportOffset;
	}
}

double FIKRetargetProximityIKOp::ComputeVolumePairDistance(
	const FTransform& BoneTransformA,
	const FRetargetVolumeShape& VolumeA,
	ERetargetVolumeShapeType ShapeTypeA,
	const FTransform& BoneTransformB,
	const FRetargetVolumeShape& VolumeB,
	ERetargetVolumeShapeType ShapeTypeB)
{
	// Center-to-center 1-step GJK approximation
	const FVector CenterA = BoneTransformA.TransformPosition(VolumeA.LocalCenterOffset);
	const FVector CenterB = BoneTransformB.TransformPosition(VolumeB.LocalCenterOffset);

	FVector Dir = CenterB - CenterA;
	const double CenterDist = Dir.Size();
	if (CenterDist < UE_KINDA_SMALL_NUMBER)
	{
		return 0.0; // overlapping centers
	}
	Dir /= CenterDist;

	// Support point on A toward B, support point on B toward A
	const FVector PointA = ComputeSupportPoint(BoneTransformA, VolumeA, ShapeTypeA, Dir);
	const FVector PointB = ComputeSupportPoint(BoneTransformB, VolumeB, ShapeTypeB, -Dir);

	// Signed distance: positive = gap, negative = overlap
	return (PointB - PointA) | Dir;
}

void FIKRetargetProximityIKOp::ComputeVolumeSurfacePoints(
	const FTransform& BoneTransformA,
	const FRetargetVolumeShape& VolumeA,
	ERetargetVolumeShapeType ShapeTypeA,
	const FTransform& BoneTransformB,
	const FRetargetVolumeShape& VolumeB,
	ERetargetVolumeShapeType ShapeTypeB,
	FVector& OutSurfaceA,
	FVector& OutSurfaceB,
	FVector& OutDirection,
	double& OutSignedDistance)
{
	const FVector CenterA = BoneTransformA.TransformPosition(VolumeA.LocalCenterOffset);
	const FVector CenterB = BoneTransformB.TransformPosition(VolumeB.LocalCenterOffset);

	FVector Dir = CenterB - CenterA;
	const double CenterDist = Dir.Size();
	if (CenterDist < UE_KINDA_SMALL_NUMBER)
	{
		OutSurfaceA = CenterA;
		OutSurfaceB = CenterB;
		OutDirection = FVector::ForwardVector;
		OutSignedDistance = 0.0;
		return;
	}
	Dir /= CenterDist;

	OutDirection = Dir;
	OutSurfaceA = ComputeSupportPoint(BoneTransformA, VolumeA, ShapeTypeA, Dir);
	OutSurfaceB = ComputeSupportPoint(BoneTransformB, VolumeB, ShapeTypeB, -Dir);
	OutSignedDistance = (OutSurfaceB - OutSurfaceA) | Dir;
}

// ---------------------------------------------------------------------------
// Cached-transform variants (skip quat/transform decomposition)
// ---------------------------------------------------------------------------

FVector FIKRetargetProximityIKOp::ComputeSupportPointCached(
	const FCachedVolumeTransform& Vol,
	const FVector& Direction)
{
	const double DotX = Direction | Vol.AxisX;
	const double DotY = Direction | Vol.AxisY;
	const double DotZ = Direction | Vol.AxisZ;

	if (Vol.ShapeType == ERetargetVolumeShapeType::HalfEllipsoid)
	{
		// Dome faces +Z local. Flat disc at Z=0.
		if (DotZ >= 0.0)
		{
			// Direction faces dome — standard ellipsoid support (guaranteed on dome half)
			const double TermX = Vol.Extents.X * DotX;
			const double TermY = Vol.Extents.Y * DotY;
			const double TermZ = Vol.Extents.Z * DotZ;
			const double SumSq = TermX * TermX + TermY * TermY + TermZ * TermZ;
			if (SumSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
			{
				const double InvHalfSpan = FMath::InvSqrt(SumSq);
				const FVector Gradient =
					Vol.AxisX * (Vol.Extents.X * TermX) +
					Vol.AxisY * (Vol.Extents.Y * TermY) +
					Vol.AxisZ * (Vol.Extents.Z * TermZ);
				return Vol.Center + Gradient * InvHalfSpan;
			}
			return Vol.Center;
		}
		else
		{
			// Direction faces flat side — support on equatorial disc (2D ellipse at Z=0)
			const double TermX = Vol.Extents.X * DotX;
			const double TermY = Vol.Extents.Y * DotY;
			const double SumSq = TermX * TermX + TermY * TermY;
			if (SumSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
			{
				const double InvLen = FMath::InvSqrt(SumSq);
				return Vol.Center +
					Vol.AxisX * (Vol.Extents.X * TermX * InvLen) +
					Vol.AxisY * (Vol.Extents.Y * TermY * InvLen);
			}
			return Vol.Center; // straight down → center of flat face
		}
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Ellipsoid)
	{
		const double TermX = Vol.Extents.X * DotX;
		const double TermY = Vol.Extents.Y * DotY;
		const double TermZ = Vol.Extents.Z * DotZ;
		const double SumSq = TermX * TermX + TermY * TermY + TermZ * TermZ;

		if (SumSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
		{
			const double InvHalfSpan = FMath::InvSqrt(SumSq);
			const FVector Gradient =
				Vol.AxisX * (Vol.Extents.X * TermX) +
				Vol.AxisY * (Vol.Extents.Y * TermY) +
				Vol.AxisZ * (Vol.Extents.Z * TermZ);
			return Vol.Center + Gradient * InvHalfSpan;
		}
		return Vol.Center;
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Capsule)
	{
		const double HalfLen = Vol.Extents.X;
		const double Radius = Vol.Extents.Y;
		const FVector ShiftedCenter = Vol.Center + Vol.AxisX * (HalfLen * (DotX >= 0.0 ? 1.0 : -1.0));
		return ShiftedCenter + Direction * Radius;
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Sphere)
	{
		const double Radius = FMath::Max3(Vol.Extents.X, Vol.Extents.Y, Vol.Extents.Z);
		return Vol.Center + Direction * Radius;
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Cylinder)
	{
		const double HalfH = Vol.Extents.X;
		const double Radius = Vol.Extents.Y;
		const FVector CapShift = Vol.AxisX * (HalfH * (DotX >= 0.0 ? 1.0 : -1.0));
		const FVector LateralDir = Direction - Vol.AxisX * DotX;
		const double LateralLen = LateralDir.Size();
		const FVector LateralPt = (LateralLen > UE_KINDA_SMALL_NUMBER)
			? (LateralDir / LateralLen) * Radius
			: FVector::ZeroVector;
		return Vol.Center + CapShift + LateralPt;
	}
	else // Box (default)
	{
		const FVector SupportOffset =
			Vol.AxisX * Vol.Extents.X * (DotX >= 0.0 ? 1.0 : -1.0) +
			Vol.AxisY * Vol.Extents.Y * (DotY >= 0.0 ? 1.0 : -1.0) +
			Vol.AxisZ * Vol.Extents.Z * (DotZ >= 0.0 ? 1.0 : -1.0);
		return Vol.Center + SupportOffset;
	}
}

double FIKRetargetProximityIKOp::NearestSurfaceClearance(
	const FCachedVolumeTransform& Vol,
	const FVector& Point,
	FVector& OutPushDir)
{
	// Transform to volume local space
	const FVector Delta = Point - Vol.Center;
	FVector Local;
	Local.X = Delta | Vol.AxisX;
	Local.Y = Delta | Vol.AxisY;
	Local.Z = Delta | Vol.AxisZ;

	auto LocalDirToWorld = [&](const FVector& L) -> FVector
	{
		FVector W = Vol.AxisX * L.X + Vol.AxisY * L.Y + Vol.AxisZ * L.Z;
		W.Normalize();
		return W;
	};

	if (Vol.ShapeType == ERetargetVolumeShapeType::Sphere)
	{
		const double Radius = FMath::Max3(Vol.Extents.X, Vol.Extents.Y, Vol.Extents.Z);
		const double Dist = Delta.Size();
		if (Dist <= UE_KINDA_SMALL_NUMBER)
		{
			OutPushDir = Vol.AxisX;
			return -Radius;
		}
		OutPushDir = Delta / Dist;
		return Dist - Radius; // positive outside, negative inside
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::HalfEllipsoid)
	{
		// Dome: Z >= 0 half of ellipsoid. Flat disc at Z = 0.
		const double Ex = Vol.Extents.X;
		const double Ey = Vol.Extents.Y;
		const double Ez = Vol.Extents.Z;

		if (Local.Z < 0.0)
		{
			// Point below flat face — outside the half-ellipsoid.
			const double EllipseCheckX = (Ex > UE_KINDA_SMALL_NUMBER) ? Local.X / Ex : 0.0;
			const double EllipseCheckY = (Ey > UE_KINDA_SMALL_NUMBER) ? Local.Y / Ey : 0.0;
			const double EllipseR2 = EllipseCheckX * EllipseCheckX + EllipseCheckY * EllipseCheckY;

			if (EllipseR2 <= 1.0)
			{
				// Directly below the disc — push straight up
				OutPushDir = LocalDirToWorld(FVector(0, 0, 1));
				return -Local.Z; // positive (outside)
			}
			else
			{
				// Outside disc laterally — nearest point on ellipse rim at Z=0
				// Map to unit circle, normalize, scale back to ellipse surface
				const double EllipseR = FMath::Sqrt(EllipseR2);
				const FVector RimSurf((EllipseCheckX / EllipseR) * Ex, (EllipseCheckY / EllipseR) * Ey, 0.0);
				const FVector ToPoint = Local - RimSurf;
				const double Dist = ToPoint.Size();
				OutPushDir = (Dist > UE_KINDA_SMALL_NUMBER) ? LocalDirToWorld(ToPoint / Dist) : LocalDirToWorld(FVector(0, 0, 1));
				return Dist; // positive (outside)
			}
		}
		else
		{
			// Point in dome half-space (Z >= 0) — use ellipsoid clearance
			const FVector Scaled(
				(Ex > UE_KINDA_SMALL_NUMBER) ? Local.X / Ex : 0.0,
				(Ey > UE_KINDA_SMALL_NUMBER) ? Local.Y / Ey : 0.0,
				(Ez > UE_KINDA_SMALL_NUMBER) ? Local.Z / Ez : 0.0);
			const double ScaledLen = Scaled.Size();
			if (ScaledLen <= UE_KINDA_SMALL_NUMBER)
			{
				// At center — push toward flat face (closest surface from center)
				OutPushDir = LocalDirToWorld(FVector(0, 0, -1));
				return -FMath::Min3(Ex, Ey, Ez);
			}
			const FVector UnitPt = Scaled / ScaledLen;
			// Dome surface point: if Z >= 0 use it, else clamp to equator rim
			FVector SurfLocal;
			if (UnitPt.Z >= 0.0)
			{
				SurfLocal = FVector(UnitPt.X * Ex, UnitPt.Y * Ey, UnitPt.Z * Ez);
			}
			else
			{
				// Nearest point on the equator rim (2D ellipse at Z=0)
				const double RimLen = FMath::Sqrt(UnitPt.X * UnitPt.X + UnitPt.Y * UnitPt.Y);
				if (RimLen > UE_KINDA_SMALL_NUMBER)
				{
					SurfLocal = FVector((UnitPt.X / RimLen) * Ex, (UnitPt.Y / RimLen) * Ey, 0.0);
				}
				else
				{
					SurfLocal = FVector(Ex, 0.0, 0.0);
				}
			}

			// Also check flat face distance (Local.Z) — may be closer than dome
			const double DomeDist = FVector::Dist(Local, SurfLocal);
			const double FlatDist = Local.Z; // distance to Z=0 plane

			// Inside check: point is inside if inside full ellipsoid AND above flat face
			const bool bInsideEllipsoid = (ScaledLen < 1.0);
			const bool bInside = bInsideEllipsoid && Local.Z >= 0.0;

			if (bInside && FlatDist < DomeDist)
			{
				// Flat face is closer — push down through it
				OutPushDir = LocalDirToWorld(FVector(0, 0, -1));
				return -FlatDist; // negative (inside)
			}

			// Dome surface is closer (or outside)
			const FVector NormalLocal(
				(Ex > UE_KINDA_SMALL_NUMBER) ? SurfLocal.X / (Ex * Ex) : 0.0,
				(Ey > UE_KINDA_SMALL_NUMBER) ? SurfLocal.Y / (Ey * Ey) : 0.0,
				(Ez > UE_KINDA_SMALL_NUMBER) ? SurfLocal.Z / (Ez * Ez) : 0.0);
			const double NormLen = NormalLocal.Size();
			const FVector PushLocal = (NormLen > UE_KINDA_SMALL_NUMBER) ? NormalLocal / NormLen : FVector(0, 0, 1);
			OutPushDir = LocalDirToWorld(PushLocal);
			return bInside ? -DomeDist : DomeDist;
		}
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Ellipsoid)
	{
		// Scale to unit-sphere space, normalize, scale back.
		const FVector Scaled(
			(Vol.Extents.X > UE_KINDA_SMALL_NUMBER) ? Local.X / Vol.Extents.X : 0.0,
			(Vol.Extents.Y > UE_KINDA_SMALL_NUMBER) ? Local.Y / Vol.Extents.Y : 0.0,
			(Vol.Extents.Z > UE_KINDA_SMALL_NUMBER) ? Local.Z / Vol.Extents.Z : 0.0);
		const double ScaledLen = Scaled.Size();
		if (ScaledLen <= UE_KINDA_SMALL_NUMBER)
		{
			OutPushDir = Vol.AxisX;
			return -Vol.Extents.X;
		}
		const FVector UnitPt = Scaled / ScaledLen;
		const FVector SurfLocal(UnitPt.X * Vol.Extents.X, UnitPt.Y * Vol.Extents.Y, UnitPt.Z * Vol.Extents.Z);
		// Outward normal at surface point: gradient of x²/a² + y²/b² + z²/c² = 1
		const FVector NormalLocal(
			(Vol.Extents.X > UE_KINDA_SMALL_NUMBER) ? SurfLocal.X / (Vol.Extents.X * Vol.Extents.X) : 0.0,
			(Vol.Extents.Y > UE_KINDA_SMALL_NUMBER) ? SurfLocal.Y / (Vol.Extents.Y * Vol.Extents.Y) : 0.0,
			(Vol.Extents.Z > UE_KINDA_SMALL_NUMBER) ? SurfLocal.Z / (Vol.Extents.Z * Vol.Extents.Z) : 0.0);
		const double NormLen = NormalLocal.Size();
		const FVector PushLocal = (NormLen > UE_KINDA_SMALL_NUMBER) ? NormalLocal / NormLen : FVector(1, 0, 0);
		OutPushDir = LocalDirToWorld(PushLocal);
		const double SurfDist = FVector::Dist(Local, SurfLocal);
		return (ScaledLen >= 1.0) ? SurfDist : -SurfDist; // sign by inside/outside
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Capsule)
	{
		// Capsule: cylinder + hemisphere caps along AxisX.
		// X = half-length of cylindrical segment, Y = radius.
		const double HalfLen = Vol.Extents.X;
		const double Radius = Vol.Extents.Y;

		// Nearest point on capsule axis (clamp X to cylinder segment)
		const double ClampedX = FMath::Clamp(Local.X, -HalfLen, HalfLen);
		const FVector ToPoint(Local.X - ClampedX, Local.Y, Local.Z);
		const double Dist = ToPoint.Size();
		if (Dist <= UE_KINDA_SMALL_NUMBER)
		{
			OutPushDir = Vol.AxisY; // on axis — arbitrary radial push
			return -Radius;
		}
		const FVector PushLocal = ToPoint / Dist;
		OutPushDir = LocalDirToWorld(PushLocal);
		return Dist - Radius; // positive outside, negative inside
	}
	else if (Vol.ShapeType == ERetargetVolumeShapeType::Cylinder)
	{
		// Cylinder: flat caps along AxisX.
		// X = half-height, Y = radius.
		const double HalfH = Vol.Extents.X;
		const double Radius = Vol.Extents.Y;

		// Radial distance from axis (YZ plane)
		const double RadialDist = FMath::Sqrt(Local.Y * Local.Y + Local.Z * Local.Z);
		const bool bInsideRadial = (RadialDist < Radius);
		const bool bInsideAxial = (FMath::Abs(Local.X) < HalfH);

		if (bInsideRadial && bInsideAxial)
		{
			// Inside: find nearest surface (cap vs barrel)
			const double ToRadial = Radius - RadialDist;
			const double ToCap = HalfH - FMath::Abs(Local.X);
			if (ToCap < ToRadial)
			{
				// Closer to a cap
				const double Sign = (Local.X >= 0.0) ? 1.0 : -1.0;
				OutPushDir = Vol.AxisX * Sign;
				return -ToCap;
			}
			else
			{
				// Closer to barrel
				if (RadialDist > UE_KINDA_SMALL_NUMBER)
				{
					const FVector PushLocal(0.0, Local.Y / RadialDist, Local.Z / RadialDist);
					OutPushDir = LocalDirToWorld(PushLocal);
				}
				else
				{
					OutPushDir = Vol.AxisY;
				}
				return -ToRadial;
			}
		}
		else
		{
			// Outside: clamp to cylinder surface
			const double ClampedX = FMath::Clamp(Local.X, -HalfH, HalfH);
			double ClampedY = Local.Y, ClampedZ = Local.Z;
			if (RadialDist > Radius && RadialDist > UE_KINDA_SMALL_NUMBER)
			{
				ClampedY = Local.Y * Radius / RadialDist;
				ClampedZ = Local.Z * Radius / RadialDist;
			}
			const FVector Diff(Local.X - ClampedX, Local.Y - ClampedY, Local.Z - ClampedZ);
			const double Dist = Diff.Size();
			if (Dist > UE_KINDA_SMALL_NUMBER)
			{
				OutPushDir = LocalDirToWorld(Diff / Dist);
			}
			else
			{
				OutPushDir = Vol.AxisX;
			}
			return Dist;
		}
	}
	else // Box (default)
	{
		FVector Clamped;
		Clamped.X = FMath::Clamp(Local.X, -Vol.Extents.X, Vol.Extents.X);
		Clamped.Y = FMath::Clamp(Local.Y, -Vol.Extents.Y, Vol.Extents.Y);
		Clamped.Z = FMath::Clamp(Local.Z, -Vol.Extents.Z, Vol.Extents.Z);

		// Check if point is inside the box
		const FVector Diff = Local - Clamped;
		const bool bInside = Diff.SizeSquared() < UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER;

		if (bInside)
		{
			// Find nearest face and use its outward normal as push direction
			double MinFaceDist = MAX_dbl;
			int32 NearestAxis = 0;
			double NearestSign = 1.0;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const double ToPos = Vol.Extents[Axis] - Local[Axis];
				const double ToNeg = Local[Axis] + Vol.Extents[Axis];
				if (ToPos < MinFaceDist) { MinFaceDist = ToPos; NearestAxis = Axis; NearestSign = 1.0; }
				if (ToNeg < MinFaceDist) { MinFaceDist = ToNeg; NearestAxis = Axis; NearestSign = -1.0; }
			}
			const FVector* Axes[3] = { &Vol.AxisX, &Vol.AxisY, &Vol.AxisZ };
			OutPushDir = *Axes[NearestAxis] * NearestSign;
			return -MinFaceDist; // negative: inside the box by this amount
		}
		else
		{
			// Outside: push from nearest surface point toward query point
			const double Dist = Diff.Size();
			const FVector PushLocal = Diff / Dist;
			OutPushDir = LocalDirToWorld(PushLocal);
			return Dist; // positive: outside the box
		}
	}
}

double FIKRetargetProximityIKOp::ComputeVolumePairDistanceCached(
	const FCachedVolumeTransform& A,
	const FCachedVolumeTransform& B)
{
	FVector Dir = B.Center - A.Center;
	const double CenterDist = Dir.Size();
	if (CenterDist < UE_KINDA_SMALL_NUMBER)
	{
		return 0.0;
	}
	Dir /= CenterDist;

	const FVector PointA = ComputeSupportPointCached(A, Dir);
	const FVector PointB = ComputeSupportPointCached(B, -Dir);
	return (PointB - PointA) | Dir;
}

void FIKRetargetProximityIKOp::ComputeVolumeSurfacePointsCached(
	const FCachedVolumeTransform& A,
	const FCachedVolumeTransform& B,
	FVector& OutSurfaceA,
	FVector& OutSurfaceB,
	FVector& OutDirection,
	double& OutSignedDistance)
{
	FVector Dir = B.Center - A.Center;
	const double CenterDist = Dir.Size();
	if (CenterDist < UE_KINDA_SMALL_NUMBER)
	{
		OutSurfaceA = A.Center;
		OutSurfaceB = B.Center;
		OutDirection = FVector::ForwardVector;
		OutSignedDistance = 0.0;
		return;
	}
	Dir /= CenterDist;

	OutDirection = Dir;
	OutSurfaceA = ComputeSupportPointCached(A, Dir);
	OutSurfaceB = ComputeSupportPointCached(B, -Dir);
	OutSignedDistance = (OutSurfaceB - OutSurfaceA) | Dir;
}


// ---------------------------------------------------------------------------
// Weapon scale auto-pivot: blend from attach bone toward hand midpoint based
// on how far the attach bone is from its OWN hand (the main hand whose
// skeleton chain the weapon bone belongs to). Replaces the old manual
// EWeaponScalePivot enum.
//
// Metric: Dist(AttachBone, MainHand) / GripSpan
//   Bat/chain whip (attach at own hand):   ratio ≈ 0   → pivot at attach bone
//   Sword/rifle (attach between hands):    ratio ≈ 0.5 → pivot at attach bone
//   Bow (attach near off-hand, far from    ratio ≈ 1   → pivot at hand midpoint
//        own hand despite being close to
//        the other hand)
// ---------------------------------------------------------------------------

static FVector ComputeAutoPivot(
	const FVector& AttachPos, const FVector& MainHandPos,
	const FVector& HandA, const FVector& HandB)
{
	const FVector HandMid = (HandA + HandB) * 0.5;
	const double GripSpan = FVector::Dist(HandA, HandB);
	if (GripSpan <= UE_KINDA_SMALL_NUMBER) { return AttachPos; }
	const double MainHandDist = FVector::Dist(AttachPos, MainHandPos) / GripSpan;
	const double t = FMath::Clamp((MainHandDist - 0.3) / 0.5, 0.0, 1.0);
	const double Alpha = SmoothStep01(t); // smoothstep
	return FMath::Lerp(AttachPos, HandMid, Alpha);
}

// ---------------------------------------------------------------------------
// Op — Initialize
// ---------------------------------------------------------------------------

bool FIKRetargetProximityIKOp::Initialize(
	const FIKRetargetProcessor& InProcessor,
	const FRetargetSkeleton& InSourceSkeleton,
	const FTargetSkeleton& InTargetSkeleton,
	const FIKRetargetOpBase* InParentOp,
	FIKRigLogger& InLog)
{
	bIsInitialized = false;

	// Migrate deprecated properties in EffectorPairs.
	for (FProximityEffectorPair& Pair : Settings.EffectorPairs)
	{
		// VectorMode::Local → AimAxisDirection::None (old assets default PlusX, never used)
		if (Pair.VectorMode == EPairVectorMode::Local && Pair.AimAxisDirection != EAimAxisDirection::None)
		{
			Pair.AimAxisDirection = EAimAxisDirection::None;
		}
		// PairActivationDistance → PairRange (old assets store in PairActivationDistance)
		if (Pair.PairActivationDistance > 0.0 && Pair.PairRange <= 0.0)
		{
			Pair.PairRange = Pair.PairActivationDistance;
		}
		// SingleHanded → TwoHanded (mode removed — pistols use TwoHanded)
		if (Pair.WeaponMode == EWeaponMode::SingleHanded)
		{
			Pair.WeaponMode = EWeaponMode::TwoHanded;
		}
	}

	// CorrectionMode removed — force DirectionAndDistance for old assets
	Settings.CorrectionMode = EProximityCorrectionMode::DirectionAndDistance;

	ParentRunIKRigOp = reinterpret_cast<const FIKRetargetRunIKRigOp*>(InParentOp);
	if (!ParentRunIKRigOp)
	{
		InLog.LogWarning(LOCTEXT("NoParentRunIKRig", "Proximity IK Op: must be a child of a Run IK Rig op."));
		return false;
	}

	const TArray<FTransform>& SrcRetargetPose = InSourceSkeleton.RetargetPoses.GetGlobalRetargetPose();
	const TArray<FTransform>& TgtRetargetPose = InTargetSkeleton.RetargetPoses.GetGlobalRetargetPose();
	const FRetargeterBoneChains& BoneChains = InProcessor.GetBoneChains();

	// Resolve per-item bone indices (for debug draw even without pairs)
	EffectorBoneIndices.SetNum(Settings.Effectors.Num());
	for (int32 i = 0; i < Settings.Effectors.Num(); ++i)
	{
		const FProximityEffector& Eff = Settings.Effectors[i];
		EffectorBoneIndices[i] = TPair<int32, int32>(
			InSourceSkeleton.FindBoneIndexByName(Eff.SourceBone.BoneName),
			InTargetSkeleton.FindBoneIndexByName(Eff.TargetBone.BoneName));
	}
	TrackingVolumeBoneIndices.SetNum(Settings.TrackingVolumes.Num());
	for (int32 i = 0; i < Settings.TrackingVolumes.Num(); ++i)
	{
		const FProximityTrackingVolume& Vol = Settings.TrackingVolumes[i];
		TrackingVolumeBoneIndices[i] = TPair<int32, int32>(
			InSourceSkeleton.FindBoneIndexByName(Vol.SourceBone.BoneName),
			InTargetSkeleton.FindBoneIndexByName(Vol.TargetBone.BoneName));
	}

	// Per-effector IK chain cache (used by landmarks to avoid linear search)
	EffectorChainInfos.SetNum(Settings.Effectors.Num());

	// Build flattened pair states: each enabled effector x each enabled tracking volume
	PairStates.Reset();

	for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
	{
		const FProximityEffector& Eff = Settings.Effectors[EffIdx];
		if (!Eff.bEnabled)
		{
			continue;
		}

		const int32 SrcEffBoneIdx = InSourceSkeleton.FindBoneIndexByName(Eff.SourceBone.BoneName);
		const int32 TgtEffBoneIdx = InTargetSkeleton.FindBoneIndexByName(Eff.TargetBone.BoneName);
		if (SrcEffBoneIdx == INDEX_NONE || TgtEffBoneIdx == INDEX_NONE)
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("EffectorBoneNotFound", "Proximity IK Op: effector bone not found for effector {0}."),
				FText::AsNumber(EffIdx)));
			continue;
		}

		// find IK chain info for feasibility clamping (chain whose end bone matches this effector)
		double ChainLength = 0.0;
		int32 ChainRootIdx = INDEX_NONE;
		if (ParentRunIKRigOp->Settings.IKRigAsset)
		{
			const TArray<FResolvedBoneChain>* TargetChains = BoneChains.GetResolvedBoneChains(
				ERetargetSourceOrTarget::Target, ParentRunIKRigOp->Settings.IKRigAsset);
			if (TargetChains)
			{
				for (const FResolvedBoneChain& Chain : *TargetChains)
				{
					if (Chain.BoneIndices.Num() > 0 && Chain.BoneIndices.Last() == TgtEffBoneIdx)
					{
						ChainLength = Chain.InitialChainLength;
						ChainRootIdx = Chain.ChainParentBoneIndex;
						// Cache chain bone indices for same-chain volume filtering
						EffectorChainInfos[EffIdx].ChainBoneIndices.Reset();
						if (Chain.ChainParentBoneIndex != INDEX_NONE)
						{
							EffectorChainInfos[EffIdx].ChainBoneIndices.Add(Chain.ChainParentBoneIndex);
						}
						EffectorChainInfos[EffIdx].ChainBoneIndices.Append(Chain.BoneIndices);
						break;
					}
				}
			}
		}

		// Cache per-effector chain info for feasibility + same-chain volume filtering
		FEffectorChainInfo& ECI = EffectorChainInfos[EffIdx];
		ECI.ChainLength = ChainLength;
		ECI.ChainRootIdx = ChainRootIdx;
		// ChainBoneIndices already populated above when matching chain was found

		// Source chain info for source-aware reachability compensation
		if (ChainRootIdx != INDEX_NONE && SrcEffBoneIdx != INDEX_NONE
			&& ChainRootIdx < InTargetSkeleton.BoneNames.Num())
		{
			const FName RootBoneName = InTargetSkeleton.BoneNames[ChainRootIdx];
			const int32 SrcRootIdx = InSourceSkeleton.FindBoneIndexByName(RootBoneName);
			ECI.SrcChainRootIdx = SrcRootIdx;
			if (SrcRootIdx != INDEX_NONE)
			{
				// Walk source from effector up to root, summing segment lengths
				double SrcLen = 0.0;
				int32 Current = SrcEffBoneIdx;
				while (Current != SrcRootIdx && Current != INDEX_NONE)
				{
					const int32 Parent = InSourceSkeleton.ParentIndices[Current];
					if (Parent != INDEX_NONE)
					{
						SrcLen += FVector::Dist(
							SrcRetargetPose[Current].GetLocation(),
							SrcRetargetPose[Parent].GetLocation());
					}
					Current = Parent;
				}
				ECI.SrcChainLength = SrcLen;
			}
		}

		for (int32 VolIdx = 0; VolIdx < Settings.TrackingVolumes.Num(); ++VolIdx)
		{
			const FProximityTrackingVolume& Vol = Settings.TrackingVolumes[VolIdx];
			if (!Vol.bEnabled)
			{
				continue;
			}

			const int32 SrcVolBoneIdx = InSourceSkeleton.FindBoneIndexByName(Vol.SourceBone.BoneName);
			const int32 TgtVolBoneIdx = InTargetSkeleton.FindBoneIndexByName(Vol.TargetBone.BoneName);
			if (SrcVolBoneIdx == INDEX_NONE || TgtVolBoneIdx == INDEX_NONE)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("VolumeBoneNotFound", "Proximity IK Op: tracking volume bone not found for volume {0}."),
					FText::AsNumber(VolIdx)));
				continue;
			}

			// Skip volumes on the same IK chain as this effector (hand vs own arm = always short, always wrong)
			if (ECI.ChainBoneIndices.Contains(TgtVolBoneIdx))
			{
				continue;
			}

			// Tag peer-grounded pairs: Grounded effector vs another Grounded effector's chain.
			// Planted feet should ignore each other's leg volumes — overlap from big
			// target feet is a proportion artifact, not a real collision to correct.
			bool bPeerGrounded = false;
			if (Eff.Category == EEffectorCategory::Grounded)
			{
				for (int32 OtherEff = 0; OtherEff < Settings.Effectors.Num(); ++OtherEff)
				{
					if (OtherEff == EffIdx) continue;
					if (Settings.Effectors[OtherEff].Category != EEffectorCategory::Grounded) continue;
					if (EffectorChainInfos[OtherEff].ChainBoneIndices.Contains(TgtVolBoneIdx))
					{
						bPeerGrounded = true;
						break;
					}
				}
			}

			FProximityPairState& State = PairStates.AddDefaulted_GetRef();
			State.EffectorIdx = EffIdx;
			State.VolumeIdx = VolIdx;
			State.SrcEffectorBoneIdx = SrcEffBoneIdx;
			State.SrcVolumeBoneIdx = SrcVolBoneIdx;
			State.TgtEffectorBoneIdx = TgtEffBoneIdx;
			State.TgtVolumeBoneIdx = TgtVolBoneIdx;
			State.IKChainLength = ChainLength;
			State.IKChainRootIdx = ChainRootIdx;
			State.bPeerGrounded = bPeerGrounded;

			// compute RestProportionScale + RestDistanceRatio from retarget poses
			{
				const FTransform& SrcAnchorTfm = SrcRetargetPose[SrcVolBoneIdx];
				const FTransform& TgtAnchorTfm = TgtRetargetPose[TgtVolBoneIdx];

				const FVector SrcRelPos = SrcAnchorTfm.InverseTransformPosition(SrcRetargetPose[SrcEffBoneIdx].GetLocation());
				const FVector TgtRelPos = TgtAnchorTfm.InverseTransformPosition(TgtRetargetPose[TgtEffBoneIdx].GetLocation());

				constexpr double kMaxScale = 5.0; // clamp to prevent extreme amplification
				auto SafeDiv = [kMaxScale](double A, double B) -> double
				{
					if (FMath::Abs(B) < UE_KINDA_SMALL_NUMBER)
					{
						return 1.0;
					}
					return FMath::Clamp(A / B, -kMaxScale, kMaxScale);
				};
				State.RestProportionScale = FVector(
					SafeDiv(TgtRelPos.X, SrcRelPos.X),
					SafeDiv(TgtRelPos.Y, SrcRelPos.Y),
					SafeDiv(TgtRelPos.Z, SrcRelPos.Z));
				State.AvgProportionScale = (FMath::Abs(State.RestProportionScale.X)
					+ FMath::Abs(State.RestProportionScale.Y)
					+ FMath::Abs(State.RestProportionScale.Z)) / 3.0;

				// Rest-pose surface-to-surface distance ratio: compute using the same
				// OBB support-point geometry that D&D/SDM use at runtime, so the ratio
				// exactly cancels the rest-pose correction to zero.
				{
					const FCachedVolumeTransform SrcEffVol = BuildTempVolume(
						SrcRetargetPose[SrcEffBoneIdx], Eff.SourceVolume, Eff.ShapeType);
					const FCachedVolumeTransform SrcVolVol = BuildTempVolume(
						SrcRetargetPose[SrcVolBoneIdx], Vol.SourceVolume, Vol.ShapeType);
					const double SrcSurfDist = ComputeVolumePairDistanceCached(SrcEffVol, SrcVolVol);

					const FCachedVolumeTransform TgtEffVol = BuildTempVolume(
						TgtRetargetPose[TgtEffBoneIdx], Eff.TargetVolume, Eff.ShapeType);
					const FCachedVolumeTransform TgtVolVol = BuildTempVolume(
						TgtRetargetPose[TgtVolBoneIdx], Vol.TargetVolume, Vol.ShapeType);
					const double TgtSurfDist = ComputeVolumePairDistanceCached(TgtEffVol, TgtVolVol);

					State.RestDistanceRatio = (SrcSurfDist > 1.0) // P19: 1cm min avoids near-zero denominator (.bak133.1)
						? FMath::Clamp(TgtSurfDist / SrcSurfDist, 0.2, kMaxScale)
						: 1.0;

					// Rest-pose calibration: replicate the runtime D&D formula
					// with retarget pose volumes. The error between D&D's ideal and
					// the actual target rest position is stored as RestCorrection.
					{
						const FVector SrcDirVec = SrcEffVol.Center - SrcVolVol.Center;
						const double SrcDirLen = SrcDirVec.Size();
						if (SrcDirLen > 1.0 && SrcSurfDist > 1.0) // P19: stable denominators (.bak133.1)
						{
							const FVector SrcDirNorm = SrcDirVec / SrcDirLen;

							const FQuat SrcBoneRot = SrcRetargetPose[SrcVolBoneIdx].GetRotation();
							const FQuat TgtBoneRot = TgtRetargetPose[TgtVolBoneIdx].GetRotation();
							const FQuat DeltaRot = TgtBoneRot * SrcBoneRot.Inverse();
							const FVector TgtWorldDir = DeltaRot.RotateVector(SrcDirNorm).GetSafeNormal();

							const FVector TgtVolSurface = ComputeSupportPointCached(TgtVolVol, TgtWorldDir);
							const FVector IdealSurfacePos = TgtVolSurface
								+ TgtWorldDir * SrcSurfDist * State.RestDistanceRatio;

							const FVector TgtEffBonePos = TgtRetargetPose[TgtEffBoneIdx].GetLocation();
							const FVector NearSurfRelBone = ComputeSupportPointCached(TgtEffVol, -TgtWorldDir)
								- TgtEffBonePos;
							const FVector RestIdealPos = IdealSurfacePos - NearSurfRelBone;

							State.RestCorrection = TgtEffBonePos - RestIdealPos;

							// Center-to-center ratio + correction for Grounded (shape-independent DnD).
							// SrcDirLen IS the center-to-center distance (SrcEffVol.Center - SrcVolVol.Center).
							if (Eff.Category == EEffectorCategory::Grounded)
							{
								const double TgtCenterDist = FVector::Dist(TgtEffVol.Center, TgtVolVol.Center);
								State.RestCenterDistRatio = FMath::Clamp(TgtCenterDist / SrcDirLen, 0.2, kMaxScale);

								const FVector IdealCenterPos = TgtVolVol.Center
									+ TgtWorldDir * SrcDirLen * State.RestCenterDistRatio;
								State.RestCenterCorrection = TgtEffBonePos - IdealCenterPos;
									State.RestCenterTgtWorldDir = TgtWorldDir;
							}
						}
					}
				}
			}

		}
	}

	// Compute per-effector average proportion scale (for scale-independent DistanceThreshold)
	{
		const int32 NumEff = Settings.Effectors.Num();
		TArray<double, TInlineAllocator<8>> ScaleSum;
		TArray<int32, TInlineAllocator<8>> ScaleCount;
		TArray<FVector, TInlineAllocator<8>> VecScaleSum;
		ScaleSum.Init(0.0, NumEff);
		ScaleCount.Init(0, NumEff);
		VecScaleSum.Init(FVector::ZeroVector, NumEff);
		for (const FProximityPairState& State : PairStates)
		{
			ScaleSum[State.EffectorIdx] += State.AvgProportionScale;
			VecScaleSum[State.EffectorIdx] += State.RestProportionScale.GetAbs();
			ScaleCount[State.EffectorIdx]++;
		}
		for (int32 i = 0; i < NumEff; ++i)
		{
			EffectorChainInfos[i].AvgProportionScale = (ScaleCount[i] > 0)
				? ScaleSum[i] / ScaleCount[i]
				: 1.0;
			EffectorChainInfos[i].AvgRestProportionScale = (ScaleCount[i] > 0)
				? VecScaleSum[i] / ScaleCount[i]
				: FVector::OneVector;
		}
	}

	// Validate effector pair indices + category (weapon pairs are Tactile-only)
	if (Settings.bEnableEffectorPairs)
	for (int32 i = 0; i < Settings.EffectorPairs.Num(); ++i)
	{
		const FProximityEffectorPair& Pair = Settings.EffectorPairs[i];
		if (!Settings.Effectors.IsValidIndex(Pair.EffectorA) || !Settings.Effectors.IsValidIndex(Pair.EffectorB))
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("InvalidPairIndex", "Proximity IK Op: effector pair {0} has invalid index (A={1}, B={2}, max={3})."),
				FText::AsNumber(i), FText::AsNumber(Pair.EffectorA), FText::AsNumber(Pair.EffectorB),
				FText::AsNumber(Settings.Effectors.Num() - 1)));
		}
		else
		{
			// Weapon pairs only work with Tactile effectors (hands).
			// Grounded (feet) and Structural (pelvis) should not participate in weapon grip.
			if (Settings.Effectors[Pair.EffectorA].Category != EEffectorCategory::Tactile)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("PairNonTactileA", "Proximity IK Op: pair {0} effector A ({1}) is not Tactile. Weapon pairs only work with Tactile effectors."),
					FText::AsNumber(i), FText::FromName(Settings.Effectors[Pair.EffectorA].Label)));
			}
			if (Settings.Effectors[Pair.EffectorB].Category != EEffectorCategory::Tactile)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("PairNonTactileB", "Proximity IK Op: pair {0} effector B ({1}) is not Tactile. Weapon pairs only work with Tactile effectors."),
					FText::AsNumber(i), FText::FromName(Settings.Effectors[Pair.EffectorB].Label)));
			}
		}
	}

#if WITH_EDITOR
	{
		FScopeLock Lock(&DebugDataMutex);
		DebugDrawInfo.EffectorSourceVolumes.SetNum(Settings.Effectors.Num());
		DebugDrawInfo.EffectorTargetVolumes.SetNum(Settings.Effectors.Num());
		DebugDrawInfo.EffectorResolvedVolumes.SetNum(Settings.Effectors.Num());
		DebugDrawInfo.TrackingSourceVolumes.SetNum(Settings.TrackingVolumes.Num());
		DebugDrawInfo.TrackingTargetVolumes.SetNum(Settings.TrackingVolumes.Num());
		DebugDrawInfo.Pairs.SetNum(PairStates.Num());
		DebugDrawInfo.PairConstraints.SetNum(Settings.EffectorPairs.Num());
		DebugDrawInfo.Landmarks.SetNum(Settings.Landmarks.Num());
		DebugDrawInfo.FloorEffectors.Reset();
		DebugDrawInfo.bFloorActive = false;
		DebugDrawInfo.bValid = false;
	}
#endif

	// per-effector One Euro position filters
	EffectorFilters.SetNum(Settings.Effectors.Num());
	for (auto& Filter : EffectorFilters)
	{
		Filter.Reset();
	}

	// per-effector arrays (cached to avoid per-frame heap allocation)
	const int32 NumEff = Settings.Effectors.Num();
	AccumWeightedPos.SetNumZeroed(NumEff);
	AccumWeight.SetNumZeroed(NumEff);
	EffectorGoals.SetNumZeroed(NumEff);
	SrcDistances.SetNum(PairStates.Num());
	PairWeights.SetNum(PairStates.Num());
	MaxEffectorW.SetNumZeroed(NumEff);
	PairAlphas.SetNumZeroed(Settings.EffectorPairs.Num());
	SmoothedPairAlpha.SetNumZeroed(Settings.EffectorPairs.Num());
	CachedGripClearance.SetNumZeroed(Settings.EffectorPairs.Num());
	GripAccum.SetNumZeroed(NumEff);
	PrevGripCW.SetNumZeroed(NumEff);
	AimCorrectionQuats.SetNum(Settings.EffectorPairs.Num());
	for (FQuat& Q : AimCorrectionQuats) { Q = FQuat::Identity; }
	CachedWeaponScale.SetNum(Settings.EffectorPairs.Num());
	CachedPairBones.SetNum(Settings.EffectorPairs.Num());
	// Invalidate name cache so first Run() re-resolves all bone indices against current skeletons
	for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
	{
		auto& C = CachedPairBones[PairIdx];
		C.CachedNameA = NAME_None;
		C.CachedNameB = NAME_None;
		C.CachedWeaponMode = EWeaponMode::None;

		// Build volume exclusion mask for pair gate + weapon de-intersection
		const auto& Pair = Settings.EffectorPairs[PairIdx];
		C.ExcludedVolumeMask.SetNumZeroed(Settings.TrackingVolumes.Num());
		for (int32 VolIdx = 0; VolIdx < Settings.TrackingVolumes.Num(); ++VolIdx)
		{
			if (Pair.ExcludedVolumeBones.Contains(Settings.TrackingVolumes[VolIdx].TargetBone.BoneName))
			{
				C.ExcludedVolumeMask[VolIdx] = true;
			}
		}
	}

	// Per-frame volume transform cache (2 entries per item: source + target)
	CachedEffectorVolumes.SetNum(Settings.Effectors.Num() * 2);
	CachedTrackingVolumes.SetNum(Settings.TrackingVolumes.Num() * 2);

	// --- Landmark initialization ---
	LandmarkPairStates.Reset();
	LandmarkBoneIndices.SetNum(Settings.Landmarks.Num());
	AutoLandmarkTargetOffsets.SetNum(Settings.Landmarks.Num());

	// Helper: check if BoneIdx is a descendant of (or equal to) AncestorIdx
	auto IsDescendantOf = [&InSourceSkeleton](int32 BoneIdx, int32 AncestorIdx) -> bool
	{
		int32 Current = BoneIdx;
		while (Current != INDEX_NONE)
		{
			if (Current == AncestorIdx) return true;
			Current = InSourceSkeleton.ParentIndices[Current];
		}
		return false;
	};

	for (int32 LmkIdx = 0; LmkIdx < Settings.Landmarks.Num(); ++LmkIdx)
	{
		const FProximityLandmark& Lmk = Settings.Landmarks[LmkIdx];
		const int32 SrcLmkBoneIdx = InSourceSkeleton.FindBoneIndexByName(Lmk.SourceBone.BoneName);
		const int32 TgtLmkBoneIdx = InTargetSkeleton.FindBoneIndexByName(Lmk.TargetBone.BoneName);
		LandmarkBoneIndices[LmkIdx] = TPair<int32, int32>(SrcLmkBoneIdx, TgtLmkBoneIdx);

		// Auto-compute target offset if not explicitly set
		if (Lmk.TargetLocalOffset.IsZero() && !Lmk.SourceLocalOffset.IsZero()
			&& SrcLmkBoneIdx != INDEX_NONE && TgtLmkBoneIdx != INDEX_NONE)
		{
			// Scale source offset by bone-relative proportion (target bone scale / source bone scale)
			const FVector SrcBoneScale = SrcRetargetPose[SrcLmkBoneIdx].GetScale3D();
			const FVector TgtBoneScale = TgtRetargetPose[TgtLmkBoneIdx].GetScale3D();
			// Use bone lengths as proportion proxy: distance from bone to parent
			const int32 SrcParent = InSourceSkeleton.ParentIndices[SrcLmkBoneIdx];
			const int32 TgtParent = InTargetSkeleton.ParentIndices[TgtLmkBoneIdx];
			double ScaleRatio = 1.0;
			if (SrcParent != INDEX_NONE && TgtParent != INDEX_NONE)
			{
				const double SrcLen = FVector::Dist(SrcRetargetPose[SrcLmkBoneIdx].GetLocation(),
					SrcRetargetPose[SrcParent].GetLocation());
				const double TgtLen = FVector::Dist(TgtRetargetPose[TgtLmkBoneIdx].GetLocation(),
					TgtRetargetPose[TgtParent].GetLocation());
				if (SrcLen > UE_KINDA_SMALL_NUMBER)
				{
					ScaleRatio = TgtLen / SrcLen;
				}
			}
			AutoLandmarkTargetOffsets[LmkIdx] = Lmk.SourceLocalOffset * ScaleRatio;
		}
		else
		{
			AutoLandmarkTargetOffsets[LmkIdx] = Lmk.TargetLocalOffset;
		}

		if (!Lmk.bEnabled || SrcLmkBoneIdx == INDEX_NONE || TgtLmkBoneIdx == INDEX_NONE)
		{
			if (Lmk.bEnabled && (SrcLmkBoneIdx == INDEX_NONE || TgtLmkBoneIdx == INDEX_NONE))
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("LandmarkBoneNotFound", "Proximity IK Op: landmark '{0}' has unresolved bones."),
					FText::FromName(Lmk.LandmarkName)));
			}
			continue;
		}

		// Pair-refinement landmarks are handled in the pair constraint loop, not here
		if (Lmk.bPairRefinement) continue;

		// Build cartesian product: this landmark x each enabled effector
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			if (!Eff.bEnabled)
			{
				continue;
			}

			const int32 SrcEffBoneIdx = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtEffBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (SrcEffBoneIdx == INDEX_NONE || TgtEffBoneIdx == INDEX_NONE)
			{
				continue;
			}

			// Skip self-ancestor pairs: landmark on a child of this effector's bone
			// produces near-zero distance and a useless self-correction that dominates
			// the accumulator, drowning out cross-effector pairs.
			if (IsDescendantOf(SrcLmkBoneIdx, SrcEffBoneIdx))
			{
				continue;
			}

			FLandmarkPairState& LPS = LandmarkPairStates.AddDefaulted_GetRef();
			LPS.EffectorIdx = EffIdx;
			LPS.LandmarkIdx = LmkIdx;
			LPS.SrcEffBoneIdx = SrcEffBoneIdx;
			LPS.TgtEffBoneIdx = TgtEffBoneIdx;
			LPS.SrcLmkBoneIdx = SrcLmkBoneIdx;
			LPS.TgtLmkBoneIdx = TgtLmkBoneIdx;

			// Compute RestProportionScale: target landmark-to-effector / source landmark-to-effector
			const FVector ResolvedTgtOffset = AutoLandmarkTargetOffsets[LmkIdx];
			const FVector SrcLmkWorld = SrcRetargetPose[SrcLmkBoneIdx].TransformPosition(Lmk.SourceLocalOffset);
			const FVector TgtLmkWorld = TgtRetargetPose[TgtLmkBoneIdx].TransformPosition(ResolvedTgtOffset);
			const FVector SrcRelPos = SrcRetargetPose[SrcLmkBoneIdx].InverseTransformPosition(
				SrcRetargetPose[SrcEffBoneIdx].GetLocation()) - Lmk.SourceLocalOffset;
			const FVector TgtRelPos = TgtRetargetPose[TgtLmkBoneIdx].InverseTransformPosition(
				TgtRetargetPose[TgtEffBoneIdx].GetLocation()) - ResolvedTgtOffset;

			constexpr double kMaxScale = 5.0;
			auto SafeDiv = [kMaxScale](double A, double B) -> double
			{
				if (FMath::Abs(B) < UE_KINDA_SMALL_NUMBER) { return 1.0; }
				return FMath::Clamp(A / B, -kMaxScale, kMaxScale);
			};
			LPS.RestProportionScale = FVector(
				SafeDiv(TgtRelPos.X, SrcRelPos.X),
				SafeDiv(TgtRelPos.Y, SrcRelPos.Y),
				SafeDiv(TgtRelPos.Z, SrcRelPos.Z));
			LPS.AvgProportionScale = (FMath::Abs(LPS.RestProportionScale.X)
				+ FMath::Abs(LPS.RestProportionScale.Y)
				+ FMath::Abs(LPS.RestProportionScale.Z)) / 3.0;
		}
	}

	// --- Pair-refinement landmark cross-pairs ---
	// For each effector pair, find landmarks on each side (descendant of effector A or B)
	// and build the cartesian product of cross-side pairs.
	LandmarkCrossPairs.Reset();
	for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
	{
		const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
		if (!Pair.bEnabled) continue;
		if (Pair.EffectorA < 0 || Pair.EffectorA >= Settings.Effectors.Num()) continue;
		if (Pair.EffectorB < 0 || Pair.EffectorB >= Settings.Effectors.Num()) continue;
		const int32 SrcBoneA = EffectorBoneIndices[Pair.EffectorA].Key;
		const int32 SrcBoneB = EffectorBoneIndices[Pair.EffectorB].Key;
		if (SrcBoneA == INDEX_NONE || SrcBoneB == INDEX_NONE) continue;

		TArray<int32, TInlineAllocator<8>> SideA, SideB;

		for (int32 LmkIdx = 0; LmkIdx < Settings.Landmarks.Num(); ++LmkIdx)
		{
			const FProximityLandmark& Lmk = Settings.Landmarks[LmkIdx];
			if (!Lmk.bEnabled || !Lmk.bPairRefinement) continue;
			const int32 SrcLmkBone = LandmarkBoneIndices[LmkIdx].Key;
			if (SrcLmkBone == INDEX_NONE) continue;

			if (IsDescendantOf(SrcLmkBone, SrcBoneA))
			{
				SideA.Add(LmkIdx);
			}
			else if (IsDescendantOf(SrcLmkBone, SrcBoneB))
			{
				SideB.Add(LmkIdx);
			}
		}

		for (int32 A : SideA)
		{
			for (int32 B : SideB)
			{
				FLandmarkCrossPair CP;
				CP.PairIdx = PairIdx;
				CP.LmkIdxA = A;
				CP.LmkIdxB = B;
				CP.SrcBoneA = LandmarkBoneIndices[A].Key;
				CP.TgtBoneA = LandmarkBoneIndices[A].Value;
				CP.SrcBoneB = LandmarkBoneIndices[B].Key;
				CP.TgtBoneB = LandmarkBoneIndices[B].Value;
				LandmarkCrossPairs.Add(CP);
			}
		}
	}

	// Build per-pair offset/count index into LandmarkCrossPairs
	CrossPairRanges.SetNumZeroed(Settings.EffectorPairs.Num());
	for (const FLandmarkCrossPair& CP : LandmarkCrossPairs)
	{
		CrossPairRanges[CP.PairIdx].Count++;
	}
	{
		int32 RunningOffset = 0;
		for (FCrossPairRange& R : CrossPairRanges)
		{
			R.Offset = RunningOffset;
			RunningOffset += R.Count;
		}
	}

	// Build per-pair per-side landmark indices for finger registration (.bak131.4).
	// Reuses the SideA/SideB classification from cross-pair building above.
	PairLandmarkSides.SetNum(Settings.EffectorPairs.Num());
	for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
	{
		FPairSideLandmarks& Sides = PairLandmarkSides[PairIdx];
		Sides.SideA.Reset();
		Sides.SideB.Reset();
		const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
		if (!Pair.bEnabled) continue;
		if (Pair.EffectorA < 0 || Pair.EffectorA >= Settings.Effectors.Num()) continue;
		if (Pair.EffectorB < 0 || Pair.EffectorB >= Settings.Effectors.Num()) continue;
		const int32 SrcBoneA = EffectorBoneIndices[Pair.EffectorA].Key;
		const int32 SrcBoneB = EffectorBoneIndices[Pair.EffectorB].Key;
		if (SrcBoneA == INDEX_NONE || SrcBoneB == INDEX_NONE) continue;
		for (int32 LmkIdx = 0; LmkIdx < Settings.Landmarks.Num(); ++LmkIdx)
		{
			const FProximityLandmark& Lmk = Settings.Landmarks[LmkIdx];
			if (!Lmk.bEnabled || !Lmk.bPairRefinement) continue;
			const int32 SrcLmkBone = LandmarkBoneIndices[LmkIdx].Key;
			if (SrcLmkBone == INDEX_NONE) continue;
			if (IsDescendantOf(SrcLmkBone, SrcBoneA))
				Sides.SideA.Add(LmkIdx);
			else if (IsDescendantOf(SrcLmkBone, SrcBoneB))
				Sides.SideB.Add(LmkIdx);
		}
	}

	// --- Pole chain initialization ---
	PoleChainStates.Reset();
	if (Settings.bEnablePoleVector)
	{
		PoleChainStates.SetNum(Settings.PoleChains.Num());
		for (int32 i = 0; i < Settings.PoleChains.Num(); ++i)
		{
			const FProximityPoleChain& Chain = Settings.PoleChains[i];
			FPoleChainState& State = PoleChainStates[i];

			if (!Chain.bEnabled)
			{
				continue;
			}

			State.SrcPoleBoneIdx = InSourceSkeleton.FindBoneIndexByName(Chain.SourcePoleBone.BoneName);
			State.TgtPoleBoneIdx = InTargetSkeleton.FindBoneIndexByName(Chain.TargetPoleBone.BoneName);
			State.TgtChainStartIdx = InTargetSkeleton.FindBoneIndexByName(Chain.TargetChainStartBone.BoneName);
			State.TgtChainEndIdx = InTargetSkeleton.FindBoneIndexByName(Chain.TargetChainEndBone.BoneName);

			if (State.SrcPoleBoneIdx == INDEX_NONE || State.TgtPoleBoneIdx == INDEX_NONE
				|| State.TgtChainStartIdx == INDEX_NONE || State.TgtChainEndIdx == INDEX_NONE)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("PoleChainBoneNotFound", "Proximity IK Op: pole chain {0} has unresolved bones."),
					FText::AsNumber(i)));
				continue;
			}

			// Cache rest-pose pole direction + perpendicular distance for stability weighting
			{
				const FVector RestStart = TgtRetargetPose[State.TgtChainStartIdx].GetLocation();
				const FVector RestEnd = TgtRetargetPose[State.TgtChainEndIdx].GetLocation();
				const FVector RestPole = TgtRetargetPose[State.TgtPoleBoneIdx].GetLocation();
				const FVector RestChainAxis = (RestEnd - RestStart).GetSafeNormal();
				if (!RestChainAxis.IsNearlyZero())
				{
					const FVector RestPoleVec = FVector::VectorPlaneProject(RestPole - RestStart, RestChainAxis);
					State.RestPoleDir = RestPoleVec.GetSafeNormal();
					State.RestPoleVecLen = RestPoleVec.Size();
				}
			}

			// Build children within chain: all children of chain start, excluding chain end and its children
			TArray<int32> AllChildrenIndices;
			InTargetSkeleton.GetChildrenIndicesRecursive(State.TgtChainStartIdx, AllChildrenIndices);
			TArray<int32> ChildrenOfEndIndices = {State.TgtChainEndIdx};
			InTargetSkeleton.GetChildrenIndicesRecursive(State.TgtChainEndIdx, ChildrenOfEndIndices);

			State.AllChildrenWithinChain.Reset();
			for (int32 ChildIndex : AllChildrenIndices)
			{
				if (!ChildrenOfEndIndices.Contains(ChildIndex))
				{
					State.AllChildrenWithinChain.Add(ChildIndex);
				}
			}

			// Full subtree for same-chain volume filtering (chain start + all descendants)
			State.ChainSubtreeBoneIndices.Reset();
			State.ChainSubtreeBoneIndices.Add(State.TgtChainStartIdx);
			State.ChainSubtreeBoneIndices.Append(AllChildrenIndices);

			// Build volume exclusion mask (same pattern as FProximityEffectorPair)
			State.ExcludedVolumeMask.SetNumZeroed(Settings.TrackingVolumes.Num());
			for (int32 VolIdx = 0; VolIdx < Settings.TrackingVolumes.Num(); ++VolIdx)
			{
				if (Chain.ExcludedVolumeBones.Contains(Settings.TrackingVolumes[VolIdx].TargetBone.BoneName))
				{
					State.ExcludedVolumeMask[VolIdx] = true;
				}
			}
		}

	}

#if WITH_EDITOR
	{
		FScopeLock Lock(&DebugDataMutex);
		DebugDrawInfo.PoleChains.SetNum(PoleChainStates.Num());
	}
#endif

	// --- Attach pin initialization (v2: volume-based proximity correction) ---
	AttachPinVolumePairs.Reset();
	const int32 NumPins = Settings.bEnableAttachPins ? Settings.AttachPins.Num() : 0;
	AttachPinBoneIndices.SetNum(NumPins);

	for (int32 PinIdx = 0; PinIdx < NumPins; ++PinIdx)
	{
		const FProximityAttachPin& Pin = Settings.AttachPins[PinIdx];
		const int32 SrcPinBoneIdx = InSourceSkeleton.FindBoneIndexByName(Pin.SourceBone.BoneName);
		const int32 TgtPinBoneIdx = InTargetSkeleton.FindBoneIndexByName(Pin.TargetBone.BoneName);
		AttachPinBoneIndices[PinIdx] = TPair<int32, int32>(SrcPinBoneIdx, TgtPinBoneIdx);

		if (SrcPinBoneIdx == INDEX_NONE || TgtPinBoneIdx == INDEX_NONE)
		{
			if (Pin.bEnabled)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("AttachPinBoneNotFound", "Proximity IK Op: attach pin {0} has unresolved bones."),
					FText::AsNumber(PinIdx)));
			}
			continue;
		}

		if (!Pin.bEnabled || Pin.bEffectorRelative)
		{
			continue;
		}

		// Build cartesian product: this pin x each enabled tracking volume
		for (int32 VolIdx = 0; VolIdx < Settings.TrackingVolumes.Num(); ++VolIdx)
		{
			const FProximityTrackingVolume& Vol = Settings.TrackingVolumes[VolIdx];
			if (!Vol.bEnabled)
			{
				continue;
			}

			const int32 SrcVolBoneIdx = TrackingVolumeBoneIndices[VolIdx].Key;
			const int32 TgtVolBoneIdx = TrackingVolumeBoneIndices[VolIdx].Value;
			if (SrcVolBoneIdx == INDEX_NONE || TgtVolBoneIdx == INDEX_NONE)
			{
				continue;
			}

			FAttachPinVolumePair& Pair = AttachPinVolumePairs.AddDefaulted_GetRef();
			Pair.PinIdx = PinIdx;
			Pair.VolumeIdx = VolIdx;
			Pair.SrcPinBoneIdx = SrcPinBoneIdx;
			Pair.SrcVolBoneIdx = SrcVolBoneIdx;
			Pair.TgtPinBoneIdx = TgtPinBoneIdx;
			Pair.TgtVolBoneIdx = TgtVolBoneIdx;

			// Compute RestProportionScale from retarget poses (same pattern as effector×volume)
			{
				const FTransform& SrcAnchorTfm = SrcRetargetPose[SrcVolBoneIdx];
				const FTransform& TgtAnchorTfm = TgtRetargetPose[TgtVolBoneIdx];
				const FVector SrcPinWorld = SrcRetargetPose[SrcPinBoneIdx].GetLocation();
				const FVector TgtPinWorld = TgtRetargetPose[TgtPinBoneIdx].GetLocation();
				const FVector SrcRelPos = SrcAnchorTfm.InverseTransformPosition(SrcPinWorld);
				const FVector TgtRelPos = TgtAnchorTfm.InverseTransformPosition(TgtPinWorld);

				constexpr double kMaxScale = 5.0;
				auto SafeDiv = [kMaxScale](double A, double B) -> double
				{
					if (FMath::Abs(B) < UE_KINDA_SMALL_NUMBER)
					{
						return 1.0;
					}
					return FMath::Clamp(A / B, -kMaxScale, kMaxScale);
				};
				Pair.RestProportionScale = FVector(
					SafeDiv(TgtRelPos.X, SrcRelPos.X),
					SafeDiv(TgtRelPos.Y, SrcRelPos.Y),
					SafeDiv(TgtRelPos.Z, SrcRelPos.Z));
				Pair.AvgProportionScale = (FMath::Abs(Pair.RestProportionScale.X)
					+ FMath::Abs(Pair.RestProportionScale.Y)
					+ FMath::Abs(Pair.RestProportionScale.Z)) / 3.0;

				// Rest-pose distance ratio: bone-to-tracking-surface.
				// Always use bone position (not pin volume surfaces) for the ratio.
				// The pin volume's extent + BoundsOrigin are fixed mesh geometry
				// (same on both skeletons), so including them in the ratio inflates
				// it toward 1.0, under-correcting the proportional distance.
				{
					const FCachedVolumeTransform SrcTrackTempVol = BuildTempVolume(
						SrcRetargetPose[SrcVolBoneIdx], Vol.SourceVolume, Vol.ShapeType);
					const FCachedVolumeTransform TgtTrackTempVol = BuildTempVolume(
						TgtRetargetPose[TgtVolBoneIdx], Vol.TargetVolume, Vol.ShapeType);

					const FVector SrcPinRestPos = SrcRetargetPose[SrcPinBoneIdx].GetLocation();
					const FVector TgtPinRestPos = TgtRetargetPose[TgtPinBoneIdx].GetLocation();

					const FVector SrcDirFromVol = (SrcPinRestPos - SrcTrackTempVol.Center).GetSafeNormal();
					if (!SrcDirFromVol.IsZero())
					{
						const FVector SrcVolSurface = ComputeSupportPointCached(SrcTrackTempVol, SrcDirFromVol);
						const double SrcDist = FVector::Dist(SrcPinRestPos, SrcVolSurface);

						const FVector TgtDirFromVol = (TgtPinRestPos - TgtTrackTempVol.Center).GetSafeNormal();
						const FVector TgtVolSurface = TgtDirFromVol.IsZero()
							? TgtTrackTempVol.Center
							: ComputeSupportPointCached(TgtTrackTempVol, TgtDirFromVol);
						const double TgtDist = FVector::Dist(TgtPinRestPos, TgtVolSurface);

						Pair.RestDistanceRatio = (SrcDist > UE_KINDA_SMALL_NUMBER)
							? FMath::Clamp(TgtDist / SrcDist, 0.2, kMaxScale) : 1.0;

						// Rest-pose calibration: replicate the runtime D&D
						// formula to find the error from DeltaRot direction mismatch.
						if (SrcDist > UE_KINDA_SMALL_NUMBER)
						{
							const FQuat SrcVolRot = SrcRetargetPose[SrcVolBoneIdx].GetRotation();
							const FQuat TgtVolRot = TgtRetargetPose[TgtVolBoneIdx].GetRotation();
							const FQuat DeltaRot = TgtVolRot * SrcVolRot.Inverse();
							const FVector TgtDir = DeltaRot.RotateVector(SrcDirFromVol).GetSafeNormal();

							const FVector TgtSurface = ComputeSupportPointCached(TgtTrackTempVol, TgtDir);
							// IdealSurfacePos is the bone position directly (bone-to-surface * ratio).
							// Volumes only improve direction at runtime, not distance.
							const FVector IdealSurfacePos = TgtSurface + TgtDir * SrcDist * Pair.RestDistanceRatio;
							Pair.RestCorrection = TgtPinRestPos - IdealSurfacePos;
						}
					}
				}
			}
		}
	}

	// --- Effector-relative pin pairs (for bEffectorRelative pins) ---
	AttachPinEffectorPairs.Reset();
	for (int32 PinIdx = 0; PinIdx < NumPins; ++PinIdx)
	{
		const FProximityAttachPin& Pin = Settings.AttachPins[PinIdx];
		if (!Pin.bEnabled || !Pin.bEffectorRelative)
		{
			continue;
		}

		const int32 SrcPinBoneIdx = AttachPinBoneIndices[PinIdx].Key;
		const int32 TgtPinBoneIdx = AttachPinBoneIndices[PinIdx].Value;
		if (SrcPinBoneIdx == INDEX_NONE || TgtPinBoneIdx == INDEX_NONE)
		{
			continue;
		}

		const FVector SrcPinRestPos = SrcRetargetPose[SrcPinBoneIdx].GetLocation();
		const FVector TgtPinRestPos = TgtRetargetPose[TgtPinBoneIdx].GetLocation();

		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			if (!Eff.bEnabled)
			{
				continue;
			}

			const int32 SrcEffBone = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtEffBone = EffectorBoneIndices[EffIdx].Value;
			if (SrcEffBone == INDEX_NONE || TgtEffBone == INDEX_NONE)
			{
				continue;
			}

			const FVector SrcEffRestPos = SrcRetargetPose[SrcEffBone].GetLocation();
			const FVector TgtEffRestPos = TgtRetargetPose[TgtEffBone].GetLocation();

			const FVector SrcDir = (SrcPinRestPos - SrcEffRestPos);
			const double SrcDist = SrcDir.Size();

			// Skip effectors that are too close (degenerate) in rest pose
			if (SrcDist < UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const double TgtDist = FVector::Dist(TgtPinRestPos, TgtEffRestPos);

			FAttachPinEffectorPair& Pair = AttachPinEffectorPairs.AddDefaulted_GetRef();
			Pair.PinIdx = PinIdx;
			Pair.EffectorIdx = EffIdx;
			Pair.SrcEffBoneIdx = SrcEffBone;
			Pair.TgtEffBoneIdx = TgtEffBone;
			Pair.RestDistRatio = FMath::Clamp(TgtDist / SrcDist, 0.2, 5.0);

			// AvgProportionScale — average of per-axis abs ratio (for threshold scaling)
			{
				const FVector SrcNorm = SrcDir / SrcDist;
				const FVector TgtDir = (TgtPinRestPos - TgtEffRestPos);
				const double TgtDistAbs = TgtDir.Size();
				Pair.AvgProportionScale = (TgtDistAbs > UE_KINDA_SMALL_NUMBER)
					? FMath::Clamp(TgtDistAbs / SrcDist, 0.2, 5.0)
					: 1.0;
			}

			// Rest correction (zero-at-rest calibration):
			// Replicate the runtime formula at rest to find the residual error.
			{
				const FQuat SrcEffRot = SrcRetargetPose[SrcEffBone].GetRotation();
				const FQuat TgtEffRot = TgtRetargetPose[TgtEffBone].GetRotation();
				const FQuat DeltaRot = TgtEffRot * SrcEffRot.Inverse();
				const FVector TgtDir = DeltaRot.RotateVector(SrcDir / SrcDist).GetSafeNormal();
				const FVector IdealRestPos = TgtEffRestPos + TgtDir * SrcDist * Pair.RestDistRatio;
				Pair.RestCorrection = TgtPinRestPos - IdealRestPos;
			}
		}
	}

	// Allocate per-pin accumulation arrays (cached, no per-frame heap alloc)
	PinAccumWeightedPos.SetNumZeroed(NumPins);
	PinAccumWeight.SetNumZeroed(NumPins);
	PinMaxW.SetNumZeroed(NumPins);
	PinPairWeights.SetNum(AttachPinVolumePairs.Num());
	PinSrcDistances.SetNum(AttachPinVolumePairs.Num());
	PinSrcCachedVolumes.SetNum(NumPins);
	PinTgtCachedVolumes.SetNum(NumPins);
	PinHasVolume.SetNum(NumPins);
	PinFilters.SetNum(NumPins);
	for (auto& Filter : PinFilters) { Filter.Reset(); }
	FilterWarmupFrames = 5;
	DiagFrameCounter = 0;
	if (Settings.bLogPipelineToFile) { DiagLogBuffer.Reserve(32768); }
	PrevContactWeight.SetNumZeroed(Settings.Effectors.Num());
	PrevContactIdeal.SetNumZeroed(Settings.Effectors.Num());
	CachedAntiPenPush.SetNumZeroed(Settings.AttachPins.Num());
	CachedPinEngagement.SetNumZeroed(Settings.AttachPins.Num());

	CachedClearancePush.SetNumZeroed(Settings.EffectorPairs.Num() * 2);
	CachedWeaponPush.SetNumZeroed(Settings.EffectorPairs.Num() * 2);
	CachedDnDCorrection.SetNumZeroed(Settings.Effectors.Num());
	CachedIntersectionPush.SetNumZeroed(Settings.Effectors.Num());
	IntersectionHoldFrames.SetNumZeroed(Settings.Effectors.Num());
	// Per-effector floor proportion scale: ratio of source volume Z extent to reference foot.
	// Scales floor activation thresholds proportionally — small feet activate closer, large further.
	// Correction itself stays absolute (principle: floor is absolute). (.bak132.1)
	FloorProportionScale.SetNum(NumEff);
	for (int32 i = 0; i < NumEff; ++i)
	{
		constexpr double ReferenceFootZ = 5.0; // cm, standard foot volume Z half-extent
		const double VolZ = Settings.Effectors[i].SourceVolume.HalfExtents.Z;
		FloorProportionScale[i] = (VolZ > UE_KINDA_SMALL_NUMBER) ? (VolZ / ReferenceFootZ) : 1.0;
	}
	PrevEffectorFKPositions.SetNumZeroed(Settings.Effectors.Num());
	bResetConsumed = false;
	PinFloorDistanceRatios.SetNumZeroed(NumPins);

	// --- Floor + planting state initialization ---
	// Always allocate for non-Tactile effectors (bEnableFloor gates Run(), not Init)
	EffectorFloorStates.Reset();
	GroundContactStates.Reset();
	{
		// Cache rest-pose ground plane from settings
		const FVector RestPlaneNormal = FQuat(Settings.GroundRotation).GetUpVector();
		const FVector RestPlanePoint = Settings.GroundPosition;

		for (int32 EffIdx = 0; EffIdx < NumEff; ++EffIdx)
		{
			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			if (!Eff.bEnabled)
			{
				continue;
			}

			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (SrcBoneIdx == INDEX_NONE || TgtBoneIdx == INDEX_NONE)
			{
				continue;
			}

			// Bone height ratio: retarget-pose bone height above floor plane.
			// Previous formula (volume-surface-to-floor / volume-surface-to-floor) was
			// near-zero / near-zero — dominated by sub-cm volume config differences.
			// On rosebro: SrcFloorDist≈0.1cm → FDR=5.0 (cap) → 3cm orientation shift
			// amplified to 16.5cm overcorrection. Bone heights are 5-15cm, never near zero.
			// Volume geometry differences handled by BoneSurfOffset at runtime. (.bak132.10)
			const double SrcBoneHeight = FVector::DotProduct(
				RestPlaneNormal, SrcRetargetPose[SrcBoneIdx].GetLocation() - RestPlanePoint);
			const double TgtBoneHeight = FVector::DotProduct(
				RestPlaneNormal, TgtRetargetPose[TgtBoneIdx].GetLocation() - RestPlanePoint);

			FEffectorFloorState& FloorState = EffectorFloorStates.AddDefaulted_GetRef();
			FloorState.EffectorIdx = EffIdx;
			FloorState.FloorDistanceRatio = (SrcBoneHeight > 1.0)
				? FMath::Clamp(TgtBoneHeight / SrcBoneHeight, 0.2, 3.0)
				: 1.0;
			// No FloorRestCorrection needed — normal-axis-only math guarantees zero at rest

			// Allocate planting state (Grounded feet + Tactile hands; Structural excluded)
			if (Eff.Category != EEffectorCategory::Structural && Eff.bEnablePlanting)
			{
				FGroundContactState& ContactState = GroundContactStates.AddDefaulted_GetRef();
				ContactState.EffectorIdx = EffIdx;
				ContactState.PreviousSrcSupportPos = SrcRetargetPose[SrcBoneIdx].GetLocation();

				// Resolve optional toe bone (Grounded only — two-signal planting discrimination)
				if (Eff.Category == EEffectorCategory::Grounded
					&& Eff.SourceToeBone.BoneName != NAME_None)
				{
					ContactState.SrcToeBoneIdx = InSourceSkeleton.FindBoneIndexByName(
						Eff.SourceToeBone.BoneName);
					if (ContactState.SrcToeBoneIdx != INDEX_NONE)
					{
						ContactState.PreviousToePos = SrcRetargetPose[ContactState.SrcToeBoneIdx].GetLocation();
					}
				}
			}
		}

		// Pin floor distance ratios (same principle as effector floor ratios)
		for (int32 p = 0; p < NumPins; ++p)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[p];
			if (!Pin.bEnabled || Pin.FloorCorrectionStrength < UE_KINDA_SMALL_NUMBER)
			{
				PinFloorDistanceRatios[p] = 1.0;
				continue;
			}

			const int32 SrcIdx = AttachPinBoneIndices[p].Key;
			const int32 TgtIdx = AttachPinBoneIndices[p].Value;
			if (SrcIdx == INDEX_NONE || TgtIdx == INDEX_NONE)
			{
				PinFloorDistanceRatios[p] = 1.0;
				continue;
			}

			// Bone height ratio — same principle as effector FDR. Volume surface
			// distances are near-zero for floor-level pins, causing ratio explosion.
			// Bone heights are stable and proportional. (.bak132.10)
			const double SrcPinHeight = FVector::DotProduct(RestPlaneNormal,
				SrcRetargetPose[SrcIdx].GetLocation() - RestPlanePoint);
			const double TgtPinHeight = FVector::DotProduct(RestPlaneNormal,
				TgtRetargetPose[TgtIdx].GetLocation() - RestPlanePoint);

			PinFloorDistanceRatios[p] = (SrcPinHeight > 1.0)
				? FMath::Clamp(TgtPinHeight / SrcPinHeight, 0.2, 3.0)
				: 1.0;
		}
	}

	bIsInitialized = true;
	return true;
}

// ---------------------------------------------------------------------------
// Op — Run
// ---------------------------------------------------------------------------

void FIKRetargetProximityIKOp::Run(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	if (!bIsInitialized || Settings.Alpha < UE_KINDA_SMALL_NUMBER)
	{
		return;
	}

	FIKRigGoalContainer& GoalContainer = InProcessor.GetIKRigGoalContainer();

	// --- Diagnostic pipeline logging ---
	const bool bDoLog = Settings.bLogPipelineToFile;
	static const TCHAR* DiagLogPath = TEXT("C:/Temp/ProximityIKLog.csv");
	// Instance ID: last 5 hex digits of this pointer — unique per op instance
	const uint32 InstId = static_cast<uint32>(reinterpret_cast<uintptr_t>(this) & 0xFFFFF);
	if (bDoLog) { DiagLogBuffer.Reset(); } // clear previous frame (keeps allocation)
	auto LogV = [&](const TCHAR* Type, int32 Idx, const TCHAR* Stage,
		const FVector& V, double S1 = 0, double S2 = 0, double S3 = 0)
	{
		DiagLogBuffer += FString::Printf(
			TEXT("%d,%05X,%.5f,%d,%s,%d,%s,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f\n"),
			DiagFrameCounter, InstId, InDeltaTime, FilterWarmupFrames,
			Type, Idx, Stage, V.X, V.Y, V.Z, S1, S2, S3);
	};
	if (bDoLog && DiagFrameCounter == 0)
	{
		const FString Header = TEXT("Frame,Inst,DT,Warmup,Type,Idx,Stage,X,Y,Z,S1,S2,S3\n");
		FFileHelper::SaveStringToFile(Header, DiagLogPath);
	}

	// --- Structural inventory dump (companion to CSV pipeline log) ---
	// Writes human-readable snapshot of all configured volumes, bones, pins, pairs.
	// Fires at frame 0 and on each emote reset (MRES). Companion file for cross-referencing
	// CSV indices back to bone names and configuration.
	static const TCHAR* InvLogPath = TEXT("C:/Temp/ProximityIKInventory.txt");
	auto DumpInventory = [&](const TCHAR* Trigger)
	{
		FString Inv;
		Inv += FString::Printf(TEXT("\n========== Proximity IK Inventory (Inst %05X, Frame %d, %s) ==========\n"),
			InstId, DiagFrameCounter, Trigger);

		// Global settings
		Inv += TEXT("\n--- Settings ---\n");
		Inv += FString::Printf(TEXT("Alpha=%.3f Floor=%d Pins=%d Landmarks=%d DryRun=%d\n"),
			Settings.Alpha, (int32)Settings.bEnableFloor, (int32)Settings.bEnableAttachPins,
			(int32)Settings.bEnableLandmarks, (int32)Settings.bDryRun);

		// Effectors
		Inv += FString::Printf(TEXT("\n--- Effectors (%d) ---\n"), Settings.Effectors.Num());
		for (int32 i = 0; i < Settings.Effectors.Num(); ++i)
		{
			const FProximityEffector& E = Settings.Effectors[i];
			const int32 SrcIdx = EffectorBoneIndices.IsValidIndex(i) ? EffectorBoneIndices[i].Key : INDEX_NONE;
			const int32 TgtIdx = EffectorBoneIndices.IsValidIndex(i) ? EffectorBoneIndices[i].Value : INDEX_NONE;
			const TCHAR* CatStr = (E.Category == EEffectorCategory::Tactile) ? TEXT("Tactile")
				: (E.Category == EEffectorCategory::Grounded) ? TEXT("Grounded") : TEXT("Structural");
			Inv += FString::Printf(
				TEXT("[%d] \"%s\" Src=%s(%d) Tgt=%s(%d) Cat=%s En=%d Shape=%d\n")
				TEXT("     SrcVol=(%.1f,%.1f,%.1f) TgtVol=(%.1f,%.1f,%.1f) Floor=%.2f Wt=%.2f\n"),
				i, *E.Label.ToString(),
				*E.SourceBone.BoneName.ToString(), SrcIdx,
				*E.TargetBone.BoneName.ToString(), TgtIdx,
				CatStr, (int32)E.bEnabled, (int32)E.ShapeType,
				E.SourceVolume.HalfExtents.X, E.SourceVolume.HalfExtents.Y, E.SourceVolume.HalfExtents.Z,
				E.TargetVolume.HalfExtents.X, E.TargetVolume.HalfExtents.Y, E.TargetVolume.HalfExtents.Z,
				E.FloorCorrectionStrength, E.Weight);
			if (E.EffectorPinLabels.Num() > 0)
			{
				FString PinStr;
				for (const FName& PL : E.EffectorPinLabels) { PinStr += PL.ToString() + TEXT(","); }
				Inv += FString::Printf(TEXT("     EffPins(%d): %s\n"), E.EffectorPinLabels.Num(), *PinStr);
			}
		}

		// Effector chain info (IK chain lengths for reachability)
		if (EffectorChainInfos.Num() == Settings.Effectors.Num())
		{
			for (int32 i = 0; i < EffectorChainInfos.Num(); ++i)
			{
				const FEffectorChainInfo& CI = EffectorChainInfos[i];
				if (CI.ChainRootIdx != INDEX_NONE)
				{
					Inv += FString::Printf(TEXT("  Chain[%d]: tgtLen=%.1f tgtRoot=%d srcLen=%.1f srcRoot=%d\n"),
						i, CI.ChainLength, CI.ChainRootIdx, CI.SrcChainLength, CI.SrcChainRootIdx);
				}
			}
		}

		// Tracking Volumes
		Inv += FString::Printf(TEXT("\n--- Tracking Volumes (%d) ---\n"), Settings.TrackingVolumes.Num());
		for (int32 i = 0; i < Settings.TrackingVolumes.Num(); ++i)
		{
			const FProximityTrackingVolume& V = Settings.TrackingVolumes[i];
			const int32 SrcIdx = TrackingVolumeBoneIndices.IsValidIndex(i) ? TrackingVolumeBoneIndices[i].Key : INDEX_NONE;
			const int32 TgtIdx = TrackingVolumeBoneIndices.IsValidIndex(i) ? TrackingVolumeBoneIndices[i].Value : INDEX_NONE;
			Inv += FString::Printf(
				TEXT("[%d] \"%s\" Src=%s(%d) Tgt=%s(%d) Shape=%d En=%d\n")
				TEXT("     SrcVol=(%.1f,%.1f,%.1f) TgtVol=(%.1f,%.1f,%.1f)\n"),
				i, *V.Label.ToString(),
				*V.SourceBone.BoneName.ToString(), SrcIdx,
				*V.TargetBone.BoneName.ToString(), TgtIdx,
				(int32)V.ShapeType, (int32)V.bEnabled,
				V.SourceVolume.HalfExtents.X, V.SourceVolume.HalfExtents.Y, V.SourceVolume.HalfExtents.Z,
				V.TargetVolume.HalfExtents.X, V.TargetVolume.HalfExtents.Y, V.TargetVolume.HalfExtents.Z);
		}

		// Attach Pins
		Inv += FString::Printf(TEXT("\n--- Attach Pins (%d) ---\n"), Settings.AttachPins.Num());
		for (int32 i = 0; i < Settings.AttachPins.Num(); ++i)
		{
			const FProximityAttachPin& P = Settings.AttachPins[i];
			const int32 SrcIdx = AttachPinBoneIndices.IsValidIndex(i) ? AttachPinBoneIndices[i].Key : INDEX_NONE;
			const int32 TgtIdx = AttachPinBoneIndices.IsValidIndex(i) ? AttachPinBoneIndices[i].Value : INDEX_NONE;
			const bool bHasVol = PinHasVolume.IsValidIndex(i) && PinHasVolume[i];
			Inv += FString::Printf(
				TEXT("[%d] \"%s\" Src=%s(%d) Tgt=%s(%d) En=%d EffRel=%d Scale=%.2f\n")
				TEXT("     VolSet=%d VolEn=%d Shape=%d Ext=(%.1f,%.1f,%.1f) Orig=(%.1f,%.1f,%.1f) R=%.1f\n")
				TEXT("     Contact=%.2f Thresh=%.1f AntiPen=%.2f Reach=%.2f FloorStr=%.2f\n"),
				i, *P.Label.ToString(),
				*P.SourceBone.BoneName.ToString(), SrcIdx,
				*P.TargetBone.BoneName.ToString(), TgtIdx,
				(int32)P.bEnabled, (int32)P.bEffectorRelative, P.BoneScale,
				(int32)P.bEnableVolume, (int32)bHasVol, (int32)P.VolumeShape,
				P.BoundsExtent.X, P.BoundsExtent.Y, P.BoundsExtent.Z,
				P.BoundsOrigin.X, P.BoundsOrigin.Y, P.BoundsOrigin.Z, P.BoundsRadius,
				P.ContactWeight, P.ContactThreshold,
				P.PenetrationAvoidance, P.ReachabilityCompensation, P.FloorCorrectionStrength);
		}

		// Effector Pairs
		Inv += FString::Printf(TEXT("\n--- Effector Pairs (%d) ---\n"), Settings.EffectorPairs.Num());
		for (int32 i = 0; i < Settings.EffectorPairs.Num(); ++i)
		{
			const FProximityEffectorPair& EP = Settings.EffectorPairs[i];
			const FString EffAName = Settings.Effectors.IsValidIndex(EP.EffectorA)
				? Settings.Effectors[EP.EffectorA].Label.ToString() : TEXT("?");
			const FString EffBName = Settings.Effectors.IsValidIndex(EP.EffectorB)
				? Settings.Effectors[EP.EffectorB].Label.ToString() : TEXT("?");
			Inv += FString::Printf(
				TEXT("[%d] \"%s\" A=%d(%s) B=%d(%s) En=%d WepMode=%d\n")
				TEXT("     Attach=\"%s\" Scale=%.2f Pad=%.1f PairWt=%.2f Range=%.1f Anchor=%.2f WepVol=%d Shape=%d\n")
				TEXT("     WepVolExt=(%.1f,%.1f,%.1f) WepVolOrig=(%.1f,%.1f,%.1f)\n"),
				i, *EP.Label.ToString(),
				EP.EffectorA, *EffAName, EP.EffectorB, *EffBName,
				(int32)EP.bEnabled, (int32)EP.WeaponMode,
				*EP.AttachBoneName.ToString(), EP.WeaponScale, EP.WeaponVolumePadding,
				EP.PairWeight, EP.PairRange, EP.AnchorBias, EP.bEnableWeaponVolume ? 1 : 0, (int32)EP.WeaponVolumeShape,
				EP.WeaponBoundsExtent.X, EP.WeaponBoundsExtent.Y, EP.WeaponBoundsExtent.Z,
				EP.WeaponBoundsOrigin.X, EP.WeaponBoundsOrigin.Y, EP.WeaponBoundsOrigin.Z);
		}

		// Cached pair bones (runtime resolved attach bone indices + weapon mode)
		if (CachedPairBones.Num() > 0)
		{
			Inv += FString::Printf(TEXT("\n--- Cached Pair Bones (%d) ---\n"), CachedPairBones.Num());
			for (int32 i = 0; i < CachedPairBones.Num(); ++i)
			{
				const FCachedPairBoneIndices& CB = CachedPairBones[i];
				Inv += FString::Printf(
					TEXT("[%d] SrcAtt=%d TgtAtt=%d WepMode=%d Name=\"%s\" Main=%d Off=%d\n"),
					i, CB.SrcAttachIdx, CB.TgtAttachIdx,
					(int32)CB.CachedWeaponMode, *CB.CachedNameA.ToString(),
					CB.MainEffIdx, CB.OffHandEffIdx);
				if (CB.SrcAttachIdxB != INDEX_NONE || CB.TgtAttachIdxB != INDEX_NONE)
				{
					Inv += FString::Printf(TEXT("     DualWield: SrcB=%d TgtB=%d NameB=\"%s\"\n"),
						CB.SrcAttachIdxB, CB.TgtAttachIdxB, *CB.CachedNameB.ToString());
				}
			}
		}

		// Landmarks
		Inv += FString::Printf(TEXT("\n--- Landmarks (%d) ---\n"), Settings.Landmarks.Num());
		for (int32 i = 0; i < Settings.Landmarks.Num(); ++i)
		{
			const FProximityLandmark& L = Settings.Landmarks[i];
			const int32 SrcIdx = LandmarkBoneIndices.IsValidIndex(i) ? LandmarkBoneIndices[i].Key : INDEX_NONE;
			const int32 TgtIdx = LandmarkBoneIndices.IsValidIndex(i) ? LandmarkBoneIndices[i].Value : INDEX_NONE;
			Inv += FString::Printf(
				TEXT("[%d] \"%s\" Src=%s(%d) Tgt=%s(%d) En=%d PairRef=%d R=%.1f Wt=%.2f\n")
				TEXT("     SrcOff=(%.1f,%.1f,%.1f) TgtOff=(%.1f,%.1f,%.1f)\n"),
				i, *L.LandmarkName.ToString(),
				*L.SourceBone.BoneName.ToString(), SrcIdx,
				*L.TargetBone.BoneName.ToString(), TgtIdx,
				(int32)L.bEnabled, (int32)L.bPairRefinement, L.Radius, L.Weight,
				L.SourceLocalOffset.X, L.SourceLocalOffset.Y, L.SourceLocalOffset.Z,
				L.TargetLocalOffset.X, L.TargetLocalOffset.Y, L.TargetLocalOffset.Z);
		}

		// Landmark cross pairs (pair refinement topology)
		if (LandmarkCrossPairs.Num() > 0)
		{
			Inv += FString::Printf(TEXT("\n--- Landmark Cross Pairs (%d) ---\n"), LandmarkCrossPairs.Num());
			for (int32 i = 0; i < LandmarkCrossPairs.Num(); ++i)
			{
				const FLandmarkCrossPair& CP = LandmarkCrossPairs[i];
				Inv += FString::Printf(TEXT("[%d] Pair=%d LmkA=%d LmkB=%d SrcA=%d TgtA=%d SrcB=%d TgtB=%d\n"),
					i, CP.PairIdx, CP.LmkIdxA, CP.LmkIdxB,
					CP.SrcBoneA, CP.TgtBoneA, CP.SrcBoneB, CP.TgtBoneB);
			}
		}

		// Pole chains
		if (Settings.PoleChains.Num() > 0)
		{
			Inv += FString::Printf(TEXT("\n--- Pole Chains (%d) ---\n"), Settings.PoleChains.Num());
			for (int32 i = 0; i < Settings.PoleChains.Num(); ++i)
			{
				const FProximityPoleChain& PC = Settings.PoleChains[i];
				const int32 SrcPoleIdx = PoleChainStates.IsValidIndex(i) ? PoleChainStates[i].SrcPoleBoneIdx : INDEX_NONE;
				const int32 TgtPoleIdx = PoleChainStates.IsValidIndex(i) ? PoleChainStates[i].TgtPoleBoneIdx : INDEX_NONE;
				Inv += FString::Printf(
					TEXT("[%d] \"%s\" SrcPole=%s(%d) TgtPole=%s(%d) En=%d Wt=%.2f R=%.1f\n"),
					i, *PC.Label.ToString(),
					*PC.SourcePoleBone.BoneName.ToString(), SrcPoleIdx,
					*PC.TargetPoleBone.BoneName.ToString(), TgtPoleIdx,
					(int32)PC.bEnabled, PC.Weight, PC.SphereRadius);
			}
		}

		// Array sizes summary (for cross-checking CSV indices)
		Inv += TEXT("\n--- Array Sizes ---\n");
		Inv += FString::Printf(
			TEXT("EffectorBoneIndices=%d TrackingVolumeBoneIndices=%d AttachPinBoneIndices=%d\n")
			TEXT("CachedEffectorVolumes=%d CachedTrackingVolumes=%d PairStates=%d\n")
			TEXT("LandmarkPairStates=%d LandmarkCrossPairs=%d CrossPairRanges=%d\n")
			TEXT("PinSrcCachedVolumes=%d PinTgtCachedVolumes=%d PinHasVolume=%d\n")
			TEXT("AttachPinVolumePairs=%d AttachPinEffectorPairs=%d PoleChainStates=%d\n"),
			EffectorBoneIndices.Num(), TrackingVolumeBoneIndices.Num(), AttachPinBoneIndices.Num(),
			CachedEffectorVolumes.Num(), CachedTrackingVolumes.Num(), PairStates.Num(),
			LandmarkPairStates.Num(), LandmarkCrossPairs.Num(), CrossPairRanges.Num(),
			PinSrcCachedVolumes.Num(), PinTgtCachedVolumes.Num(), PinHasVolume.Num(),
			AttachPinVolumePairs.Num(), AttachPinEffectorPairs.Num(), PoleChainStates.Num());

		// D&D Pair States (RestDistanceRatio + RestCorrection for proportion debugging)
		Inv += FString::Printf(TEXT("\n--- DnD Pair States (%d) ---\n"), PairStates.Num());
		for (int32 i = 0; i < PairStates.Num(); ++i)
		{
			const FProximityPairState& PS = PairStates[i];
			const FString EffLabel = Settings.Effectors.IsValidIndex(PS.EffectorIdx)
				? Settings.Effectors[PS.EffectorIdx].Label.ToString() : TEXT("?");
			const FString VolLabel = Settings.TrackingVolumes.IsValidIndex(PS.VolumeIdx)
				? Settings.TrackingVolumes[PS.VolumeIdx].Label.ToString() : TEXT("?");
			Inv += FString::Printf(
				TEXT("[%d] Eff=%d(%s) Vol=%d(%s) RDR=%.4f AvgPS=%.4f\n")
				TEXT("     RestCorr=(%.3f,%.3f,%.3f) |RestCorr|=%.3f ChainLen=%.1f\n"),
				i, PS.EffectorIdx, *EffLabel, PS.VolumeIdx, *VolLabel,
				PS.RestDistanceRatio, PS.AvgProportionScale,
				PS.RestCorrection.X, PS.RestCorrection.Y, PS.RestCorrection.Z,
				PS.RestCorrection.Size(), PS.IKChainLength);
			if (Settings.Effectors.IsValidIndex(PS.EffectorIdx)
				&& Settings.Effectors[PS.EffectorIdx].Category == EEffectorCategory::Grounded)
			{
				Inv += FString::Printf(
					TEXT("     CenterRDR=%.4f CenterCorr=(%.3f,%.3f,%.3f) |CenterCorr|=%.3f\n"),
					PS.RestCenterDistRatio,
					PS.RestCenterCorrection.X, PS.RestCenterCorrection.Y, PS.RestCenterCorrection.Z,
					PS.RestCenterCorrection.Size());
			}
		}

		Inv += TEXT("==========\n");

		const EFileWrite WriteMode = (DiagFrameCounter > 0) ? FILEWRITE_Append : FILEWRITE_None;
		FFileHelper::SaveStringToFile(Inv, InvLogPath,
			FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), WriteMode);
	};
	if (bDoLog && DiagFrameCounter == 0) { DumpInventory(TEXT("INIT")); }

	// Stale FK detection — flags retargeters receiving frozen source input
	if (bDoLog && EffectorBoneIndices.Num() > 0)
	{
		const int32 PelvisSrcBone = EffectorBoneIndices[0].Key;
		if (PelvisSrcBone != INDEX_NONE)
		{
			const FVector CurFK = InSourceGlobalPose[PelvisSrcBone].GetLocation();
			const bool bStale = DiagFrameCounter > 0
				&& FVector::DistSquared(CurFK, PrevSourcePelvisFK) < 0.001;
			LogV(TEXT("Sys"), 0, bStale ? TEXT("STALE") : TEXT("FRESH"), CurFK, 134.0); // S1=version (v134: DnD surface cap + weapon swap warmup — team share build)
			PrevSourcePelvisFK = CurFK;
		}
	}

	// Precomputed per-frame decay for correction fade-out (reused at 3 call sites)
	const double CorrectionDecay = FMath::Pow(0.85, InDeltaTime * 60.0);
	const double ContactHoldDecay = FMath::Pow(0.7, InDeltaTime * 60.0);

	// Frame-rate independent lerp alpha: converts a per-frame-at-60fps alpha
	// to dt-scaled alpha. All EMA smoothers must use this to behave consistently
	// across 30/60/120fps. Cost: one Pow (~2ns) per call. (.bak133.1)
	auto DtAlpha = [InDeltaTime](double Alpha60) -> double
	{
		return 1.0 - FMath::Pow(1.0 - Alpha60, InDeltaTime * 60.0);
	};

	// Performance stage timing (only when logging — zero cost in gameplay)
	double PerfT0 = 0, PerfT1 = 0, PerfT2 = 0, PerfT3 = 0, PerfT4 = 0, PerfT5 = 0, PerfT6 = 0;
	if (bDoLog) { PerfT0 = FPlatformTime::Seconds(); }

	// --- Manual reset (ABP emote transition) ---
	// ABP sets bRequestReset=true alongside bEnableAttachPins=true on emote start.
	// bResetConsumed prevents re-triggering while CopySettingsAtRuntime copies true.
	if (Settings.bRequestReset && !bResetConsumed)
	{
		ResetTemporalState();
		for (FVector& V : PrevEffectorFKPositions) { V = FVector::ZeroVector; }
		bResetConsumed = true;
		if (bDoLog) { LogV(TEXT("Sys"), 0, TEXT("MRES"), FVector::ZeroVector); DumpInventory(TEXT("MRES")); }
	}
	else if (!Settings.bRequestReset)
	{
		bResetConsumed = false; // re-arm when ABP clears the flag
	}

	// Pose discontinuity detection — auto-reset temporal state when source animation
	// changes significantly (emote transition, interruption, montage blend-in).
	// OnPlaybackReset is never called automatically by the IKRig framework, so we
	// self-detect by monitoring source effector FK positions frame-to-frame.
	// No body part moves > 20cm in one frame at 30fps during normal animation.
	{
		constexpr double DiscontinuityThresholdSq = 100.0 * 100.0; // 100cm — must clear aggressive emote hands (45cm@30fps, 84cm on frame hitch)
		bool bDiscontinuity = false;
		double MaxDeltaSq = 0.0;
		int32 TriggerEff = -1;

		const int32 NumEff = EffectorBoneIndices.Num();
		for (int32 i = 0; i < NumEff; ++i)
		{
			const int32 SrcBoneIdx = EffectorBoneIndices[i].Key;
			if (SrcBoneIdx == INDEX_NONE) { continue; }

			const FVector CurFK = InSourceGlobalPose[SrcBoneIdx].GetLocation();
			if (!PrevEffectorFKPositions[i].IsNearlyZero()) // skip first frame / post-manual-reset
			{
				const double DeltaSq = FVector::DistSquared(CurFK, PrevEffectorFKPositions[i]);
				if (DeltaSq > MaxDeltaSq)
				{
					MaxDeltaSq = DeltaSq;
					TriggerEff = i;
				}
				if (DeltaSq > DiscontinuityThresholdSq)
				{
					bDiscontinuity = true;
				}
			}
			PrevEffectorFKPositions[i] = CurFK;
		}

		if (bDiscontinuity)
		{
			if (bDoLog) { LogV(TEXT("Sys"), 0, TEXT("DISCON"), FVector::ZeroVector, FMath::Sqrt(MaxDeltaSq), (double)TriggerEff); }

			// Full temporal state reset — clears all EMA caches, filters, pair state.
			// Does NOT reset PrevEffectorFKPositions (already updated above for this frame).
			ResetTemporalState();
		}
	}

	// Cache the distance weight function pointer (mode doesn't change per frame)
	using WeightFn = double(*)(double, double, double);
	WeightFn CachedWeightFn;
	switch (Settings.DistanceWeightMode)
	{
	case ESpatialDistanceWeightMode::Linear:    CachedWeightFn = &RationalSmoothStepdown<1>; break;
	case ESpatialDistanceWeightMode::Quadratic: CachedWeightFn = &RationalSmoothStepdown<2>; break;
	case ESpatialDistanceWeightMode::Cubic:     CachedWeightFn = &RationalSmoothStepdown<3>; break;
	case ESpatialDistanceWeightMode::Quartic:   CachedWeightFn = &RationalSmoothStepdown<4>; break;
	default:                                    CachedWeightFn = &RationalSmoothStepdown<2>; break;
	}

	// --- Precompute volume transforms (once per frame, reused by all passes) ---
	auto DecomposeVolume = [](FCachedVolumeTransform& Out, const FTransform& BoneTfm,
		const FRetargetVolumeShape& Shape, ERetargetVolumeShapeType ShapeType)
	{
		const FQuat VolumeRot = BoneTfm.GetRotation() * FQuat(Shape.LocalRotationOffset);
		Out.Center = BoneTfm.TransformPosition(Shape.LocalCenterOffset);
		Out.AxisX = VolumeRot.GetAxisX();
		Out.AxisY = VolumeRot.GetAxisY();
		Out.AxisZ = VolumeRot.GetAxisZ();
		Out.Extents = Shape.HalfExtents + FVector(Shape.Padding);
		Out.MaxExtent = Out.Extents.GetMax();
		Out.ShapeType = ShapeType;
	};

	for (int32 i = 0; i < Settings.Effectors.Num(); ++i)
	{
		const FProximityEffector& Eff = Settings.Effectors[i];
		const auto& [SrcIdx, TgtIdx] = EffectorBoneIndices[i];
		if (SrcIdx != INDEX_NONE)
		{
			DecomposeVolume(CachedEffectorVolumes[2 * i], InSourceGlobalPose[SrcIdx],
				Eff.SourceVolume, Eff.ShapeType);
		}
		if (TgtIdx != INDEX_NONE)
		{
			DecomposeVolume(CachedEffectorVolumes[2 * i + 1], OutTargetGlobalPose[TgtIdx],
				Eff.TargetVolume, Eff.ShapeType);
		}
	}
	for (int32 i = 0; i < Settings.TrackingVolumes.Num(); ++i)
	{
		const FProximityTrackingVolume& Vol = Settings.TrackingVolumes[i];
		const auto& [SrcIdx, TgtIdx] = TrackingVolumeBoneIndices[i];
		if (SrcIdx != INDEX_NONE)
		{
			DecomposeVolume(CachedTrackingVolumes[2 * i], InSourceGlobalPose[SrcIdx],
				Vol.SourceVolume, Vol.ShapeType);
		}
		if (TgtIdx != INDEX_NONE)
		{
			DecomposeVolume(CachedTrackingVolumes[2 * i + 1], OutTargetGlobalPose[TgtIdx],
				Vol.TargetVolume, Vol.ShapeType);
		}
	}

	// Cache ground plane for this frame (shared by effectors AND pins).
	// AnimGraphPreUpdateMainThread() caches the component transform each frame (PIE/runtime).
	// In editor preview, CachedTargetComponentTransform stays Identity — transform is a no-op.
	if (Settings.bEnableFloor)
	{
		const FTransform InverseComponent = CachedTargetComponentTransform.Inverse();
		CachedPlanePoint = InverseComponent.TransformPosition(Settings.GroundPosition);
		CachedPlaneNormal = (InverseComponent.GetRotation() * FQuat(Settings.GroundRotation)).GetUpVector();
	}

#if WITH_EDITOR
	// Feed debug draw from runtime cache (trivial copy, single lock)
	{
		FScopeLock Lock(&DebugDataMutex);
		auto CopyToDebug = [](FProximityDebugVolume& OutDebug, const FCachedVolumeTransform& Cached)
		{
			OutDebug.Center = Cached.Center;
			OutDebug.AxisX = Cached.AxisX;
			OutDebug.AxisY = Cached.AxisY;
			OutDebug.AxisZ = Cached.AxisZ;
			OutDebug.HalfExtents = Cached.Extents;
			OutDebug.ShapeType = Cached.ShapeType;
			OutDebug.bValid = true;
		};

		for (int32 i = 0; i < Settings.Effectors.Num(); ++i)
		{
			const auto& [SrcIdx, TgtIdx] = EffectorBoneIndices[i];
			if (SrcIdx != INDEX_NONE && DebugDrawInfo.EffectorSourceVolumes.IsValidIndex(i))
			{
				CopyToDebug(DebugDrawInfo.EffectorSourceVolumes[i], CachedEffectorVolumes[2 * i]);
			}
			if (TgtIdx != INDEX_NONE && DebugDrawInfo.EffectorTargetVolumes.IsValidIndex(i))
			{
				CopyToDebug(DebugDrawInfo.EffectorTargetVolumes[i], CachedEffectorVolumes[2 * i + 1]);
			}
		}
		for (int32 i = 0; i < Settings.TrackingVolumes.Num(); ++i)
		{
			const auto& [SrcIdx, TgtIdx] = TrackingVolumeBoneIndices[i];
			if (SrcIdx != INDEX_NONE && DebugDrawInfo.TrackingSourceVolumes.IsValidIndex(i))
			{
				CopyToDebug(DebugDrawInfo.TrackingSourceVolumes[i], CachedTrackingVolumes[2 * i]);
			}
			if (TgtIdx != INDEX_NONE && DebugDrawInfo.TrackingTargetVolumes.IsValidIndex(i))
			{
				CopyToDebug(DebugDrawInfo.TrackingTargetVolumes[i], CachedTrackingVolumes[2 * i + 1]);
			}
		}
	}
#endif

	// Compact list of Tactile effector indices + source bone positions.
	// Avoids iterating all effectors (including Grounded/Structural) in engagement + contact inner loops.
	struct FTactileEff { int32 EffIdx; int32 SrcBoneIdx; };
	TArray<FTactileEff, TInlineAllocator<4>> TactileEffectors;
	for (int32 e = 0; e < Settings.Effectors.Num(); ++e)
	{
		if (Settings.Effectors[e].Category == EEffectorCategory::Tactile
			&& EffectorBoneIndices[e].Key != INDEX_NONE)
		{
			TactileEffectors.Add({e, EffectorBoneIndices[e].Key});
		}
	}

	// --- Pin displacement clustering: outer-scope delta array (filled inside pin block, consumed after) ---
	TArray<FVector, TInlineAllocator<8>> PinTotalDelta;

	// --- Attach Pins: volume-based proximity correction for root-attached bones ---
	// Self-contained 3-pass block (weight → accumulate → apply). Uses CachedTrackingVolumes
	// already decomposed above. Pins may be volumeless points or have their own volume.
	if (Settings.bEnableAttachPins && (AttachPinVolumePairs.Num() > 0 || AttachPinEffectorPairs.Num() > 0))
	{
		const int32 NumPins = Settings.AttachPins.Num();
		const int32 NumPinPairs = AttachPinVolumePairs.Num();
		const FTargetSkeleton& TargetSkeleton = InProcessor.GetTargetSkeleton();

		// Baseline: copy source position to target for all enabled pins.
		// CollectRetargetedBones blocks other ops from overwriting.
		for (int32 p = 0; p < NumPins; ++p)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[p];
			const int32 SrcIdx = AttachPinBoneIndices[p].Key;
			const int32 TgtIdx = AttachPinBoneIndices[p].Value;
			if (Pin.bEnabled && SrcIdx != INDEX_NONE && TgtIdx != INDEX_NONE)
			{
				OutTargetGlobalPose[TgtIdx].SetLocation(InSourceGlobalPose[SrcIdx].GetLocation());
			}
		}

		// Cache per-pin source/target positions and build per-pin cached volumes
		TArray<FVector, TInlineAllocator<8>> PinSrcPositions;
		TArray<FVector, TInlineAllocator<8>> PinTgtPositions;
		TArray<bool, TInlineAllocator<8>> PinActive; // false when source scale degenerate (prop fade-in)
		PinSrcPositions.SetNumUninitialized(NumPins);
		PinTgtPositions.SetNumUninitialized(NumPins);
		PinActive.SetNumUninitialized(NumPins);
		for (int32 p = 0; p < NumPins; ++p)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[p];
			const int32 SrcIdx = AttachPinBoneIndices[p].Key;
			const int32 TgtIdx = AttachPinBoneIndices[p].Value;

			// Auto-detect volume when ABP populates BoundsExtent but forgets bEnableVolume.
			// Threshold 100 = ~10cm²; avoids false positives on defaults/zeros.
			const bool bBoundsPopulated = Pin.BoundsExtent.SizeSquared() > 100.0;
			const bool bUseVolume = Pin.bEnableVolume || bBoundsPopulated;

			// Source position
			if (SrcIdx != INDEX_NONE)
			{
				PinSrcPositions[p] = InSourceGlobalPose[SrcIdx].GetLocation();

				// Guard against degenerate source scale (prop fade-in at scale 0).
				// Near-zero scale collapses child bones to parent position, producing
				// degenerate D&D directions, anti-pen pushes, and UVW coordinates.
				// Suppress all corrections until scale is valid.
				const FVector SrcScale = InSourceGlobalPose[SrcIdx].GetScale3D();
				const bool bScaleDegenerate = SrcScale.GetAbsMin() < 0.01;
				PinActive[p] = !bScaleDegenerate;
				if (bScaleDegenerate && PinFilters.IsValidIndex(p))
				{
					PinFilters[p].Reset(); // don't carry degenerate-frame state
				}

				// Build source pin volume if enabled (or auto-detected from populated bounds)
				PinHasVolume[p] = bUseVolume && !bScaleDegenerate;
				if (bUseVolume)
				{
					const FQuat SrcRot = InSourceGlobalPose[SrcIdx].GetRotation();
					FCachedVolumeTransform& SrcVol = PinSrcCachedVolumes[p];
					SrcVol.Center = PinSrcPositions[p] + SrcRot.RotateVector(Pin.BoundsOrigin);
					SrcVol.AxisX = SrcRot.GetAxisX();
					SrcVol.AxisY = SrcRot.GetAxisY();
					SrcVol.AxisZ = SrcRot.GetAxisZ();
					SrcVol.Extents = Pin.BoundsExtent;
					SrcVol.MaxExtent = FMath::Max(Pin.BoundsRadius, Pin.BoundsExtent.GetAbsMax());
					SrcVol.ShapeType = Pin.VolumeShape;

					if (bDoLog) { LogV(TEXT("Pin"), p, TEXT("VolC"), SrcVol.Center, Pin.BoundsOrigin.X, Pin.BoundsOrigin.Y, Pin.BoundsOrigin.Z); }
				}
			}
			else
			{
				PinSrcPositions[p] = FVector::ZeroVector;
				PinHasVolume[p] = false;
				PinActive[p] = false;
			}

			// Target position
			if (TgtIdx != INDEX_NONE)
			{
				PinTgtPositions[p] = OutTargetGlobalPose[TgtIdx].GetLocation();

				// Build target pin volume if enabled (or auto-detected from populated bounds)
				if (bUseVolume)
				{
					const FQuat TgtRot = OutTargetGlobalPose[TgtIdx].GetRotation();
					FCachedVolumeTransform& TgtVol = PinTgtCachedVolumes[p];
					TgtVol.Center = PinTgtPositions[p] + TgtRot.RotateVector(Pin.BoundsOrigin);
					TgtVol.AxisX = TgtRot.GetAxisX();
					TgtVol.AxisY = TgtRot.GetAxisY();
					TgtVol.AxisZ = TgtRot.GetAxisZ();
					TgtVol.Extents = Pin.BoundsExtent;
					TgtVol.MaxExtent = FMath::Max(Pin.BoundsRadius, Pin.BoundsExtent.GetAbsMax());
					TgtVol.ShapeType = Pin.VolumeShape;
				}
			}
			else
			{
				PinTgtPositions[p] = FVector::ZeroVector;
			}
		}

		// Zero per-pin accumulators
		FMemory::Memzero(PinAccumWeightedPos.GetData(), NumPins * sizeof(FVector));
		FMemory::Memzero(PinAccumWeight.GetData(), NumPins * sizeof(double));
		FMemory::Memzero(PinMaxW.GetData(), NumPins * sizeof(double));

		// --- Floor-anchor pre-detection ---
		// Pins that serve as support surfaces (character stands/sits ON them) should
		// resist D&D and anti-penetration displacement. Detection: any Grounded source
		// effector above the source pin bone → the pin is under a foot → anchor it.
		// This runs BEFORE D&D so the pin stays near its FK (animation-intended) position.
		TArray<double, TInlineAllocator<8>> PinFloorAnchor;
		PinFloorAnchor.Init(0.0, NumPins);
		{
			const int32 NumEffectorsLocal = Settings.Effectors.Num();
			for (int32 p = 0; p < NumPins; ++p)
			{
				if (!PinActive[p]) continue;
				const int32 SrcPinIdx = AttachPinBoneIndices[p].Key;
				if (SrcPinIdx == INDEX_NONE) continue;
				// Use volume center for floor anchor classification when available.
				// Bone position for root-attach props is at origin (feet level) → false anchor.
				// Volume center is at actual prop position (e.g. chest for hand-held cube).
				const FVector SrcPinPos = PinHasVolume[p]
					? PinSrcCachedVolumes[p].Center : PinSrcPositions[p];

				for (int32 e = 0; e < NumEffectorsLocal; ++e)
				{
					if (Settings.Effectors[e].Category != EEffectorCategory::Grounded) continue;
					const int32 SrcEffIdx = EffectorBoneIndices[e].Key;
					if (SrcEffIdx == INDEX_NONE) continue;
					const FVector SrcEffPos = InSourceGlobalPose[SrcEffIdx].GetLocation();
					const double SrcEffAbovePin = FVector::DotProduct(
						CachedPlaneNormal, SrcEffPos - SrcPinPos);
					if (SrcEffAbovePin > 0.0)
					{
						PinFloorAnchor[p] = 1.0;
						break;
					}
				}
				if (bDoLog && PinFloorAnchor[p] > 0.0)
				{
					LogV(TEXT("Pin"), p, TEXT("FlrAnc"), PinSrcPositions[p], PinFloorAnchor[p]);
				}
			}
		}

		// --- Pass 1: Weight ---
		for (int32 i = 0; i < NumPinPairs; ++i)
		{
			FAttachPinVolumePair& PVP = AttachPinVolumePairs[i];
			if (!PinActive[PVP.PinIdx])
			{
				PinPairWeights[i] = 0.0;
				PinSrcDistances[i] = 0.0;
				PVP.CachedSrcDir = FVector::ZeroVector;
				continue;
			}
			const FVector& SrcPinPos = PinSrcPositions[PVP.PinIdx];
			const FCachedVolumeTransform& SrcTrackVol = CachedTrackingVolumes[2 * PVP.VolumeIdx];
			const bool bHasVol = PinHasVolume[PVP.PinIdx];

			// Per-pin threshold: 0 = all volumes always contribute (1e6 effective)
			const double RawThreshold = (Settings.AttachPins[PVP.PinIdx].DistanceThreshold > 0.0)
				? Settings.AttachPins[PVP.PinIdx].DistanceThreshold : 1e6;

			// Threshold=0 fast path: skip bounding-sphere pre-gate + weight function (W=1.0 always)
			if (RawThreshold > 1e5)
			{
				if (bHasVol)
				{
					// Volume-to-volume for direction (more stable than center-to-center)
					const FCachedVolumeTransform& SrcPinVol = PinSrcCachedVolumes[PVP.PinIdx];
					FVector SurfPin, SurfTrack, Dir;
					double SignedDist;
					ComputeVolumeSurfacePointsCached(SrcPinVol, SrcTrackVol,
						SurfPin, SurfTrack, Dir, SignedDist);
					{
						// EMA on direction: damp single-frame flips when OBB support
						// transitions between faces. 0.5 blend = 1-frame half-life.
						const FVector NewDir = -Dir;
						PVP.CachedSrcDir = PVP.CachedSrcDir.IsNearlyZero()
							? NewDir
							: FMath::Lerp(PVP.CachedSrcDir, NewDir, 0.5).GetUnsafeNormal();
					}

					// Bone-to-surface distance (not gap) — consistent with RestDistanceRatio
					const FVector SrcVolSurface = ComputeSupportPointCached(SrcTrackVol, PVP.CachedSrcDir);
					PinSrcDistances[i] = FVector::Dist(SrcPinPos, SrcVolSurface);
				}
				else
				{
					// Point-to-volume distance (original path)
					const FVector DirFromVol = (SrcPinPos - SrcTrackVol.Center).GetSafeNormal();
					PVP.CachedSrcDir = PVP.CachedSrcDir.IsNearlyZero()
						? DirFromVol
						: FMath::Lerp(PVP.CachedSrcDir, DirFromVol, 0.5).GetUnsafeNormal();

					const FVector SrcVolSurface = DirFromVol.IsZero()
						? SrcTrackVol.Center
						: ComputeSupportPointCached(SrcTrackVol, DirFromVol);
					PinSrcDistances[i] = FVector::Dist(SrcPinPos, SrcVolSurface);
				}

				PinPairWeights[i] = 1.0;
				if (1.0 > PinMaxW[PVP.PinIdx])
				{
					PinMaxW[PVP.PinIdx] = 1.0;
				}
				continue;
			}

			const double ScaledThreshold = RawThreshold * PVP.AvgProportionScale;

			if (bHasVol)
			{
				// Volume-to-volume: bounding-sphere pre-gate uses both extents
				const FCachedVolumeTransform& SrcPinVol = PinSrcCachedVolumes[PVP.PinIdx];
				const double CenterDistSq = FVector::DistSquared(SrcPinVol.Center, SrcTrackVol.Center);
				const double OuterBound = ScaledThreshold + SrcPinVol.MaxExtent + SrcTrackVol.MaxExtent;
				if (CenterDistSq > OuterBound * OuterBound)
				{
					PinSrcDistances[i] = OuterBound;
					PinPairWeights[i] = 0.0;
					PVP.CachedSrcDir = FVector::ZeroVector;
					continue;
				}

				// Volume-to-volume for direction (more stable than center-to-center)
				FVector SurfPin, SurfTrack, Dir;
				double SignedDist;
				ComputeVolumeSurfacePointsCached(SrcPinVol, SrcTrackVol,
					SurfPin, SurfTrack, Dir, SignedDist);
				{
					const FVector NewDir = -Dir;
					PVP.CachedSrcDir = PVP.CachedSrcDir.IsNearlyZero()
						? NewDir
						: FMath::Lerp(PVP.CachedSrcDir, NewDir, 0.5).GetUnsafeNormal();
				}

				// Bone-to-surface distance for correction (not gap)
				const FVector SrcVolSurface = ComputeSupportPointCached(SrcTrackVol, PVP.CachedSrcDir);
				PinSrcDistances[i] = FVector::Dist(SrcPinPos, SrcVolSurface);

				// Weight still uses surface-to-surface gap for threshold gating
				const double W = CachedWeightFn(FMath::Max(SignedDist, 0.0), ScaledThreshold, Settings.DistHalfPointLambda);
				PinPairWeights[i] = W;
				if (W > PinMaxW[PVP.PinIdx])
				{
					PinMaxW[PVP.PinIdx] = W;
				}
			}
			else
			{
				// Point-to-volume: bounding-sphere pre-gate (pin has no extent)
				const double CenterDistSq = FVector::DistSquared(SrcPinPos, SrcTrackVol.Center);
				const double OuterBound = ScaledThreshold + SrcTrackVol.MaxExtent;
				if (CenterDistSq > OuterBound * OuterBound)
				{
					PinSrcDistances[i] = OuterBound;
					PinPairWeights[i] = 0.0;
					PVP.CachedSrcDir = FVector::ZeroVector;
					continue;
				}

				const FVector DirFromVol = (SrcPinPos - SrcTrackVol.Center).GetSafeNormal();
				PVP.CachedSrcDir = PVP.CachedSrcDir.IsNearlyZero()
					? DirFromVol
					: FMath::Lerp(PVP.CachedSrcDir, DirFromVol, 0.5).GetUnsafeNormal();
				const FVector SrcVolSurface = DirFromVol.IsZero()
					? SrcTrackVol.Center
					: ComputeSupportPointCached(SrcTrackVol, DirFromVol);
				const double SrcDist = FVector::Dist(SrcPinPos, SrcVolSurface);

				PinSrcDistances[i] = SrcDist;
				const double W = CachedWeightFn(FMath::Max(SrcDist, 0.0), ScaledThreshold, Settings.DistHalfPointLambda);
				PinPairWeights[i] = W;
				if (W > PinMaxW[PVP.PinIdx])
				{
					PinMaxW[PVP.PinIdx] = W;
				}
			}
		}

		// --- Pass 2: Accumulation ---
		for (int32 i = 0; i < NumPinPairs; ++i)
		{
			const FAttachPinVolumePair& PVP = AttachPinVolumePairs[i];
			double W = PinPairWeights[i];
			if (W < UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			// MinRelativeWeight smoothstep attenuation (same as effectors)
			{
				const double MaxW = PinMaxW[PVP.PinIdx];
				const double MinRelW = Settings.MinRelativeWeight;
				if (MaxW > UE_KINDA_SMALL_NUMBER && MinRelW > UE_KINDA_SMALL_NUMBER)
				{
					const double RelRatio = W / (MaxW * MinRelW);
					if (RelRatio < 1.0)
					{
						const double t = FMath::Clamp(RelRatio, 0.0, 1.0);
						W *= SmoothStep01(t); // smoothstep
						if (W < UE_KINDA_SMALL_NUMBER)
						{
							continue;
						}
					}
				}
			}

			// Compute ideal target position based on correction mode
			FVector IdealPos;

			const FVector& SrcPinPos = PinSrcPositions[PVP.PinIdx];
			const FCachedVolumeTransform& TgtTrackVol = CachedTrackingVolumes[2 * PVP.VolumeIdx + 1];
			const bool bHasVol = PinHasVolume[PVP.PinIdx];

			{
				const FVector& SrcDir = PVP.CachedSrcDir;
				if (SrcDir.IsZero())
				{
					IdealPos = PinTgtPositions[PVP.PinIdx];
				}
				else
				{
					// Rotate cached direction by volume bone rotation delta
					const FQuat SrcVolRot = InSourceGlobalPose[PVP.SrcVolBoneIdx].GetRotation();
					const FQuat TgtVolRot = OutTargetGlobalPose[PVP.TgtVolBoneIdx].GetRotation();
					const FQuat DeltaRot = TgtVolRot * SrcVolRot.Inverse();
					const FVector TgtDir = DeltaRot.RotateVector(SrcDir).GetSafeNormal();

					const FVector TgtTrackSurface = ComputeSupportPointCached(TgtTrackVol, TgtDir);
					IdealPos = TgtTrackSurface + TgtDir * PinSrcDistances[i] * PVP.RestDistanceRatio;
				}
			}

			// No feasibility clamping — root-attached bones have no IK chain
			IdealPos += PVP.RestCorrection;

			PinAccumWeightedPos[PVP.PinIdx] += W * IdealPos;
			PinAccumWeight[PVP.PinIdx] += W;
		}

		// --- Effector-relative passes (for bEffectorRelative pins) ---
		// Positions pin relative to nearby effectors (hands/feet) instead of body volumes.
		// Writes into the same per-pin accumulators — mutually exclusive with volume pairs.
		if (AttachPinEffectorPairs.Num() > 0)
		{
			const int32 NumEffPairs = AttachPinEffectorPairs.Num();
			TArray<double, TInlineAllocator<16>> EffPairWeights;
			EffPairWeights.SetNumUninitialized(NumEffPairs);

			// Pass 1: Weight from source effector-to-pin distance
			for (int32 i = 0; i < NumEffPairs; ++i)
			{
				FAttachPinEffectorPair& EPP = AttachPinEffectorPairs[i];
				const FVector& SrcPinPos = PinSrcPositions[EPP.PinIdx];
				const FVector SrcEffPos = InSourceGlobalPose[EPP.SrcEffBoneIdx].GetLocation();

				const FVector SrcVec = SrcPinPos - SrcEffPos;
				const double SrcDist = SrcVec.Size();

				{
					const FVector NewDir = (SrcDist > UE_KINDA_SMALL_NUMBER) ? (SrcVec / SrcDist) : FVector::ZeroVector;
					EPP.CachedSrcDir = (EPP.CachedSrcDir.IsNearlyZero() || NewDir.IsNearlyZero())
						? NewDir
						: FMath::Lerp(EPP.CachedSrcDir, NewDir, 0.5).GetUnsafeNormal();
				}
				EPP.CachedSrcDist = SrcDist;

				// Weight: use pin's DistanceThreshold if set, else all effectors contribute
				const double RawThreshold = (Settings.AttachPins[EPP.PinIdx].DistanceThreshold > 0.0)
					? Settings.AttachPins[EPP.PinIdx].DistanceThreshold : 1e6;
				const double ScaledThreshold = RawThreshold * EPP.AvgProportionScale;

				double W;
				if (ScaledThreshold > 1e5)
				{
					W = 1.0;
				}
				else
				{
					W = CachedWeightFn(SrcDist, ScaledThreshold, Settings.DistHalfPointLambda);
				}

				EffPairWeights[i] = W;
				if (W > PinMaxW[EPP.PinIdx])
				{
					PinMaxW[EPP.PinIdx] = W;
				}
			}

			// Pass 2: Accumulate ideal positions
			for (int32 i = 0; i < NumEffPairs; ++i)
			{
				const FAttachPinEffectorPair& EPP = AttachPinEffectorPairs[i];
				if (EPP.CachedSrcDir.IsZero())
				{
					continue;
				}

				// Weight cached from Pass 1
				double W = EffPairWeights[i];

				if (W < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				// MinRelativeWeight smoothstep attenuation
				{
					const double MaxW = PinMaxW[EPP.PinIdx];
					const double MinRelW = Settings.MinRelativeWeight;
					if (MaxW > UE_KINDA_SMALL_NUMBER && MinRelW > UE_KINDA_SMALL_NUMBER)
					{
						const double RelRatio = W / (MaxW * MinRelW);
						if (RelRatio < 1.0)
						{
							const double t = FMath::Clamp(RelRatio, 0.0, 1.0);
							W *= SmoothStep01(t);
							if (W < UE_KINDA_SMALL_NUMBER)
							{
								continue;
							}
						}
					}
				}

				// Compute ideal pin position from this effector's perspective
				const FVector TgtEffPos = OutTargetGlobalPose[EPP.TgtEffBoneIdx].GetLocation();
				const FQuat SrcEffRot = InSourceGlobalPose[EPP.SrcEffBoneIdx].GetRotation();
				const FQuat TgtEffRot = OutTargetGlobalPose[EPP.TgtEffBoneIdx].GetRotation();
				const FQuat DeltaRot = TgtEffRot * SrcEffRot.Inverse();
				const FVector TgtDir = DeltaRot.RotateVector(EPP.CachedSrcDir).GetSafeNormal();

				const FVector IdealPos = TgtEffPos + TgtDir * EPP.CachedSrcDist * EPP.RestDistRatio + EPP.RestCorrection;

				PinAccumWeightedPos[EPP.PinIdx] += W * IdealPos;
				PinAccumWeight[EPP.PinIdx] += W;
			}
		}

		// --- Cache pin source floor distances (one CSP call per pin, reused by floor accum + hard clamp) ---
		TArray<double, TInlineAllocator<8>> CachedPinSrcFloorDists;
		CachedPinSrcFloorDists.SetNumZeroed(NumPins);
		if (Settings.bEnableFloor)
		{
			for (int32 p = 0; p < NumPins; ++p)
			{
				const int32 SrcIdx = AttachPinBoneIndices[p].Key;
				if (SrcIdx == INDEX_NONE) continue;

				if (PinHasVolume.IsValidIndex(p) && PinHasVolume[p])
				{
					const FVector SrcSurf = ComputeSupportPointCached(PinSrcCachedVolumes[p], -CachedPlaneNormal);
					CachedPinSrcFloorDists[p] = FVector::DotProduct(CachedPlaneNormal, SrcSurf - CachedPlanePoint);
				}
				else
				{
					CachedPinSrcFloorDists[p] = FVector::DotProduct(CachedPlaneNormal,
						PinSrcPositions[p] - CachedPlanePoint);
				}
			}
		}

		// --- Pin floor accumulation (weighted vote, same principle as effector floor) ---
		if (Settings.bEnableFloor)
		{
			for (int32 p = 0; p < NumPins; ++p)
			{
				const FProximityAttachPin& Pin = Settings.AttachPins[p];
				if (!Pin.bEnabled || Pin.FloorCorrectionStrength < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				const int32 SrcIdx = AttachPinBoneIndices[p].Key;
				const int32 TgtIdx = AttachPinBoneIndices[p].Value;
				if (SrcIdx == INDEX_NONE || TgtIdx == INDEX_NONE)
				{
					continue;
				}

				const double SrcFloorDist = CachedPinSrcFloorDists[p];

				// Falloff weight: full below FloorFalloffOffset, smoothstep fade to zero at offset+distance
				double FloorWeight = 0.0;
				if (SrcFloorDist < Pin.FloorFalloffOffset)
				{
					FloorWeight = 1.0;
				}
				else if (Pin.FloorFalloffDistance > UE_KINDA_SMALL_NUMBER
					&& SrcFloorDist < Pin.FloorFalloffOffset + Pin.FloorFalloffDistance)
				{
					const double t = (SrcFloorDist - Pin.FloorFalloffOffset) / Pin.FloorFalloffDistance;
					FloorWeight = 1.0 - SmoothStep01(t); // inverted smoothstep
				}
				FloorWeight *= Pin.FloorCorrectionStrength;
				if (FloorWeight < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				// D&D principle: proportional above floor, absolute below
				const double ScaledDist = (SrcFloorDist >= 0.0)
					? SrcFloorDist * PinFloorDistanceRatios[p]
					: SrcFloorDist;

				// Target ideal height along floor normal
				const FVector TgtPinPos = OutTargetGlobalPose[TgtIdx].GetLocation();
				double BoneSurfOffset = 0.0;
				if (PinHasVolume[p])
				{
					const FVector TgtSurf = ComputeSupportPointCached(PinTgtCachedVolumes[p], -CachedPlaneNormal);
					BoneSurfOffset = FVector::DotProduct(CachedPlaneNormal, TgtPinPos - TgtSurf);
				}

				const double IdealBoneHeight = ScaledDist + BoneSurfOffset;
				const double CurrentBoneHeight = FVector::DotProduct(CachedPlaneNormal, TgtPinPos - CachedPlanePoint);
				const double HeightDelta = IdealBoneHeight - CurrentBoneHeight;

				const FVector FloorIdealPos = TgtPinPos + CachedPlaneNormal * HeightDelta;
				PinAccumWeightedPos[p] += FloorWeight * FloorIdealPos;
				PinAccumWeight[p] += FloorWeight;
			}
		}

		// --- Pin displacement clustering: cache FK positions + D&D-only delta ---
		TArray<FVector, TInlineAllocator<8>> PinFKPositions;
		PinFKPositions.SetNumZeroed(NumPins);
		PinTotalDelta.SetNumZeroed(NumPins);

		// --- Pass 3: Apply ---
		// Rotation + scale always write for all enabled pins.
		// Position: baseline source copy refined by volume proximity correction.
		for (int32 PinIdx = 0; PinIdx < NumPins; ++PinIdx)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[PinIdx];
			const auto& [SrcBoneIdx, TgtBoneIdx] = AttachPinBoneIndices[PinIdx];
			if (!Pin.bEnabled || TgtBoneIdx == INDEX_NONE || SrcBoneIdx == INDEX_NONE)
			{
				continue;
			}

			// Rotation: always (source copy with alpha)
			const FQuat SrcRot = InSourceGlobalPose[SrcBoneIdx].GetRotation();
			const FQuat CurTgtRot = OutTargetGlobalPose[TgtBoneIdx].GetRotation();
			const FQuat FinalRot = FQuat::Slerp(CurTgtRot, SrcRot, Pin.RotationAlpha);

			// Scale: always
			FVector FinalScale = OutTargetGlobalPose[TgtBoneIdx].GetScale3D();
			if (!FMath::IsNearlyEqual(Pin.BoneScale, 1.0))
			{
				FinalScale = FVector(Pin.BoneScale);
			}

			// Position: baseline is source copy (from above), corrected by volume proximity
			FVector FinalPos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
			PinFKPositions[PinIdx] = FinalPos;
			if (bDoLog) { LogV(TEXT("Pin"), PinIdx, TEXT("FK"), FinalPos); }
			const double AW = PinAccumWeight[PinIdx];
			if (AW >= UE_KINDA_SMALL_NUMBER)
			{
				const double MinW = Settings.MinAccumulatedWeight;
				double GateAlpha = 1.0;
				if (MinW > UE_KINDA_SMALL_NUMBER && AW < MinW)
				{
					const double t = FMath::Clamp(AW / MinW, 0.0, 1.0);
					GateAlpha = SmoothStep01(t);
				}

				const FVector BlendedIdeal = PinAccumWeightedPos[PinIdx] / AW;
				const double FinalAlpha = FMath::Min(AW, 1.0) * Settings.Alpha * GateAlpha;
				if (FinalAlpha >= UE_KINDA_SMALL_NUMBER)
				{
					const double AnchorReduction = 1.0 - PinFloorAnchor[PinIdx];
					FinalPos = FMath::Lerp(FinalPos, BlendedIdeal, FinalAlpha * Pin.TranslationAlpha * AnchorReduction);
				}
			}
			if (bDoLog) { LogV(TEXT("Pin"), PinIdx, TEXT("DnD"), FinalPos, AW); }
			PinTotalDelta[PinIdx] = FinalPos - PinFKPositions[PinIdx];

			const FTransform NewTfm(FinalRot, FinalPos, FinalScale);
			if (Pin.bPropagateToChildren)
			{
				TargetSkeleton.SetGlobalTransformAndUpdateChildren(TgtBoneIdx, NewTfm, OutTargetGlobalPose);
			}
			else
			{
				OutTargetGlobalPose[TgtBoneIdx] = NewTfm;
			}
		}

		// --- Pin reachability correction ---
		// When a pin is positioned too far for hand chains to reach from their
		// root (shoulder), shift the pin toward the character. Dual of pelvis
		// reachability: moves the prop instead of the character, avoiding
		// feet-stuck and COG issues on large characters.
		// Runs after D&D apply, before anti-pen (which prevents over-correction
		// from pushing the pin inside the body).
		for (int32 p = 0; p < NumPins; ++p)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[p];
			if (!Pin.bEnabled || !Pin.bEnableVolume
				|| !PinActive[p]
				|| Pin.ReachabilityCompensation < UE_KINDA_SMALL_NUMBER
				|| Pin.ContactWeight < UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const int32 TgtPinBone = AttachPinBoneIndices[p].Value;
			const int32 SrcPinBone = AttachPinBoneIndices[p].Key;
			if (TgtPinBone == INDEX_NONE || SrcPinBone == INDEX_NONE) continue;

			const FVector TgtPinPos = OutTargetGlobalPose[TgtPinBone].GetLocation();
			const FVector SrcPinPos = InSourceGlobalPose[SrcPinBone].GetLocation();

			if (bDoLog) { LogV(TEXT("Pin"), p, TEXT("PreR"), TgtPinPos); }

			FVector PinShift = FVector::ZeroVector;
			double ShiftWeight = 0.0;

			for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
			{
				// Only Tactile (hands) — not structural (pelvis) or grounded (feet)
				if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Tactile) continue;

				const FEffectorChainInfo& CI = EffectorChainInfos[EffIdx];
				if (CI.ChainRootIdx == INDEX_NONE || CI.ChainLength <= 0.0) continue;

				// Source proximity gate: is this hand actually near this pin in source?
				const int32 SrcEffBone = EffectorBoneIndices[EffIdx].Key;
				if (SrcEffBone == INDEX_NONE) continue;
				const FVector SrcEffPos = InSourceGlobalPose[SrcEffBone].GetLocation();
				const double ProximityGate = Pin.ContactThreshold * CI.AvgProportionScale * 3.0;
				if (FVector::DistSquared(SrcEffPos, SrcPinPos) > ProximityGate * ProximityGate) continue;

				// Target: can chain reach the pin? Pre-gate with squared, then sqrt only for deficit.
				const FVector ChainRootPos = OutTargetGlobalPose[CI.ChainRootIdx].GetLocation();
				const double TgtReachDistSq = FVector::DistSquared(ChainRootPos, TgtPinPos);
				if (TgtReachDistSq <= CI.ChainLength * CI.ChainLength) continue;
				const double TgtReachDist = FMath::Sqrt(TgtReachDistSq);
				const double TgtDeficit = TgtReachDist - CI.ChainLength;

				// Source-aware: subtract source's own deficit
				double EffectiveDeficit = TgtDeficit;
				if (CI.SrcChainRootIdx != INDEX_NONE && CI.SrcChainLength > UE_KINDA_SMALL_NUMBER)
				{
					const FVector SrcChainRoot = InSourceGlobalPose[CI.SrcChainRootIdx].GetLocation();
					const double SrcReachDist = FVector::Dist(SrcChainRoot, SrcPinPos);
					const double SrcDeficit = FMath::Max(0.0, SrcReachDist - CI.SrcChainLength);
					EffectiveDeficit = FMath::Max(0.0, TgtDeficit - SrcDeficit);
				}
				if (EffectiveDeficit <= UE_KINDA_SMALL_NUMBER) continue;

				// Shift pin toward chain root — vertical component only.
				// Preserves D&D's horizontal positioning while correcting
				// vertical proportional mismatch from FK retarget.
				const FVector ShiftDir = (ChainRootPos - TgtPinPos).GetSafeNormal();
				FVector Contribution = ShiftDir * EffectiveDeficit;
				Contribution.X = 0.0;
				Contribution.Y = 0.0;
				PinShift += Contribution;
				ShiftWeight += 1.0;
			}

			if (ShiftWeight > 0.0 && !PinShift.IsNearlyZero())
			{
				if (ShiftWeight > 1.0) PinShift /= ShiftWeight;

				// Scale: not a convergence rate (pose resets each frame).
				// Combined with pelvis reachability (0.8x) for total coverage.
				PinShift *= Pin.ReachabilityCompensation * 0.5;

				FTransform NewTfm = OutTargetGlobalPose[TgtPinBone];
				NewTfm.SetLocation(NewTfm.GetLocation() + PinShift);
				if (Pin.bPropagateToChildren)
				{
					TargetSkeleton.SetGlobalTransformAndUpdateChildren(
						TgtPinBone, NewTfm, OutTargetGlobalPose);
				}
				else
				{
					OutTargetGlobalPose[TgtPinBone] = NewTfm;
				}

				if (bDoLog) { LogV(TEXT("Pin"), p, TEXT("Reach"), OutTargetGlobalPose[TgtPinBone].GetLocation(), ShiftWeight, PinShift.Size()); }
			}
		}

		// --- Anti-penetration: push pin away from overlapping body volumes ---
		// Source-aware: if source also penetrates, allows target same absolute depth.
		// Runs after D&D apply, before filter — filter smooths the combined result.
		{
			const int32 NumVolumes = Settings.TrackingVolumes.Num();

			// --- Pin ancestry: which pins are bone-descendants of which parent pin ---
			// Computed per-frame for hot-compile iteration; cost trivial for 2-6 pins.
			// Used for engagement modulation: parent pins with held children resist push.
			TArray<TArray<int32, TInlineAllocator<4>>, TInlineAllocator<8>> PinDescendantPins;
			PinDescendantPins.SetNum(NumPins);
			for (int32 p = 0; p < NumPins; ++p)
			{
				if (!Settings.AttachPins[p].bPropagateToChildren) continue;
				const int32 ParentBone = AttachPinBoneIndices[p].Value;
				if (ParentBone == INDEX_NONE) continue;
				for (int32 q = 0; q < NumPins; ++q)
				{
					if (q == p) continue;
					const int32 ChildBone = AttachPinBoneIndices[q].Value;
					if (ChildBone == INDEX_NONE) continue;
					int32 Current = ChildBone;
					while (Current != INDEX_NONE)
					{
						if (Current == ParentBone) { PinDescendantPins[p].Add(q); break; }
						Current = TargetSkeleton.ParentIndices[Current];
					}
				}
			}

			// Diagnostic: dump pin bone indices and ancestry (once per recording)
			if (bDoLog)
			{
				for (int32 p = 0; p < NumPins; ++p)
				{
					const int32 PBone = AttachPinBoneIndices[p].Value;
					const int32 PParent = (PBone != INDEX_NONE && PBone < TargetSkeleton.ParentIndices.Num())
						? TargetSkeleton.ParentIndices[PBone] : INDEX_NONE;
					LogV(TEXT("Pin"), p, TEXT("Bone"),
						FVector((double)PBone, (double)PParent, (double)(Settings.AttachPins[p].bPropagateToChildren ? 1 : 0)),
						(double)PinDescendantPins[p].Num(),
						PinHasVolume[p] ? 1.0 : 0.0);
				}

				// Pin-to-effector cluster detection (informational).
				// Uses SOURCE volume center (not bone — drums have all bones at root).
				for (int32 p = 0; p < NumPins; ++p)
				{
					if (!PinHasVolume[p]) continue;
					const FCachedVolumeTransform& SrcPinVol = PinSrcCachedVolumes[p];
					if (SrcPinVol.MaxExtent < UE_KINDA_SMALL_NUMBER) continue;

					double BestDist = 1e10;
					int32 BestEffIdx = INDEX_NONE;
					for (int32 e = 0; e < Settings.Effectors.Num(); ++e)
					{
						const int32 SrcEffBone = EffectorBoneIndices[e].Key;
						if (SrcEffBone == INDEX_NONE) continue;
						const double Dist = FVector::Dist(SrcPinVol.Center,
							InSourceGlobalPose[SrcEffBone].GetLocation());
						if (Dist < BestDist)
						{
							BestDist = Dist;
							BestEffIdx = e;
						}
					}

					if (BestEffIdx != INDEX_NONE)
					{
						// Clust: X=volCenter-to-eff dist, Y=eff category, Z=dist/maxExtent ratio
						LogV(TEXT("Pin"), p, TEXT("Clust"),
							FVector(BestDist,
								(double)static_cast<int32>(Settings.Effectors[BestEffIdx].Category),
								BestDist / FMath::Max(SrcPinVol.MaxExtent, 1.0)),
							static_cast<double>(BestEffIdx), 0.0);
					}
				}
			}

			// TactileEffectors built at function scope (used by engagement + contact passes)

			// --- Pin engagement: effector proximity to pin or its descendant volumes ---
			// Physical observation heuristic: a prop being held by hands has "inertia."
			// Applies to ALL pins:
			//   Parent pins (bPropagateToChildren): hands on children → don't push parent
			//   Child/leaf pins: hands on me → don't push me (effector pipeline handles clearance)
			// Two detection paths:
			//   1. Descendant pins: hands near child pin volumes (multi-pin prop configs)
			//   2. Self volume: hands near THIS pin's own volume
			// Max across all checks: "at least one hand engaged" is enough to anchor.
			TArray<double, TInlineAllocator<8>> PinEngagement;
			PinEngagement.SetNumZeroed(NumPins);
			for (int32 p = 0; p < NumPins; ++p)
			{
				const FProximityAttachPin& PinP = Settings.AttachPins[p];
				if (!PinHasVolume[p]) continue;

				double BestEngagement = 0.0;

				// Path 1: descendant pin volumes (if multi-pin prop with bone descendants)
				for (int32 ChildPinIdx : PinDescendantPins[p])
				{
					if (!PinHasVolume[ChildPinIdx]) continue;

					const FCachedVolumeTransform& ChildSrcVol = PinSrcCachedVolumes[ChildPinIdx];
					const FProximityAttachPin& ChildPin = Settings.AttachPins[ChildPinIdx];
					const double Threshold = (ChildPin.ContactThreshold > UE_KINDA_SMALL_NUMBER)
						? ChildPin.ContactThreshold : ChildSrcVol.MaxExtent;
					if (Threshold < UE_KINDA_SMALL_NUMBER) continue;

					for (const FTactileEff& TE : TactileEffectors)
					{
						const FVector SrcHandPos = InSourceGlobalPose[TE.SrcBoneIdx].GetLocation();
						const double OuterBound = ChildSrcVol.MaxExtent + Threshold;
						const double DistSq = FVector::DistSquared(SrcHandPos, ChildSrcVol.Center);
						if (DistSq >= OuterBound * OuterBound) continue;

						FVector SurfDir;
						const double SurfDist = NearestSurfaceClearance(ChildSrcVol, SrcHandPos, SurfDir);
						const double FalloffDist = FMath::Max(0.0, SurfDist);
						const double T = FMath::Clamp(1.0 - FalloffDist / Threshold, 0.0, 1.0);
						BestEngagement = FMath::Max(BestEngagement, SmoothStep01(T));
					}
				}

				// Path 2: own volume — hands near THIS pin suppress its push.
				// For parent pins: moving the pin disrupts hand-to-child relationships.
				// For child pins: effector de-intersection already handles body clearance.
				{
					const FCachedVolumeTransform& SrcVol = PinSrcCachedVolumes[p];
					const double Threshold = (PinP.ContactThreshold > UE_KINDA_SMALL_NUMBER)
						? PinP.ContactThreshold : SrcVol.MaxExtent;
					if (Threshold > UE_KINDA_SMALL_NUMBER)
					{
						for (const FTactileEff& TE : TactileEffectors)
						{
							const FVector SrcHandPos = InSourceGlobalPose[TE.SrcBoneIdx].GetLocation();
							const double OuterBound = SrcVol.MaxExtent + Threshold;
							const double DistSq = FVector::DistSquared(SrcHandPos, SrcVol.Center);
							if (DistSq >= OuterBound * OuterBound) continue;

							FVector SurfDir;
							const double SurfDist = NearestSurfaceClearance(SrcVol, SrcHandPos, SurfDir);
							const double FalloffDist = FMath::Max(0.0, SurfDist);
							const double T = FMath::Clamp(1.0 - FalloffDist / Threshold, 0.0, 1.0);
							BestEngagement = FMath::Max(BestEngagement, SmoothStep01(T));
						}
					}
				}

				// Temporal hold: asymmetric EMA on engagement.
				// Rise fast (α=0.8): respond immediately when hand contacts pin.
				// Decay slow (α=0.08): hold engagement during brief hand departures
				// (drum strikes, wind-ups) so anti-pen doesn't spike.
				double HeldEngagement = BestEngagement;
				if (CachedPinEngagement.IsValidIndex(p))
				{
					const double Prev = CachedPinEngagement[p];
					const double Alpha = DtAlpha((BestEngagement >= Prev) ? 0.8 : 0.08);
					HeldEngagement = FMath::Lerp(Prev, BestEngagement, Alpha);
					CachedPinEngagement[p] = HeldEngagement;
				}
				PinEngagement[p] = HeldEngagement;

				if (bDoLog && HeldEngagement > UE_KINDA_SMALL_NUMBER)
				{
					// Engmt: X=held(used for damping), Y=descendantCount, Z=raw(instantaneous)
					LogV(TEXT("Pin"), p, TEXT("Engmt"), FVector(HeldEngagement, (double)PinDescendantPins[p].Num(), BestEngagement));
				}
			}

			for (int32 p = 0; p < NumPins; ++p)
			{
				const FProximityAttachPin& Pin = Settings.AttachPins[p];
				if (!Pin.bEnabled || !Pin.bEnableVolume
					|| !PinActive[p]
					|| Pin.PenetrationAvoidance < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				const int32 TgtIdx = AttachPinBoneIndices[p].Value;
				const int32 SrcIdx = AttachPinBoneIndices[p].Key;
				if (TgtIdx == INDEX_NONE || SrcIdx == INDEX_NONE)
				{
					continue;
				}

				// Rebuild target pin volume center (bone moved during D&D apply)
				const FQuat TgtRot = OutTargetGlobalPose[TgtIdx].GetRotation();
				FCachedVolumeTransform& TgtPinVol = PinTgtCachedVolumes[p];
				TgtPinVol.Center = OutTargetGlobalPose[TgtIdx].GetLocation() + TgtRot.RotateVector(Pin.BoundsOrigin);
				TgtPinVol.AxisX = TgtRot.GetAxisX();
				TgtPinVol.AxisY = TgtRot.GetAxisY();
				TgtPinVol.AxisZ = TgtRot.GetAxisZ();

				const FCachedVolumeTransform& SrcPinVol = PinSrcCachedVolumes[p];

				// Greedy sequential push: resolve each body volume in order, updating a
				// working copy of pin center after each push. Prevents overlapping body
				// volumes (spine + upper spine + pelvis) from stacking independent pushes.
				// Same pattern as effector de-intersection (line ~5774).
				// Uses local copy — PinTgtCachedVolumes[p] stays unmodified for later stages.
				FCachedVolumeTransform WorkingPinVol = TgtPinVol;
				FVector AccumPush = FVector::ZeroVector;

				for (int32 v = 0; v < NumVolumes; ++v)
				{
					const FCachedVolumeTransform& TgtBodyVol = CachedTrackingVolumes[2 * v + 1];
					if (TgtBodyVol.Extents.GetMin() < UE_KINDA_SMALL_NUMBER)
					{
						continue;
					}

					// Bounding-sphere early-out: skip expensive signed distance
					// computation when volumes are clearly separated
					const double CenterDistSq = FVector::DistSquared(WorkingPinVol.Center, TgtBodyVol.Center);
					const double IntersectBound = WorkingPinVol.MaxExtent + TgtBodyVol.MaxExtent;
					if (CenterDistSq > IntersectBound * IntersectBound)
					{
						continue;
					}

					// Target: pin vs body volume (using updated working copy center)
					FVector TgtSurfPin, TgtSurfBody, TgtDir;
					double TgtSignedDist;
					ComputeVolumeSurfacePointsCached(WorkingPinVol, TgtBodyVol,
						TgtSurfPin, TgtSurfBody, TgtDir, TgtSignedDist);

					if (TgtSignedDist >= 0.0)
					{
						continue; // No overlap on target
					}

					// Source: pin vs same body volume
					const FCachedVolumeTransform& SrcBodyVol = CachedTrackingVolumes[2 * v];
					if (SrcBodyVol.Extents.GetMin() < UE_KINDA_SMALL_NUMBER)
					{
						continue;
					}

					FVector SrcSurfPin, SrcSurfBody, SrcDir;
					double SrcSignedDist;
					ComputeVolumeSurfacePointsCached(SrcPinVol, SrcBodyVol,
						SrcSurfPin, SrcSurfBody, SrcDir, SrcSignedDist);

					// Proportional excess: pin is a world-space prop that doesn't scale
					// with the character. Use PIN extent ratio (≈1.0) not body extent
					// ratio (2-3×). Body ratio hides real excess: bigger body overlaps
					// more with same-sized prop, and that's a real mismatch to correct.
					// Source relationship is ground truth: reproduce source penetration
					// depth on target, not proportionally-inflated depth.
					const double TgtPenetration = -TgtSignedDist;
					const double SrcPenetration = FMath::Max(0.0, -SrcSignedDist);
					const double TgtPinScale = WorkingPinVol.MaxExtent;
					const double SrcPinScale = SrcPinVol.MaxExtent;
					const double ScaleRatio = (SrcPinScale > UE_KINDA_SMALL_NUMBER) ? (TgtPinScale / SrcPinScale) : 1.0;
					const double ScaledSrcPen = SrcPenetration * ScaleRatio;
					const double Excess = TgtPenetration - ScaledSrcPen;

					if (Excess > UE_KINDA_SMALL_NUMBER)
					{
						const FVector VolPush = (-TgtDir) * Excess;
						AccumPush += VolPush;

						// Update working copy so subsequent volumes see the
						// already-pushed position (prevents overlapping volume stacking)
						WorkingPinVol.Center += VolPush;
					}

					// Diagnostic: log per-volume penetration breakdown when excess is large
					// Also log when ScaleRatio eliminates what would have been large excess
					const double RawExcess = TgtPenetration - SrcPenetration;
					if (bDoLog && (Excess > 10.0 || RawExcess > 10.0))
					{
						// APxs: X=TgtPen, Y=ScaledSrcPen, Z=Excess, S1=volumeIdx, S2=ScaleRatio
						LogV(TEXT("Pin"), p, TEXT("APxs"), FVector(TgtPenetration, ScaledSrcPen, Excess), (double)v, ScaleRatio);
						// APtv: target body vol center + working pin vol center.X (post-push)
						LogV(TEXT("Pin"), p, TEXT("APtv"), TgtBodyVol.Center, WorkingPinVol.Center.X);
						// APsv: source body vol center + source pin vol center.X
						LogV(TEXT("Pin"), p, TEXT("APsv"), SrcBodyVol.Center, SrcPinVol.Center.X);
						// APte: target body extents + source body extents.X (volume SIZE comparison)
						LogV(TEXT("Pin"), p, TEXT("APte"), TgtBodyVol.Extents, SrcBodyVol.Extents.X);
						// APbp: target bone pos (pre-BoundsOrigin) + source bone pos.X
						LogV(TEXT("Pin"), p, TEXT("APbp"), PinTgtPositions[p], PinSrcPositions[p].X);
					}
				}

				if (!AccumPush.IsNearlyZero())
				{
					// EMA on push vector: damps OBB support-function magnitude
					// oscillation when pin OBB rotates with weapon animation.
					// α=0.15 normal, 0.05 on direction reversal (face-flip safety).
					// Engagement boost: when hands anchor the pin, decay stale push
					// faster — the anchoring signal says "stop pushing."
					FVector& Cached = CachedAntiPenPush[p];
					const double AnchorReduction = 1.0 - PinFloorAnchor[p];
					// Engagement damping: pins with nearby hands resist push, but body
					// clearance always has minimum authority. Engagement can suppress
					// prop displacement (D&D), but body anti-pen is a physical safety
					// constraint — the prop shouldn't be inside the body regardless
					// of hand proximity. Floor ensures proportional excess (already
					// source-aware) always partially corrects body overlap.
					const double EngagementDamping = FMath::Max(1.0 - PinEngagement[p], 0.25);
					const FVector RawPush = AccumPush * Pin.PenetrationAvoidance * 0.7 * AnchorReduction * EngagementDamping;
					FVector Push;
					if (Cached.IsNearlyZero())
					{
						Push = RawPush;
					}
					else
					{
						const double BaseAlpha = ((RawPush | Cached) >= 0.0) ? 0.15 : 0.05;
						// When engagement is active, boost decay so stale push clears
						// faster. Full engagement → α=0.5 (halves each frame, ~6 frames
						// to clear vs 12+ at 0.15). Smooth ramp via engagement strength.
						const double Alpha = FMath::Max(BaseAlpha, PinEngagement[p] * 0.5);
						Push = FMath::Lerp(Cached, RawPush, Alpha);
					}
					Cached = Push;
					FTransform NewTfm = OutTargetGlobalPose[TgtIdx];
					NewTfm.SetLocation(NewTfm.GetLocation() + Push);

					if (Pin.bPropagateToChildren)
					{
						TargetSkeleton.SetGlobalTransformAndUpdateChildren(TgtIdx, NewTfm, OutTargetGlobalPose);
					}
					else
					{
						OutTargetGlobalPose[TgtIdx] = NewTfm;
					}
					if (bDoLog) { LogV(TEXT("Pin"), p, TEXT("AP"), NewTfm.GetLocation(), Push.Size(), EngagementDamping); }
					// QProp: anti-pen displacement as quality metric (> 1cm)
					if (bDoLog && Push.Size() > 1.0) { LogV(TEXT("Pin"), p, TEXT("QProp"), NewTfm.GetLocation(), Push.Size(), 0.0, 0.0); }
				}
				else if (bDoLog)
				{
					LogV(TEXT("Pin"), p, TEXT("AP"), OutTargetGlobalPose[TgtIdx].GetLocation(), 0.0, 1.0 - PinEngagement[p]);
				}
			}
		}

		// --- Pin temporal smoothing (One Euro filter) ---
		// Smooths combined D&D + anti-pen output. Always-on pattern: feeds corrected
		// position when active, source-copy baseline when no correction.
		if (Settings.bEnableFiltering && !Settings.bDryRun && InDeltaTime > UE_KINDA_SMALL_NUMBER)
		{
			for (int32 p = 0; p < NumPins; ++p)
			{
				const FProximityAttachPin& Pin = Settings.AttachPins[p];
				const int32 TgtIdx = AttachPinBoneIndices[p].Value;
				if (!Pin.bEnabled || TgtIdx == INDEX_NONE || !PinFilters.IsValidIndex(p))
				{
					continue;
				}

				const FVector CurrentPos = OutTargetGlobalPose[TgtIdx].GetLocation();
				FVector FilteredPos = PinFilters[p].Update(CurrentPos, InDeltaTime, Settings.FilterSettings);

				// Cold-start blend: raw positions are deterministic (no oscillation).
				// Filter oscillates during warmup because velocity estimate is stale.
				// Blend from raw toward filtered as filter builds velocity history.
				if (FilterWarmupFrames > 0)
				{
					const float BlendT = 1.0f - (float)FilterWarmupFrames / 5.0f;
					FilteredPos = FMath::Lerp(CurrentPos, FilteredPos, BlendT);
				}

				if (bDoLog) { LogV(TEXT("Pin"), p, TEXT("PreF"), CurrentPos); LogV(TEXT("Pin"), p, TEXT("Filt"), FilteredPos); }

				// Pins always use filtered position — no airborne bypass.
				// Unlike effectors (feet need instant response when airborne), props
				// always benefit from temporal smoothing to absorb correction jitter.
				const FVector FinalFilteredPos = FilteredPos;

				FTransform NewTfm = OutTargetGlobalPose[TgtIdx];
				NewTfm.SetLocation(FinalFilteredPos);
				if (Pin.bPropagateToChildren)
				{
					TargetSkeleton.SetGlobalTransformAndUpdateChildren(TgtIdx, NewTfm, OutTargetGlobalPose);
				}
				else
				{
					OutTargetGlobalPose[TgtIdx] = NewTfm;
				}
			}
		}

		// --- Pin floor priority post-correction (post-filter) ---
		// Same pattern as effector floor priority (.bak48): overrides D&D dilution
		// by recomputing floor ideal at post-blend/post-filter position.
		if (Settings.bEnableFloor && !Settings.bDryRun)
		{
			for (int32 p = 0; p < NumPins; ++p)
			{
				const FProximityAttachPin& Pin = Settings.AttachPins[p];
				if (!Pin.bEnabled || Pin.FloorCorrectionStrength < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				const int32 TgtIdx = AttachPinBoneIndices[p].Value;
				if (TgtIdx == INDEX_NONE)
				{
					continue;
				}

				const double SrcFloorDist = CachedPinSrcFloorDists[p];

				// Falloff weight: full below offset, smoothstep fade to zero
				double FloorWeight = 0.0;
				if (SrcFloorDist < Pin.FloorFalloffOffset)
				{
					FloorWeight = 1.0;
				}
				else if (Pin.FloorFalloffDistance > UE_KINDA_SMALL_NUMBER
					&& SrcFloorDist < Pin.FloorFalloffOffset + Pin.FloorFalloffDistance)
				{
					const double t = (SrcFloorDist - Pin.FloorFalloffOffset) / Pin.FloorFalloffDistance;
					FloorWeight = 1.0 - SmoothStep01(t);
				}
				FloorWeight *= Pin.FloorCorrectionStrength;
				if (FloorWeight < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				// D&D principle: proportional above floor, absolute below
				const double ScaledDist = (SrcFloorDist >= 0.0)
					? SrcFloorDist * PinFloorDistanceRatios[p]
					: SrcFloorDist;

				// Build target surface offset at current (post-filter) position
				const FVector TgtPinPos = OutTargetGlobalPose[TgtIdx].GetLocation();
				double BoneSurfOffset = 0.0;
				if (PinHasVolume[p])
				{
					const FQuat TgtRot = OutTargetGlobalPose[TgtIdx].GetRotation();
					FCachedVolumeTransform TmpVol = PinTgtCachedVolumes[p];
					TmpVol.Center = TgtPinPos + TgtRot.RotateVector(Pin.BoundsOrigin);
					TmpVol.AxisX = TgtRot.GetAxisX();
					TmpVol.AxisY = TgtRot.GetAxisY();
					TmpVol.AxisZ = TgtRot.GetAxisZ();
					const FVector TgtSurf = ComputeSupportPointCached(TmpVol, -CachedPlaneNormal);
					BoneSurfOffset = FVector::DotProduct(CachedPlaneNormal, TgtPinPos - TgtSurf);
				}

				const double IdealBoneHeight = ScaledDist + BoneSurfOffset;
				const double CurrentBoneHeight = FVector::DotProduct(CachedPlaneNormal, TgtPinPos - CachedPlanePoint);
				const double HeightDelta = IdealBoneHeight - CurrentBoneHeight;

				FTransform NewTfm = OutTargetGlobalPose[TgtIdx];
				NewTfm.SetLocation(TgtPinPos + CachedPlaneNormal * HeightDelta * FloorWeight);
				if (Pin.bPropagateToChildren)
				{
					TargetSkeleton.SetGlobalTransformAndUpdateChildren(TgtIdx, NewTfm, OutTargetGlobalPose);
				}
				else
				{
					OutTargetGlobalPose[TgtIdx] = NewTfm;
				}
			}
		}

		// --- Hard floor clamp (source-aware safety net, post-filter) ---
		// Same principle as effector hard clamp: prevents pin from sinking through floor
		// beyond what source allows. Should rarely fire (floor accumulation handles most cases).
		if (Settings.bEnableFloor && !Settings.bDryRun)
		{
			for (int32 p = 0; p < NumPins; ++p)
			{
				const FProximityAttachPin& Pin = Settings.AttachPins[p];
				if (!Pin.bEnabled || Pin.FloorCorrectionStrength < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				const int32 TgtIdx = AttachPinBoneIndices[p].Value;
				const int32 SrcIdx = AttachPinBoneIndices[p].Key;
				if (TgtIdx == INDEX_NONE || SrcIdx == INDEX_NONE)
				{
					continue;
				}

				// Target pin bottom surface distance to floor
				FVector TgtLowest;
				if (PinHasVolume[p])
				{
					// Rebuild temp volume at current position for clamp check
					const FQuat TgtRot = OutTargetGlobalPose[TgtIdx].GetRotation();
					FCachedVolumeTransform TmpVol = PinTgtCachedVolumes[p];
					TmpVol.Center = OutTargetGlobalPose[TgtIdx].GetLocation() + TgtRot.RotateVector(Pin.BoundsOrigin);
					TgtLowest = ComputeSupportPointCached(TmpVol, -CachedPlaneNormal);
				}
				else
				{
					TgtLowest = OutTargetGlobalPose[TgtIdx].GetLocation();
				}
				const double TgtPen = FVector::DotProduct(CachedPlaneNormal, TgtLowest - CachedPlanePoint);

				// Source pin floor distance (from pre-cached array)
				const double SrcPen = CachedPinSrcFloorDists[p];

				// Source-aware clamp: if source is below floor, allow target same depth
				double ClampDelta = 0.0;
				if (SrcPen < 0.0)
				{
					if (TgtPen >= SrcPen)
					{
						continue; // within allowed depth
					}
					ClampDelta = SrcPen - TgtPen;
				}
				else if (TgtPen < 0.0)
				{
					ClampDelta = -TgtPen;
				}
				else
				{
					continue; // both above floor
				}

				FTransform NewTfm = OutTargetGlobalPose[TgtIdx];
				NewTfm.SetLocation(NewTfm.GetLocation() + CachedPlaneNormal * ClampDelta);
				if (Pin.bPropagateToChildren)
				{
					TargetSkeleton.SetGlobalTransformAndUpdateChildren(TgtIdx, NewTfm, OutTargetGlobalPose);
				}
				else
				{
					OutTargetGlobalPose[TgtIdx] = NewTfm;
				}
			}
		}

		// Log final pin positions (after D&D + anti-pen + filter + floor + clamp)
		if (bDoLog)
		{
			for (int32 p = 0; p < NumPins; ++p)
			{
				const int32 TgtIdx = AttachPinBoneIndices[p].Value;
				if (TgtIdx != INDEX_NONE)
				{
					LogV(TEXT("Pin"), p, TEXT("Final"), OutTargetGlobalPose[TgtIdx].GetLocation());
				}
			}
		}

		// Rebuild target pin volumes after correction (for contact enforcement).
		// The initial decomposition used pre-correction positions; contact/anti-pen/floor need post-correction.
		for (int32 p = 0; p < NumPins; ++p)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[p];
			if (!Pin.bEnabled || !Pin.bEnableVolume)
			{
				continue;
			}
			// Rebuild if contact, anti-penetration, or floor uses this pin's volume
			const bool bNeedsRebuild =
				(Pin.ContactWeight >= UE_KINDA_SMALL_NUMBER && Pin.ContactThreshold >= UE_KINDA_SMALL_NUMBER)
				|| Pin.PenetrationAvoidance >= UE_KINDA_SMALL_NUMBER
				|| Pin.FloorCorrectionStrength >= UE_KINDA_SMALL_NUMBER;
			if (!bNeedsRebuild)
			{
				continue;
			}
			const int32 TgtIdx = AttachPinBoneIndices[p].Value;
			if (TgtIdx == INDEX_NONE)
			{
				continue;
			}
			const FQuat TgtRot = OutTargetGlobalPose[TgtIdx].GetRotation();
			FCachedVolumeTransform& TgtVol = PinTgtCachedVolumes[p];
			TgtVol.Center = OutTargetGlobalPose[TgtIdx].GetLocation() + TgtRot.RotateVector(Pin.BoundsOrigin);
			TgtVol.AxisX = TgtRot.GetAxisX();
			TgtVol.AxisY = TgtRot.GetAxisY();
			TgtVol.AxisZ = TgtRot.GetAxisZ();
			// Extents, MaxExtent, ShapeType unchanged — only position/orientation updated
		}
	}

	const int32 NumPairs = PairStates.Num();
	const int32 NumEffectors = Settings.Effectors.Num();

	// Zero per-effector state (member arrays, no heap alloc)
	FMemory::Memzero(AccumWeightedPos.GetData(), NumEffectors * sizeof(FVector));
	FMemory::Memzero(AccumWeight.GetData(), NumEffectors * sizeof(double));
	FMemory::Memzero(EffectorGoals.GetData(), NumEffectors * sizeof(FIKRigGoal*));

	// Separate contact accumulators — contact is a post-correction layer, not a D&D competitor.
	// Local with inline allocator: no struct change, hot-compile safe.
	TArray<FVector, TInlineAllocator<8>> ContactAccumWeightedPos;
	TArray<double, TInlineAllocator<8>> ContactAccumWeight;
	ContactAccumWeightedPos.SetNumZeroed(NumEffectors);
	ContactAccumWeight.SetNumZeroed(NumEffectors);

	// Weapon contact CW accumulated separately — deferred until after intersection push
	// so post-filter reinforcement resists drift from the intersection-corrected position.
	TArray<double, TInlineAllocator<8>> WeaponContactWeight;
	WeaponContactWeight.SetNumZeroed(NumEffectors);

	// Pre-cache IK goal pointers: single pass replaces per-pair linear search in accumulation loops
	{
		TArray<FIKRigGoal>& Goals = GoalContainer.GetGoalArray();
		const TArray<FName>& BoneNames = InProcessor.GetTargetSkeleton().BoneNames;
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE)
			{
				continue;
			}
			const FName TargetBoneName = BoneNames[TgtBoneIdx];
			for (FIKRigGoal& G : Goals)
			{
				if (G.BoneName == TargetBoneName)
				{
					EffectorGoals[EffIdx] = &G;
					break;
				}
			}
		}
	}

	// Pre-build planted lookup for peer-grounded skip (previous frame's ground contact state).
	TArray<bool, TInlineAllocator<8>> EffIsPlanted;
	EffIsPlanted.SetNumZeroed(NumEffectors);
	for (const FGroundContactState& CS : GroundContactStates)
	{
		if (CS.EffectorIdx >= 0 && CS.EffectorIdx < NumEffectors)
		{
			EffIsPlanted[CS.EffectorIdx] = CS.bIsPlanted;
		}
	}

	// --- Cache source floor distances + floor weights (one CSP + smoothstep per effector) ---
	// Floor accumulation, filter blend, floor priority, and planting all need the same
	// floor-proximity smoothstep weight. Compute once here, read everywhere.
	// HOISTED: originally after landmark accumulation. Moved here so CachedFloorWeight
	// is available for per-volume floor Z integration in the body-volume DnD loop.
	TArray<double, TInlineAllocator<8>> CachedSrcFloorDists;
	CachedSrcFloorDists.SetNumZeroed(NumEffectors);
	TArray<double, TInlineAllocator<8>> CachedFloorWeight;
	CachedFloorWeight.SetNumZeroed(NumEffectors);
	// Per-effector cached touching decision from FloorWeight block — shared threshold
	// with FloorWeight gate (PropOffset) so planting and floor correction agree. (.bak132.3)
	TArray<bool, TInlineAllocator<8>> CachedSrcTouching;
	CachedSrcTouching.Init(false, NumEffectors);
	// Snapshot previous-frame FloorWeight state BEFORE the FloorWeight loop overwrites it.
	// The One Euro filter reset (line ~7697) needs the true previous-frame value — without
	// this snapshot, the toggle detection compares current vs current and never fires.
	// This was the root cause of 2-5cm pops on FloorWeight transitions, especially visible
	// on tall thin characters where HeightDelta is large. (.bak132.3 fix)
	TArray<bool, TInlineAllocator<8>> WasFloorWeightActive;
	WasFloorWeightActive.Init(false, NumEffectors);
	if (PreviousFloorWeightActive.Num() == NumEffectors)
	{
		for (int32 i = 0; i < NumEffectors; ++i) { WasFloorWeightActive[i] = PreviousFloorWeightActive[i]; }
	}
	if (PreviousGroundedFloorZ.Num() != NumEffectors)
	{
		PreviousGroundedFloorZ.SetNumZeroed(NumEffectors);
	}
	if (RateLimiterWasTouching.Num() != NumEffectors)
	{
		RateLimiterWasTouching.SetNum(NumEffectors);
		for (int32 i = 0; i < NumEffectors; ++i) { RateLimiterWasTouching[i] = false; }
	}
	if (GroundedAirborneTimer.Num() != NumEffectors)
	{
		GroundedAirborneTimer.SetNum(NumEffectors);
		for (double& T : GroundedAirborneTimer) { T = 10.0; } // "long airborne" — match ResetTemporalState, no false hysteresis on first frame
	}
	if (PreviousFloorWeightActive.Num() != NumEffectors)
	{
		PreviousFloorWeightActive.SetNum(NumEffectors);
		for (int32 i = 0; i < NumEffectors; ++i) { PreviousFloorWeightActive[i] = false; }
	}
	// Per-effector floor support direction: normally straight down (-CachedPlaneNormal).
	// For Grounded effectors with toe bone and previous-frame contact type, bias toward
	// heel (backward) or toe (forward) so the floor reference tracks the actual contact
	// point rather than the geometric volume center. (.bak132.3 B3)
	TArray<FVector, TInlineAllocator<8>> FloorSupportDir;
	FloorSupportDir.Init(-CachedPlaneNormal, NumEffectors);
	// Compute pitch-based bias from CURRENT frame ankle/toe positions — no lag.
	// Previous code used ContactState.ContactType (previous frame's confirmed value) → 3-frame
	// total lag from physical contact to biased support direction. Pitch is purely positional,
	// doesn't need velocity, so we can compute it here before FloorWeight. (.bak132.3 #6)
	for (const FGroundContactState& CS : GroundContactStates)
	{
		if (CS.EffectorIdx < 0 || CS.EffectorIdx >= NumEffectors) continue;
		if (CS.SrcToeBoneIdx == INDEX_NONE) continue;

		const int32 SrcBoneIdx = EffectorBoneIndices[CS.EffectorIdx].Key;
		if (SrcBoneIdx == INDEX_NONE) continue;

		const FVector AnklePos = InSourceGlobalPose[SrcBoneIdx].GetLocation();
		const FVector ToePos = InSourceGlobalPose[CS.SrcToeBoneIdx].GetLocation();

		// Pitch from toe-ankle height differential
		const double ToeRelHeight = FVector::DotProduct(CachedPlaneNormal, ToePos - AnklePos);
		constexpr double PitchThreshold = 1.5;
		const double ScaledPitch = PitchThreshold * FloorProportionScale[CS.EffectorIdx];

		// Only bias for clear heel/toe pitch — skip if flat or ambiguous
		if (FMath::Abs(ToeRelHeight) <= ScaledPitch) continue;

		const FVector FootFwd = (ToePos - AnklePos).GetSafeNormal();
		const FVector TangentFwd = (FootFwd - CachedPlaneNormal * FVector::DotProduct(CachedPlaneNormal, FootFwd)).GetSafeNormal();
		if (TangentFwd.IsNearlyZero()) continue;

		if (ToeRelHeight > ScaledPitch)
		{
			// Heel contact: toe elevated → bias backward
			FloorSupportDir[CS.EffectorIdx] = (-CachedPlaneNormal - TangentFwd * 0.3).GetSafeNormal();
		}
		else
		{
			// Toe contact: heel elevated → bias forward
			FloorSupportDir[CS.EffectorIdx] = (-CachedPlaneNormal + TangentFwd * 0.3).GetSafeNormal();
		}
	}

	if (Settings.bEnableFloor)
	{
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			if (SrcBoneIdx == INDEX_NONE) continue;

			const FCachedVolumeTransform& SrcEffVol = CachedEffectorVolumes[2 * EffIdx];
			const FVector SrcFootSurface = ComputeSupportPointCached(SrcEffVol, FloorSupportDir[EffIdx]);
			double SrcFloorDist = FVector::DotProduct(CachedPlaneNormal, SrcFootSurface - CachedPlanePoint);
			// Toe enhancement: use MIN(ankle, toe) so CachedSrcTouching matches planting's
			// two-signal gate. Without this, tiptoeing (toe on floor, ankle above) causes desync:
			// rate limiter zeros GroundedFloorZ while planting engages. (.bak132.3)
			for (const FGroundContactState& CS : GroundContactStates)
			{
				if (CS.EffectorIdx == EffIdx && CS.SrcToeBoneIdx != INDEX_NONE)
				{
					const FVector ToePos = InSourceGlobalPose[CS.SrcToeBoneIdx].GetLocation();
					const double ToeFloorDist = FVector::DotProduct(CachedPlaneNormal, ToePos - CachedPlanePoint);
					SrcFloorDist = FMath::Min(SrcFloorDist, ToeFloorDist);
					break;
				}
			}
			CachedSrcFloorDists[EffIdx] = SrcFloorDist;

			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			// Grounded: binary at offset (no ramp). Partial weight × large proportional
			// HeightDelta creates intermediate attractors — feet hover instead of
			// following FK arc then snapping to floor at contact. (.bak131)
			const double EffFalloffDist = (Eff.Category == EEffectorCategory::Grounded)
				? 0.0 : Eff.FloorFalloffDistance;

			// (.bak132.1: proportional floor thresholds — scale activation by volume size)
			const double PropOffset = Eff.FloorFalloffOffset * FloorProportionScale[EffIdx];
			// Hysteresis band: proportional with absolute minimum. Source animation noise
			// (dance bounces, idle shifts) is ~2-4cm regardless of foot size. Proportional
			// scaling for activation threshold is correct; hysteresis guards against noise
			// amplitude which is body-motion-derived, not foot-size-derived. (.bak132.4)
			constexpr double MinHysteresisBand = 3.0; // cm — absolute floor
			const double HysteresisBand = FMath::Max(MinHysteresisBand, 3.0 * FloorProportionScale[EffIdx]);
			// Cache touching decision using PropOffset — same threshold as FloorWeight gate.
			// Shared by planting and rate limiter so they agree on "is foot on floor?" (.bak132.3)
			// Time-based hysteresis extension for Grounded: keep the wider threshold for
			// 150ms after last touching. Prevents the dead zone where a 2+ frame bounce
			// kills PreviousFloorWeightActive and the re-engagement threshold drops from
			// PropOffset+Band to PropOffset (3cm dead zone on rosebro). Not a feedback loop
			// — timer decays independently of correction state. (.bak132.8)
			if (Eff.Category == EEffectorCategory::Grounded)
			{
				if (PreviousFloorWeightActive[EffIdx])
					GroundedAirborneTimer[EffIdx] = 0.0;
				else
					GroundedAirborneTimer[EffIdx] += InDeltaTime;
			}
			const bool bHysteresisActive = PreviousFloorWeightActive[EffIdx]
				|| (Eff.Category == EEffectorCategory::Grounded && GroundedAirborneTimer[EffIdx] < 0.15);
			CachedSrcTouching[EffIdx] = SrcFloorDist < PropOffset
				+ (bHysteresisActive ? HysteresisBand : 0.0);
			if (SrcFloorDist < PropOffset)
			{
				CachedFloorWeight[EffIdx] = 1.0;
			}
			// Grounded hysteresis: if correction was recently active, maintain it
			// within band above Offset. Uses bHysteresisActive (same condition as
			// CachedSrcTouching) so FloorWeight and CachedSrcTouching stay synchronized.
			// Timer-based extension avoids the PreviousGroundedFloorZ feedback loop while
			// covering the bounce-return dead zone. (.bak131.2, .bak132.1, .bak132.8)
			else if (Eff.Category == EEffectorCategory::Grounded
				&& bHysteresisActive
				&& SrcFloorDist < PropOffset + HysteresisBand)
			{
				CachedFloorWeight[EffIdx] = 1.0;
			}
			else if (EffFalloffDist > UE_KINDA_SMALL_NUMBER
				&& SrcFloorDist < PropOffset + EffFalloffDist)
			{
				const double t = (SrcFloorDist - PropOffset) / EffFalloffDist;
				CachedFloorWeight[EffIdx] = 1.0 - SmoothStep01(t);
			}

			// Update decoupled hysteresis flag from THIS frame's FloorWeight decision.
			PreviousFloorWeightActive[EffIdx] = CachedFloorWeight[EffIdx] > UE_KINDA_SMALL_NUMBER;
		}
	}

	// --- Floor-pin detection: which pin (if any) acts as floor for each effector? ---
	// Two-tier floor: Pin → world floor (existing), Effector → pin bone (this block).
	// Uses pin BONE position (not volume surface) as floor reference — the bone is
	// at the prop's base/platform, while the volume may extend far above (e.g., Segway
	// volume covers wheels→handlebars, but you stand on the platform near the bone).
	// Conditions: pin has volume, effector above pin bone on both source and target.
	// Per-effector: each foot independently picks its floor reference.
	TArray<int32, TInlineAllocator<8>> EffFloorPinIdx;
	EffFloorPinIdx.Init(INDEX_NONE, NumEffectors);
	TArray<FVector, TInlineAllocator<8>> EffFloorRefPoint;
	EffFloorRefPoint.Init(CachedPlanePoint, NumEffectors);

	const int32 NumFloorPins = Settings.bEnableAttachPins ? Settings.AttachPins.Num() : 0;
	int32 PelvisSeatPinIdx = INDEX_NONE; // Outer scope — used by seated floor weight boost downstream
	if (Settings.bEnableFloor && NumFloorPins > 0)
	{
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			// Only Grounded effectors (feet) use pin-as-floor. Tactile (hands) never
			// floor-constrain to a prop base. Structural (pelvis) needs separate seated
			// detection — standing pelvis 80cm above pin is not a seat relationship.
			if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Grounded) continue;

			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (SrcBoneIdx == INDEX_NONE || TgtBoneIdx == INDEX_NONE) continue;

			const FVector TgtEffPos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
			double BestPinBoneHeight = -1e10;
			int32 BestPinIdx = INDEX_NONE;
			FVector BestTgtPinPos = FVector::ZeroVector;
			FVector BestSrcPinPos = FVector::ZeroVector;

			for (int32 p = 0; p < NumFloorPins; ++p)
			{
				if (!PinHasVolume[p]) continue;
				const int32 TgtPinIdx = AttachPinBoneIndices[p].Value;
				const int32 SrcPinIdx = AttachPinBoneIndices[p].Key;
				if (TgtPinIdx == INDEX_NONE || SrcPinIdx == INDEX_NONE) continue;

				// Pin bone position — the prop's base/platform reference
				const FVector TgtPinPos = OutTargetGlobalPose[TgtPinIdx].GetLocation();
				const FVector SrcPinPos = InSourceGlobalPose[SrcPinIdx].GetLocation();

				// 1. Target effector must be above pin bone
				const double EffAbovePin = FVector::DotProduct(
					CachedPlaneNormal, TgtEffPos - TgtPinPos);
				if (EffAbovePin < 0.0) continue;

				// 2. Source ground truth: source effector must also be above source pin bone
				const FVector SrcEffPos = InSourceGlobalPose[SrcBoneIdx].GetLocation();
				const double SrcEffAbovePin = FVector::DotProduct(
					CachedPlaneNormal, SrcEffPos - SrcPinPos);
				if (SrcEffAbovePin < 0.0) continue;

				// Pick highest qualifying pin (closest base under effector)
				const double PinBoneHeight = FVector::DotProduct(
					CachedPlaneNormal, TgtPinPos - CachedPlanePoint);
				if (PinBoneHeight > BestPinBoneHeight)
				{
					BestPinBoneHeight = PinBoneHeight;
					BestPinIdx = p;
					BestTgtPinPos = TgtPinPos;
					BestSrcPinPos = SrcPinPos;
				}
			}

			if (BestPinIdx != INDEX_NONE)
			{
				EffFloorPinIdx[EffIdx] = BestPinIdx;
				EffFloorRefPoint[EffIdx] = BestTgtPinPos;

				// Override source floor distance: eff surface → pin bone position
				const FCachedVolumeTransform& SrcEffVol = CachedEffectorVolumes[2 * EffIdx];
				const FVector SrcFootSurface = ComputeSupportPointCached(
					SrcEffVol, -CachedPlaneNormal);
				CachedSrcFloorDists[EffIdx] = FVector::DotProduct(
					CachedPlaneNormal, SrcFootSurface - BestSrcPinPos);

				if (bDoLog)
				{
					LogV(TEXT("Eff"), EffIdx, TEXT("FlrPin"),
						BestTgtPinPos, BestPinBoneHeight,
						CachedSrcFloorDists[EffIdx],
						static_cast<double>(BestPinIdx));
				}
			}
		}

		// --- Seated detection: Structural effector (pelvis) on pin volume surface ---
		// Physical heuristic: sitting on a drum stool, chair, vehicle seat, bike saddle.
		// Unlike Grounded (just needs "above pin bone"), Structural needs proximity to
		// the pin volume surface — pelvis 80cm above a drum is standing, not sitting.
		// When seated: pelvis anchors to pin surface, limb solvers get stable root.
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Structural) continue;

			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (SrcBoneIdx == INDEX_NONE || TgtBoneIdx == INDEX_NONE) continue;

			const FVector SrcPelvisPos = InSourceGlobalPose[SrcBoneIdx].GetLocation();
			const FVector TgtPelvisPos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();

			double BestSeatDist = 1e10;
			int32 BestPinIdx = INDEX_NONE;
			FVector BestTgtSeatSurface = FVector::ZeroVector;
			FVector BestSrcSeatSurface = FVector::ZeroVector;

			for (int32 p = 0; p < NumFloorPins; ++p)
			{
				if (!PinHasVolume[p]) continue;
				const int32 TgtPinIdx = AttachPinBoneIndices[p].Value;
				const int32 SrcPinIdx = AttachPinBoneIndices[p].Key;
				if (TgtPinIdx == INDEX_NONE || SrcPinIdx == INDEX_NONE) continue;

				const FCachedVolumeTransform& SrcPinVol = PinSrcCachedVolumes[p];
				if (SrcPinVol.MaxExtent < UE_KINDA_SMALL_NUMBER) continue;

				// 1. Source pelvis must be above source pin volume center
				const double SrcAbovePin = FVector::DotProduct(
					CachedPlaneNormal, SrcPelvisPos - SrcPinVol.Center);
				if (SrcAbovePin < 0.0) continue;

				// 2. Source pelvis must be CLOSE to pin surface (sitting, not standing)
				FVector SurfDir;
				const double SrcSurfDist = NearestSurfaceClearance(SrcPinVol, SrcPelvisPos, SurfDir);
				// Threshold: proportional to pin size. Within 1.5x MaxExtent = seated.
				const double SeatThreshold = SrcPinVol.MaxExtent * 1.5;
				if (SrcSurfDist > SeatThreshold) continue;

				// 3. Target pelvis must be above target pin volume center
				const FCachedVolumeTransform& TgtPinVol = PinTgtCachedVolumes[p];
				const double TgtAbovePin = FVector::DotProduct(
					CachedPlaneNormal, TgtPelvisPos - TgtPinVol.Center);
				if (TgtAbovePin < 0.0) continue;

				// 4. Foot interposition gate: if a grounded effector (foot) is between
				// pelvis and pin surface, pelvis is STANDING on the prop, not sitting.
				// Same interposition principle as pair gate (line ~5682).
				const FVector SrcPinTop = ComputeSupportPointCached(SrcPinVol, CachedPlaneNormal);
				const double SrcPinTopHeight = FVector::DotProduct(
					CachedPlaneNormal, SrcPinTop - CachedPlanePoint);
				const double SrcPelvisHeight = FVector::DotProduct(
					CachedPlaneNormal, SrcPelvisPos - CachedPlanePoint);

				bool bFootInterposing = false;
				double InterposingFootHeight = 0.0;
				for (int32 e = 0; e < Settings.Effectors.Num(); ++e)
				{
					if (Settings.Effectors[e].Category != EEffectorCategory::Grounded) continue;
					const int32 SrcFootBone = EffectorBoneIndices[e].Key;
					if (SrcFootBone == INDEX_NONE) continue;

					const double SrcFootHeight = FVector::DotProduct(
						CachedPlaneNormal,
						InSourceGlobalPose[SrcFootBone].GetLocation() - CachedPlanePoint);

					// Foot is interposing if between pin surface and pelvis.
					// Tolerance: foot can be slightly below pin top (standing on edge).
					const double InterposTolerance = SrcPinVol.MaxExtent * 0.3;
					if (SrcFootHeight > (SrcPinTopHeight - InterposTolerance)
						&& SrcFootHeight < SrcPelvisHeight)
					{
						bFootInterposing = true;
						InterposingFootHeight = SrcFootHeight;
						break;
					}
				}

				if (bFootInterposing)
				{
					if (bDoLog)
					{
						LogV(TEXT("Pelv"), 0, TEXT("StandOn"),
							FVector(SrcPelvisHeight, SrcPinTopHeight, InterposingFootHeight),
							SrcSurfDist, static_cast<double>(p));
					}
					continue; // Standing on prop, not sitting
				}

				// Pick closest qualifying pin (most likely the actual seat)
				if (SrcSurfDist < BestSeatDist)
				{
					BestSeatDist = SrcSurfDist;
					BestPinIdx = p;
					// Seat contact = pelvis volume BOTTOM (where butt meets seat).
					// Body-geometry-driven: uses effector volume, not pin volume top.
					// Big-butt → lower bottom → pelvis bone sits higher. Physically correct.
					const FCachedVolumeTransform& SrcPelvVol = CachedEffectorVolumes[2 * EffIdx];
					const FCachedVolumeTransform& TgtPelvVol = CachedEffectorVolumes[2 * EffIdx + 1];
					BestTgtSeatSurface = ComputeSupportPointCached(TgtPelvVol, -CachedPlaneNormal);
					BestSrcSeatSurface = ComputeSupportPointCached(SrcPelvVol, -CachedPlaneNormal);
				}
			}

			if (BestPinIdx != INDEX_NONE)
			{
				PelvisSeatPinIdx = BestPinIdx;
				EffFloorPinIdx[EffIdx] = BestPinIdx;
				EffFloorRefPoint[EffIdx] = BestTgtSeatSurface;

				// Override source floor distance: pelvis bone to pin seat surface
				CachedSrcFloorDists[EffIdx] = FVector::DotProduct(
					CachedPlaneNormal, SrcPelvisPos - BestSrcSeatSurface);

				if (bDoLog)
				{
					LogV(TEXT("Pelv"), 0, TEXT("Seat"),
						BestTgtSeatSurface, BestSeatDist,
						CachedSrcFloorDists[EffIdx],
						static_cast<double>(BestPinIdx));
				}
			}
		}

		// Seated floor suppression for legs: handled below via reach gate
		// (after FloorWeight *= Eff.FloorCorrectionStrength, uses PelvisSeatPinIdx).
		// Seat detection + PelvisSeatPinIdx remain available for downstream consumers.
	}

	// --- Pre-compute floor height delta for Grounded effectors ---
	// Used by per-volume floor Z integration: each body-volume vote gets its normal
	// component replaced with this floor-derived Z, so all volumes agree on height.
	// Same math as the floor DnD loop (HeightDelta), computed here before body-volume DnD.
	TArray<double, TInlineAllocator<8>> CachedFloorHeightDelta;
	CachedFloorHeightDelta.SetNumZeroed(NumEffectors);
	if (Settings.bEnableFloor)
	{
		for (const FEffectorFloorState& FloorState : EffectorFloorStates)
		{
			const int32 EffIdx = FloorState.EffectorIdx;
			if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Grounded) continue;
			// Always compute HeightDelta for Grounded — rate limiter needs a valid
			// target even when FloorWeight=0 (single-frame CachedSrcTouching flicker).
			// Without this, flicker frame gets HeightDelta=0, rate limiter ramps toward 0,
			// and the FK passthrough position (proportionally wrong) shows through. (.bak132.4)

			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE) continue;

			const double SrcFloorDist = CachedSrcFloorDists[EffIdx];
			const double ScaledDist = (SrcFloorDist >= 0.0)
				? SrcFloorDist * FloorState.FloorDistanceRatio
				: SrcFloorDist;

			const FVector TgtEffBonePos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
			const FCachedVolumeTransform& TgtEffVol = CachedEffectorVolumes[2 * EffIdx + 1];
			const FVector TgtFootSurface = ComputeSupportPointCached(TgtEffVol, FloorSupportDir[EffIdx]);

			const double BoneSurfOffset = FVector::DotProduct(
				CachedPlaneNormal, TgtEffBonePos - TgtFootSurface);
			const double IdealBoneHeight = ScaledDist + BoneSurfOffset;
			const double CurrentBoneHeight = FVector::DotProduct(
				CachedPlaneNormal, TgtEffBonePos - EffFloorRefPoint[EffIdx]);

			CachedFloorHeightDelta[EffIdx] = IdealBoneHeight - CurrentBoneHeight;
		}
	}

	if (bDoLog) { PerfT1 = FPlatformTime::Seconds(); }

	// --- Weight pass: compute source distances, weights, and max-per-effector ---
	// Bounding-sphere pre-gate skips expensive volume-pair distance for distant combinations.
	FMemory::Memzero(MaxEffectorW.GetData(), NumEffectors * sizeof(double));
	for (int32 i = 0; i < NumPairs; ++i)
	{
		const FProximityPairState& State = PairStates[i];

		// Structural effectors (pelvis) skip volume D&D — floor correction via IK goal only.
		// PelvisMotionOp + PelvisVolumeOp already handle volume-based pelvis matching.
		if (Settings.Effectors[State.EffectorIdx].Category == EEffectorCategory::Structural)
		{
			SrcDistances[i] = 0.0;
			PairWeights[i] = 0.0;
			continue;
		}

		// bak128: peer grounded skip removed. Post-bak127, Grounded floor Z bypasses
		// AW entirely — peer volumes don't affect floor correction. The skip was only
		// suppressing de-intersection, causing foot clipping during cross-body motion.

		const FCachedVolumeTransform& SrcEff = CachedEffectorVolumes[2 * State.EffectorIdx];
		const FCachedVolumeTransform& SrcVol = CachedTrackingVolumes[2 * State.VolumeIdx];

		// Scale DistanceThreshold by target/source proportion so one value works across skeleton sizes
		const double ScaledThreshold = Settings.DistanceThreshold * EffectorChainInfos[State.EffectorIdx].AvgProportionScale;

		// Cheap center-to-center pre-gate: if centers are farther than threshold + both max extents,
		// the surface distance is guaranteed beyond threshold (zero weight).
		const double CenterDistSq = FVector::DistSquared(SrcEff.Center, SrcVol.Center);
		const double OuterBound = ScaledThreshold + SrcEff.MaxExtent + SrcVol.MaxExtent;
		if (CenterDistSq > OuterBound * OuterBound)
		{
			SrcDistances[i] = OuterBound; // conservative overestimate, safe for intersection check
			PairWeights[i] = 0.0;
			continue;
		}

		const double SrcDist = ComputeVolumePairDistanceCached(SrcEff, SrcVol);
		SrcDistances[i] = SrcDist;
		const double ClampedDist = FMath::Max(SrcDist, 0.0);
		double W = CachedWeightFn(ClampedDist, ScaledThreshold, Settings.DistHalfPointLambda);
		W *= Settings.Effectors[State.EffectorIdx].Weight;
		PairWeights[i] = W;
		if (W > MaxEffectorW[State.EffectorIdx])
		{
			MaxEffectorW[State.EffectorIdx] = W;
		}
	}

	// --- Accumulation pass: each pair contributes W*IdealPos to its effector ---
	// No sort needed — accumulation is order-independent (sum of W*Pos).
	// Pre-cache per-volume DeltaRot (TgtVolRot * SrcVolRot.Inverse()) to avoid
	// recomputing the same quat multiply for every pair sharing a volume.
	const int32 NumVolsForCache = Settings.TrackingVolumes.Num();
	TArray<FQuat, TInlineAllocator<16>> VolumeDeltaRots;
	VolumeDeltaRots.SetNumUninitialized(NumVolsForCache);
	for (int32 v = 0; v < NumVolsForCache; ++v)
	{
		const int32 SrcBoneIdx = TrackingVolumeBoneIndices[v].Key;
		const int32 TgtBoneIdx = TrackingVolumeBoneIndices[v].Value;
		if (SrcBoneIdx != INDEX_NONE && TgtBoneIdx != INDEX_NONE)
		{
			const FQuat SrcRot = InSourceGlobalPose[SrcBoneIdx].GetRotation();
			const FQuat TgtRot = OutTargetGlobalPose[TgtBoneIdx].GetRotation();
			VolumeDeltaRots[v] = TgtRot * SrcRot.Inverse();
		}
		else
		{
			VolumeDeltaRots[v] = FQuat::Identity;
		}
	}

	// Per-effector feasibility cache (refreshed when EffectorIdx changes)
	FVector FeasRootPos = FVector::ZeroVector;
	double FeasChainLenSq = 0.0;
	double FeasSlackBoundSq = 0.0;
	double FeasSlackDist = 0.0;
	bool bFeasEnabled = false;
	int32 FeasCurEffIdx = INDEX_NONE;
	for (int32 i = 0; i < NumPairs; ++i)
	{
		const FProximityPairState& State = PairStates[i];
		const double SrcDist = SrcDistances[i];
		double W = PairWeights[i];

		// Skip pairs with negligible absolute weight
		if (W < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// Smoothstep attenuation for relative weight (replaces binary cutoff).
		// Pairs near the threshold are smoothly attenuated instead of abruptly dropped,
		// preventing weighted-centroid jumps when the dominant volume switches.
		{
			const double MaxW = MaxEffectorW[State.EffectorIdx];
			const double MinRelW = Settings.MinRelativeWeight;
			if (MaxW > UE_KINDA_SMALL_NUMBER && MinRelW > UE_KINDA_SMALL_NUMBER)
			{
				const double RelRatio = W / (MaxW * MinRelW);
				if (RelRatio < 1.0)
				{
					const double t = FMath::Clamp(RelRatio, 0.0, 1.0);
					W *= SmoothStep01(t); // smoothstep
					if (W < UE_KINDA_SMALL_NUMBER)
					{
						continue;
					}
				}
			}
		}

		// --- Compute ideal target position based on selected algorithm ---
		FVector IdealTargetPos;

		// Cached volume refs for this pair
		const FCachedVolumeTransform& SrcEff = CachedEffectorVolumes[2 * State.EffectorIdx];
		const FCachedVolumeTransform& TgtEff = CachedEffectorVolumes[2 * State.EffectorIdx + 1];
		const FCachedVolumeTransform& SrcVol = CachedTrackingVolumes[2 * State.VolumeIdx];
		const FCachedVolumeTransform& TgtVol = CachedTrackingVolumes[2 * State.VolumeIdx + 1];

		{
			// Direction + Distance Match
			FVector SrcDirWorld = SrcEff.Center - SrcVol.Center;
			const double SrcCenterDistSq = SrcDirWorld.SizeSquared();

			if (SrcCenterDistSq < UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
			{
				IdealTargetPos = OutTargetGlobalPose[State.TgtEffectorBoneIdx].GetLocation();
			}
			else
			{
				SrcDirWorld *= FMath::InvSqrt(SrcCenterDistSq);

				const FQuat& DeltaRot = VolumeDeltaRots[State.VolumeIdx];
				const FVector TgtWorldDir = DeltaRot.RotateVector(SrcDirWorld).GetSafeNormal();

				if (Settings.Effectors[State.EffectorIdx].Category == EEffectorCategory::Grounded)
				{
					// Center-to-center: shape-independent proportional placement.
					// Eliminates volume-shape amplification on extreme proportions.
					const double SrcCenterDist = FMath::Sqrt(SrcCenterDistSq);
					const FVector IdealCenterPos = TgtVol.Center
						+ TgtWorldDir * SrcCenterDist * State.RestCenterDistRatio;
					const double DirDot = FVector::DotProduct(State.RestCenterTgtWorldDir, TgtWorldDir);
					const double CorrFade = FMath::Max(0.0, DirDot);
					const FQuat CorrRot = FQuat::FindBetweenNormals(
						State.RestCenterTgtWorldDir, TgtWorldDir);
					FVector RotatedCorr = CorrRot.RotateVector(State.RestCenterCorrection) * CorrFade;
					// Project correction onto floor tangent plane for Grounded effectors.
					// Vertical placement comes from floor DnD — the rotated correction's
					// floor-normal component amplifies when the chain goes perpendicular
					// to the floor (calf horizontal → 36cm correction projects vertically).
					RotatedCorr -= CachedPlaneNormal
						* FVector::DotProduct(RotatedCorr, CachedPlaneNormal);
					IdealTargetPos = IdealCenterPos + RotatedCorr;

					if (bDoLog)
					{
						TCHAR BrkStage[8];
						FCString::Sprintf(BrkStage, TEXT("B%d"), State.VolumeIdx);
						LogV(TEXT("DnDV"), State.EffectorIdx, BrkStage,
							TgtVol.Center, SrcCenterDist, State.RestCenterDistRatio, DirDot);
					}
				}
				else
				{
					// Surface-to-surface: contact-aware for Tactile effectors.
					const double SrcSurfaceDist = SrcDistances[i];

					const FVector TgtVolSurface = ComputeSupportPointCached(TgtVol, TgtWorldDir);
					const double AvgScale = State.RestDistanceRatio;
					const FVector IdealSurfacePos = TgtVolSurface + TgtWorldDir * SrcSurfaceDist * AvgScale;

					const FVector TgtEffBonePos = OutTargetGlobalPose[State.TgtEffectorBoneIdx].GetLocation();
					const FVector NearSurfaceRelBone = ComputeSupportPointCached(TgtEff, -TgtWorldDir)
						- TgtEffBonePos;

					IdealTargetPos = IdealSurfacePos - NearSurfaceRelBone + State.RestCorrection;
				}
			}
		}

		// Grounded: strip per-volume Z, use FK Z as baseline + floor correction.
		// Body volumes only contribute tangent-plane (XY) offsets for feet.
		// FK Z is proportionally correct (chain mapping, P2). Floor adds correction.
		// ALL volumes agree on Z at ALL FloorW values — no lift-off transition jitter.
		if (Settings.Effectors[State.EffectorIdx].Category == EEffectorCategory::Grounded)
		{
			const int32 EffIdx = State.EffectorIdx;
			const FVector FKBonePos = OutTargetGlobalPose[
				EffectorBoneIndices[EffIdx].Value].GetLocation();

			// Strip volume's normal-axis offset relative to FK
			const double VolNormalDelta = FVector::DotProduct(
				IdealTargetPos - FKBonePos, CachedPlaneNormal);

			// Floor correction: proportional height delta, modulated by proximity
			const double FloorCorrection = CachedFloorWeight[EffIdx]
				* CachedFloorHeightDelta[EffIdx];

			// Replace volume Z with: FK Z + floor correction
			IdealTargetPos -= CachedPlaneNormal * (VolNormalDelta - FloorCorrection);
		}

		// Feasibility soft weight falloff (per-effector cache refresh)
		if (State.EffectorIdx != FeasCurEffIdx)
		{
			FeasCurEffIdx = State.EffectorIdx;
			bFeasEnabled = false;
			if (State.IKChainRootIdx != INDEX_NONE && State.IKChainLength > 0.0)
			{
				FeasRootPos = OutTargetGlobalPose[State.IKChainRootIdx].GetLocation();
				FeasChainLenSq = State.IKChainLength * State.IKChainLength;
				const double SlackBound = State.IKChainLength * (1.0 + Settings.FeasibilityReachSlack);
				FeasSlackBoundSq = SlackBound * SlackBound;
				FeasSlackDist = SlackBound - State.IKChainLength;
				bFeasEnabled = true;
			}
		}

		double FeasW = 1.0;
		if (bFeasEnabled)
		{
			const double DistSq = FVector::DistSquared(IdealTargetPos, FeasRootPos);
			if (DistSq > FeasChainLenSq)
			{
				if (DistSq >= FeasSlackBoundSq)
				{
					FeasW = 0.0;
				}
				else if (FeasSlackDist > UE_KINDA_SMALL_NUMBER)
				{
					const double Overshoot = FMath::Sqrt(DistSq) - State.IKChainLength;
					const double T = Overshoot / FeasSlackDist;
					FeasW = (1.0 - T) * (1.0 - T) * (1.0 + 2.0 * T); // C1-continuous smoothstep
				}
			}
		}
		const double FinalW = W * FeasW;

		// Per-volume D&D diagnostic: which volumes pull Grounded effectors where
		if (bDoLog && Settings.Effectors[State.EffectorIdx].Category == EEffectorCategory::Grounded)
		{
			TCHAR VolStage[8];
			FCString::Sprintf(VolStage, TEXT("V%d"), State.VolumeIdx);
			// XYZ = IdealTargetPos, S1 = FinalW, S2 = CenterRDR, S3 = |CenterCorr|
			LogV(TEXT("DnDV"), State.EffectorIdx, VolStage, IdealTargetPos,
				FinalW, State.RestCenterDistRatio, State.RestCenterCorrection.Size());
		}

		// accumulate weighted contribution
		AccumWeightedPos[State.EffectorIdx] += FinalW * IdealTargetPos;
		AccumWeight[State.EffectorIdx] += FinalW;
	}

	// --- Landmark accumulation pass ---
	// Landmarks contribute to the same weighted accumulators as tracking volumes, blending naturally.
	// Distance is measured from effector volume surface (not bone center) so hand landmarks
	// activate at fingertip proximity. A cheap bone-center bounding-sphere pre-gate rejects
	// distant pairs before the more expensive surface-point computation.

#if WITH_EDITOR
	// Track which landmarks actually accumulated weight (for debug bActive flag)
	TArray<bool, TInlineAllocator<16>> LandmarkAccumulated;
	LandmarkAccumulated.SetNumZeroed(Settings.Landmarks.Num());
#endif
	if (Settings.bEnableLandmarks)
	for (int32 i = 0; i < LandmarkPairStates.Num(); ++i)
	{
		const FLandmarkPairState& LPS = LandmarkPairStates[i];
		const FProximityLandmark& Lmk = Settings.Landmarks[LPS.LandmarkIdx];

		// Source landmark world position
		const FVector SrcLmkWorld = InSourceGlobalPose[LPS.SrcLmkBoneIdx].TransformPosition(Lmk.SourceLocalOffset);
		const FVector SrcEffBonePos = InSourceGlobalPose[LPS.SrcEffBoneIdx].GetTranslation();

		// Scale DistanceThreshold by target/source proportion for this effector
		const double LmkScaledThreshold = Settings.DistanceThreshold * EffectorChainInfos[LPS.EffectorIdx].AvgProportionScale;
		const double EffectiveSrcRadius = FMath::Min(Lmk.Radius, LmkScaledThreshold);

		// Cheap bone-center pre-gate: if bone center is outside threshold + max volume extent,
		// no landmark weight is possible. Uses global threshold (not Radius) so landmarks
		// activate whenever effectors are in range — Radius only shapes weight falloff.
		const FCachedVolumeTransform& SrcEffVol = CachedEffectorVolumes[2 * LPS.EffectorIdx];
		const double SrcBoneLmkDistSq = FVector::DistSquared(SrcEffBonePos, SrcLmkWorld);
		const double SrcOuterBound = LmkScaledThreshold + SrcEffVol.MaxExtent;
		if (SrcBoneLmkDistSq > SrcOuterBound * SrcOuterBound)
		{
			continue;
		}

		// Surface point toward landmark (fingertips, not wrist)
		const FVector SrcToLmk = SrcLmkWorld - SrcEffBonePos;
		const double SrcToLmkLenSq = SrcToLmk.SizeSquared();
		const FVector SrcToLmkDir = (SrcToLmkLenSq > UE_KINDA_SMALL_NUMBER)
			? SrcToLmk * FMath::InvSqrt(SrcToLmkLenSq) : FVector::ZeroVector;
		const FVector SrcEffSurface = SrcToLmkDir.IsZero()
			? SrcEffBonePos
			: ComputeSupportPointCached(SrcEffVol, SrcToLmkDir);

		// Source-side gate (squared distance from surface to landmark — uses scaled threshold)
		const double SrcDistSq = FVector::DistSquared(SrcEffSurface, SrcLmkWorld);
		if (SrcDistSq > LmkScaledThreshold * LmkScaledThreshold)
		{
			continue;
		}

		const double SrcDist = FMath::Sqrt(SrcDistSq);

		// Weight: source-side falloff × landmark weight × effector weight × boost.
		// Driven purely by source distance — the source animation is ground truth.
		// Target-side distance is NOT used for weight: the target hand isn't near the landmark
		// yet (that's why we need the correction), so target proximity would create a
		// chicken-and-egg deadlock.
		// Landmarks use a fixed lambda=0.5 (half-weight at 50% of Radius).
		// The global DistHalfPointLambda=0.15 is tuned for DistanceThreshold=70cm volumes —
		// with Radius=5cm it puts the half-weight at 0.75cm, making landmarks dead by 2.5cm.
		constexpr double kLandmarkLambda = 0.5;
		double W = CachedWeightFn(SrcDist, EffectiveSrcRadius, kLandmarkLambda);
		W *= Lmk.Weight * Settings.Effectors[LPS.EffectorIdx].Weight * Settings.LandmarkWeightMultiplier;

		if (W < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// Smoothstep attenuation for relative weight (same as volume pairs)
		{
			const double MaxW = MaxEffectorW[LPS.EffectorIdx];
			const double MinRelW = Settings.MinRelativeWeight;
			if (MaxW > UE_KINDA_SMALL_NUMBER && MinRelW > UE_KINDA_SMALL_NUMBER)
			{
				const double RelRatio = W / (MaxW * MinRelW);
				if (RelRatio < 1.0)
				{
					const double t = FMath::Clamp(RelRatio, 0.0, 1.0);
					W *= SmoothStep01(t);
					if (W < UE_KINDA_SMALL_NUMBER)
					{
						continue;
					}
				}
			}
		}

		// --- Target computations deferred to here (only run for pairs that pass weight check) ---
		const FVector ResolvedTgtOffset = Lmk.TargetLocalOffset.IsZero()
			? AutoLandmarkTargetOffsets[LPS.LandmarkIdx]
			: Lmk.TargetLocalOffset;
		const FVector TgtLmkWorld = OutTargetGlobalPose[LPS.TgtLmkBoneIdx].TransformPosition(ResolvedTgtOffset);
		const FVector TgtEffBonePos = OutTargetGlobalPose[LPS.TgtEffBoneIdx].GetTranslation();

		// Direction from effector bone toward landmark
		const FVector TgtToLmk = TgtLmkWorld - TgtEffBonePos;
		const double TgtToLmkLenSq = TgtToLmk.SizeSquared();
		const FVector TgtToLmkDir = (TgtToLmkLenSq > UE_KINDA_SMALL_NUMBER)
			? TgtToLmk * FMath::InvSqrt(TgtToLmkLenSq) : FVector::ZeroVector;

		// Compute ideal position based on correction mode
		FVector IdealTargetPos;

		// Negate TgtToLmkDir for bone←landmark direction
		const FVector TgtAwayDir = -TgtToLmkDir;

		if (TgtAwayDir.IsZero())
		{
			IdealTargetPos = TgtEffBonePos; // effector is on top of landmark — no correction
		}
		else
		{
			// Scale source surface distance by average proportion factor
			const double ScaledDist = SrcDist * LPS.AvgProportionScale;
			IdealTargetPos = TgtLmkWorld + TgtAwayDir * ScaledDist;
		}

		// Feasibility soft weight falloff
		double LmkFeasW = 1.0;
		{
			const FEffectorChainInfo& ChainInfo = EffectorChainInfos[LPS.EffectorIdx];
			if (ChainInfo.ChainRootIdx != INDEX_NONE && ChainInfo.ChainLength > 0.0)
			{
				const FVector LmkFeasRoot = OutTargetGlobalPose[ChainInfo.ChainRootIdx].GetLocation();
				const double DistSq = FVector::DistSquared(IdealTargetPos, LmkFeasRoot);
				const double ChainLenSq = ChainInfo.ChainLength * ChainInfo.ChainLength;
				if (DistSq > ChainLenSq)
				{
					const double SlackBound = ChainInfo.ChainLength * (1.0 + Settings.FeasibilityReachSlack);
					const double SlackBoundSq = SlackBound * SlackBound;
					if (DistSq >= SlackBoundSq)
					{
						LmkFeasW = 0.0;
					}
					else
					{
						const double SlackDist = SlackBound - ChainInfo.ChainLength;
						if (SlackDist > UE_KINDA_SMALL_NUMBER)
						{
							const double Overshoot = FMath::Sqrt(DistSq) - ChainInfo.ChainLength;
							const double T = Overshoot / SlackDist;
							LmkFeasW = (1.0 - T) * (1.0 - T) * (1.0 + 2.0 * T); // C1-continuous smoothstep
						}
					}
				}
			}
		}
		const double FinalLmkW = W * LmkFeasW;

		// Accumulate
		AccumWeightedPos[LPS.EffectorIdx] += FinalLmkW * IdealTargetPos;
		AccumWeight[LPS.EffectorIdx] += FinalLmkW;
		if (W > MaxEffectorW[LPS.EffectorIdx])
		{
			MaxEffectorW[LPS.EffectorIdx] = W;
		}
#if WITH_EDITOR
		LandmarkAccumulated[LPS.LandmarkIdx] = true;
#endif
	}

#if WITH_EDITOR
	// Batch debug data for all pairs under a single lock
	{
		FScopeLock Lock(&DebugDataMutex);
		for (int32 i = 0; i < NumPairs; ++i)
		{
			if (!DebugDrawInfo.Pairs.IsValidIndex(i))
			{
				continue;
			}
			const double W = PairWeights[i];
			if (W < UE_KINDA_SMALL_NUMBER
				|| W < MaxEffectorW[PairStates[i].EffectorIdx] * Settings.MinRelativeWeight)
			{
				DebugDrawInfo.Pairs[i].bActive = false;
				continue;
			}
			const FProximityPairState& State = PairStates[i];
			auto& D = DebugDrawInfo.Pairs[i];
			D.bActive = true;
			D.SourceDistance = SrcDistances[i];
			D.DistanceWeight = W;
			D.EffectorIdx = State.EffectorIdx;
			D.VolumeIdx = State.VolumeIdx;
			D.OriginalGoalPos = OutTargetGlobalPose[State.TgtEffectorBoneIdx].GetLocation();
			// IdealTargetPos not available here (computed inline above), use ClampedPos proxy
			// For accurate ideal/clamped debug, would need per-pair caching — deferred optimization
			D.TgtVolumeBonePos = OutTargetGlobalPose[State.TgtVolumeBoneIdx].GetLocation();
		}

		// Landmark debug staging — positions, radii, active flags
		if (Settings.bEnableLandmarks)
		{
			for (int32 i = 0; i < Settings.Landmarks.Num(); ++i)
			{
				if (!DebugDrawInfo.Landmarks.IsValidIndex(i))
				{
					continue;
				}
				auto& DL = DebugDrawInfo.Landmarks[i];
				const FProximityLandmark& Lmk = Settings.Landmarks[i];
				const int32 SrcIdx = LandmarkBoneIndices[i].Key;
				const int32 TgtIdx = LandmarkBoneIndices[i].Value;
				if (SrcIdx != INDEX_NONE)
				{
					DL.SourceWorldPos = InSourceGlobalPose[SrcIdx].TransformPosition(Lmk.SourceLocalOffset);
				}
				if (TgtIdx != INDEX_NONE)
				{
					const FVector ResolvedOffset = Lmk.TargetLocalOffset.IsZero()
						? AutoLandmarkTargetOffsets[i] : Lmk.TargetLocalOffset;
					DL.TargetWorldPos = OutTargetGlobalPose[TgtIdx].TransformPosition(ResolvedOffset);
				}
				DL.Radius = Lmk.Radius;
				DL.Name = Lmk.LandmarkName;
				DL.bPairRefinement = Lmk.bPairRefinement;
				DL.bActive = false; // set true below (normal) or in pair constraint loop (pair refinement)
				DL.bValid = (SrcIdx != INDEX_NONE && TgtIdx != INDEX_NONE && Lmk.bEnabled);
			}
			// Mark landmarks as active only if at least one pair actually accumulated weight
			for (int32 i = 0; i < Settings.Landmarks.Num(); ++i)
			{
				if (DebugDrawInfo.Landmarks.IsValidIndex(i) && LandmarkAccumulated.IsValidIndex(i))
				{
					DebugDrawInfo.Landmarks[i].bActive = LandmarkAccumulated[i];
				}
			}
		}
	}
#endif

	// --- Floor constraint accumulation pass ---
	// The floor is just another volume: D&D correction using surface-to-plane distance,
	// FloorDistanceRatio for proportional scaling. Normal-axis-only = zero at rest guaranteed.
	// Accumulates into the same weighted position accumulators alongside volumes and landmarks.
#if WITH_EDITOR
	TArray<FProximityDebugFloorEffectorInfo, TInlineAllocator<8>> TempFloorDebug;
#endif
	if (Settings.bEnableFloor)
	{
		// Ground plane already cached at top of Run() (shared by effectors AND pins).

		for (const FEffectorFloorState& FloorState : EffectorFloorStates)
		{
			const int32 EffIdx = FloorState.EffectorIdx;
			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			if (!Eff.bEnabled)
			{
				continue;
			}

			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (SrcBoneIdx == INDEX_NONE || TgtBoneIdx == INDEX_NONE)
			{
				continue;
			}

			const double SrcFloorDist = CachedSrcFloorDists[EffIdx];

			double FloorWeight = CachedFloorWeight[EffIdx];

			// Seated structural: do NOT boost FloorWeight.
			// PelvisMotionOp already positions the pelvis at the seat — adding floor
			// correction on top creates a double-transform (50+cm overcorrection).
			// Seat detection remains active for downstream use (SeatLeg foot suppression)
			// but the pelvis itself doesn't need additional floor anchoring.

			// Per-effector correction strength (Grounded tight, Tactile can be looser)
			FloorWeight *= Eff.FloorCorrectionStrength;

			// Seated reach gate: suppress floor correction for legs that can't reach the floor.
			// When seated (PelvisSeatPinIdx != INDEX_NONE) on a stool/chair, short characters'
			// legs dangle — forcing them to the floor creates visual artifacts.
			// Source-aware: only suppress when target under-reaches MORE than source.
			if (PelvisSeatPinIdx != INDEX_NONE && Eff.Category == EEffectorCategory::Grounded)
			{
				const FEffectorChainInfo& CI = EffectorChainInfos[EffIdx];
				if (CI.ChainRootIdx != INDEX_NONE && CI.ChainLength > 0.0)
				{
					const FVector TgtChainRootPos = OutTargetGlobalPose[CI.ChainRootIdx].GetLocation();
					const double TgtRootToFloor = FVector::DotProduct(CachedPlaneNormal,
						TgtChainRootPos - CachedPlanePoint);
					const double TgtReachRatio = CI.ChainLength / FMath::Max(TgtRootToFloor, 1.0);

					double SrcReachRatio = 1.0;
					if (CI.SrcChainRootIdx != INDEX_NONE && CI.SrcChainLength > 0.0)
					{
						const FVector SrcChainRootPos = InSourceGlobalPose[CI.SrcChainRootIdx].GetLocation();
						const double SrcRootToFloor = FVector::DotProduct(CachedPlaneNormal,
							SrcChainRootPos - CachedPlanePoint);
						SrcReachRatio = CI.SrcChainLength / FMath::Max(SrcRootToFloor, 1.0);
					}

					if (TgtReachRatio < SrcReachRatio)
					{
						const double ReachGate = FMath::SmoothStep(0.8, 1.0, TgtReachRatio);
						FloorWeight *= ReachGate;
						if (bDoLog)
						{
							LogV(TEXT("Eff"), EffIdx, TEXT("SeatLeg"),
								FVector(TgtReachRatio, SrcReachRatio, ReachGate),
								CI.ChainLength, TgtRootToFloor);
						}
					}
					else if (bDoLog)
					{
						// Gate evaluated but didn't suppress — target can reach.
						// S1=TgtReach, S2=SrcReach, S3=1.0 (no suppression)
						LogV(TEXT("Eff"), EffIdx, TEXT("SeatOK"),
							FVector(TgtReachRatio, SrcReachRatio, 1.0),
							CI.ChainLength, TgtRootToFloor);
					}
				}
			}

			// Early-out before expensive target surface computation
			if (FloorWeight < UE_KINDA_SMALL_NUMBER)
			{
#if WITH_EDITOR
				{
					FProximityDebugFloorEffectorInfo& FD = TempFloorDebug.AddDefaulted_GetRef();
					FD.EffectorIdx = EffIdx;
					FD.Category = Eff.Category;
					const FVector TgtBonePos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
					const double TgtBonePlaneDist = FVector::DotProduct(CachedPlaneNormal, TgtBonePos - EffFloorRefPoint[EffIdx]);
					FD.FloorProjection = TgtBonePos - CachedPlaneNormal * TgtBonePlaneDist;
					FD.FloorIdealPos = TgtBonePos; // no correction when weight=0
					FD.CurrentBonePos = TgtBonePos;
					FD.SrcFloorDist = SrcFloorDist;
					FD.FloorWeight = 0.0;
				}
#endif
				continue;
			}

			// D&D floor correction — normal axis only (no horizontal pollution)
			// The floor is an infinite plane: D&D constrains HEIGHT, not horizontal position.
			// Above floor: proportional (correct rest height for different body sizes)
			// Below floor: absolute (floor is external surface, doesn't scale with body)
			const double ScaledDist = (SrcFloorDist >= 0.0)
				? SrcFloorDist * FloorState.FloorDistanceRatio
				: SrcFloorDist;

			const FVector TgtEffBonePos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
			const FCachedVolumeTransform& TgtEffVol = CachedEffectorVolumes[2 * EffIdx + 1];
			const FVector TgtFootSurface = ComputeSupportPointCached(TgtEffVol, FloorSupportDir[EffIdx]);

			// Scalar heights along plane normal
			const double BoneSurfOffset = FVector::DotProduct(CachedPlaneNormal, TgtEffBonePos - TgtFootSurface);
			const double IdealBoneHeight = ScaledDist + BoneSurfOffset;
			const double CurrentBoneHeight = FVector::DotProduct(CachedPlaneNormal, TgtEffBonePos - EffFloorRefPoint[EffIdx]);
			const double HeightDelta = IdealBoneHeight - CurrentBoneHeight;

			// Floor ideal = current position adjusted along normal only
			const FVector FloorIdealPos = TgtEffBonePos + CachedPlaneNormal * HeightDelta;

#if WITH_EDITOR
			{
				FProximityDebugFloorEffectorInfo& FD = TempFloorDebug.AddDefaulted_GetRef();
				FD.EffectorIdx = EffIdx;
				FD.Category = Eff.Category;
				const double TgtBonePlaneDist = FVector::DotProduct(CachedPlaneNormal, TgtEffBonePos - EffFloorRefPoint[EffIdx]);
				FD.FloorProjection = TgtEffBonePos - CachedPlaneNormal * TgtBonePlaneDist;
				FD.FloorIdealPos = FloorIdealPos;
				FD.CurrentBonePos = TgtEffBonePos;
				FD.SrcFloorDist = SrcFloorDist;
				FD.FloorWeight = FloorWeight;
			}
#endif

			// Structural effectors route floor correction through IK goal (consumed next frame
			// by Set Transform solver). Limb solvers then solve from corrected pelvis height.
			if (Eff.Category == EEffectorCategory::Structural)
			{
				if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
				{
					if (!Settings.bDryRun)
					{
						const double StructAlpha = FloorWeight * Settings.Alpha;
						Goal->Position += CachedPlaneNormal * HeightDelta * StructAlpha;
						Goal->PositionAlpha = 1.0f;
					}
					if (bDoLog) { LogV(TEXT("Pelv"), 0, TEXT("Floor"), Goal->Position, HeightDelta, FloorWeight, SrcFloorDist); }
				}
				continue;
			}

			// Accumulate floor as weighted contributor (alongside volumes + landmarks).
			// Grounded: floor Z already integrated per-volume (Step 2 of floor integration).
			// Accumulating here would double-count Z and bias tangent toward FK.
			if (Eff.Category != EEffectorCategory::Grounded)
			{
				AccumWeightedPos[EffIdx] += FloorWeight * FloorIdealPos;
				AccumWeight[EffIdx] += FloorWeight;
			}
		}
	}

	// --- Pin contact enforcement (UVW volume coordinates) ---
	// For each effector near a pin (source pose), add a vote placing the hand at the
	// same normalized position within the target pin volume. Requires bEnableVolume.
	// Runs after pins are placed (post-correction volumes) and after all effector D&D votes.
	// Guard: PinHasVolume allocated in Initialize() — if pins were enabled after init, arrays are empty.
	if (Settings.bEnableAttachPins && PinHasVolume.Num() == Settings.AttachPins.Num())
	{
		const int32 NumPinsForContact = Settings.AttachPins.Num();
		for (int32 PinIdx = 0; PinIdx < NumPinsForContact; ++PinIdx)
		{
			const FProximityAttachPin& Pin = Settings.AttachPins[PinIdx];
			if (!Pin.bEnabled || !PinHasVolume[PinIdx]
				|| Pin.ContactWeight < UE_KINDA_SMALL_NUMBER
				|| Pin.ContactThreshold < UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const FCachedVolumeTransform& SrcVol = PinSrcCachedVolumes[PinIdx];
			const FCachedVolumeTransform& TgtVol = PinTgtCachedVolumes[PinIdx];

			// Guard degenerate extents (would cause division by zero in UVW)
			if (SrcVol.Extents.GetMin() < UE_KINDA_SMALL_NUMBER
				|| TgtVol.Extents.GetMin() < UE_KINDA_SMALL_NUMBER)
			{
				if (bDoLog)
				{
					LogV(TEXT("Pin"), PinIdx, TEXT("ContSkip"),
						SrcVol.Extents, TgtVol.Extents.GetAbsMax(), 0.0);
				}
				continue;
			}

			const double Threshold = Pin.ContactThreshold;
			const double BaseWeight = Pin.ContactWeight;
			const double PushCompensation = CachedAntiPenPush.IsValidIndex(PinIdx)
				? CachedAntiPenPush[PinIdx].Size() * 0.5 : 0.0;

			for (const FTactileEff& TE : TactileEffectors)
			{
				const int32 EffIdx = TE.EffIdx;
				const FVector SrcHandPos = InSourceGlobalPose[TE.SrcBoneIdx].GetLocation();
				const FVector SrcOffset = SrcHandPos - SrcVol.Center;

				// Bounding sphere pre-gate (established pattern — 6+ existing instances)
				const double OuterBound = SrcVol.MaxExtent + Threshold;
				if (SrcOffset.SizeSquared() > OuterBound * OuterBound) { continue; }

				// Surface distance: positive = outside volume, negative = inside
				FVector SurfPushDir;
				const double SurfaceDist = NearestSurfaceClearance(SrcVol, SrcHandPos, SurfPushDir);
				if (SurfaceDist > Threshold) { continue; }

				// UVW: hand position in volume-normalized space
				const double U = FVector::DotProduct(SrcOffset, SrcVol.AxisX) / SrcVol.Extents.X;
				const double V = FVector::DotProduct(SrcOffset, SrcVol.AxisY) / SrcVol.Extents.Y;
				const double Wc = FVector::DotProduct(SrcOffset, SrcVol.AxisZ) / SrcVol.Extents.Z;

				// Reconstruct in target pin volume (post-correction)
				const FVector IdealHandPos = TgtVol.Center
					+ U * TgtVol.Extents.X * TgtVol.AxisX
					+ V * TgtVol.Extents.Y * TgtVol.AxisY
					+ Wc * TgtVol.Extents.Z * TgtVol.AxisZ;

				// Plateau + smoothstep: inner 30% of threshold = full weight (hand "on" surface),
				// outer 70% = smoothstep decay. Prevents off-hand CW from dropping
				// disproportionately when source animation places it slightly farther
				// from prop surface than main hand (geometric fact, not lack of contact).
				// Push compensation: anti-pen displacement expands contact zone.
				// Source CW underestimates needed authority on wider targets where
				// D&D + push move the prop further than the source hand-to-prop gap.
				const double FalloffDist = FMath::Max(0.0, SurfaceDist - PushCompensation);
				const double ContactZone = Threshold * 0.3;
				const double RampDist = FMath::Max(0.0, FalloffDist - ContactZone);
				const double RampRange = Threshold - ContactZone;
				const double T = FMath::Clamp(1.0 - RampDist / RampRange, 0.0, 1.0);
				const double ContactW = BaseWeight * SmoothStep01(T);

				if (ContactW < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				ContactAccumWeightedPos[EffIdx] += ContactW * IdealHandPos;
				ContactAccumWeight[EffIdx] += ContactW;
			}
		}
	}

	// --- Held-pin map: which pin is each Tactile effector holding? ---
	// Uses source effector bone position vs pin volume CENTER (not bone —
	// drums have all pin bones at root). Threshold: within 2x volume extent.
	// Downstream: held-pin's D&D authority is reduced so props follow hands.
	TArray<int32, TInlineAllocator<8>> EffHeldPinIdx;
	EffHeldPinIdx.Init(INDEX_NONE, NumEffectors);

	for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
	{
		if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Tactile) continue;
		const int32 SrcBone = EffectorBoneIndices[EffIdx].Key;
		if (SrcBone == INDEX_NONE) continue;
		const FVector SrcEffPos = InSourceGlobalPose[SrcBone].GetLocation();

		double BestDistSq = 1e20;
		int32 BestPin = INDEX_NONE;
		for (int32 p = 0; p < Settings.AttachPins.Num(); ++p)
		{
			if (!PinHasVolume[p]) continue;
			const FCachedVolumeTransform& SrcPinVol = PinSrcCachedVolumes[p];
			if (SrcPinVol.MaxExtent < UE_KINDA_SMALL_NUMBER) continue;

			const double DistSq = FVector::DistSquared(SrcEffPos, SrcPinVol.Center);
			const double ThreshSq = SrcPinVol.MaxExtent * 2.0;
			if (DistSq < ThreshSq * ThreshSq && DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestPin = p;
			}
		}
		EffHeldPinIdx[EffIdx] = BestPin;

		if (bDoLog && BestPin != INDEX_NONE)
		{
			const double BestDist = FMath::Sqrt(BestDistSq);
			const double MaxExt = PinSrcCachedVolumes[BestPin].MaxExtent;
			LogV(TEXT("Eff"), EffIdx, TEXT("Held"),
				FVector(BestDist, (double)BestPin, BestDist / FMath::Max(MaxExt, 1.0)));
		}
	}

	// --- Pin displacement clustering accumulation ---
	// Propagate pin correction deltas to nearby effectors so they move as a cluster.
	// Uses source hand-to-pin-center distance with falloff at 2x pin MaxExtent.
	TArray<FVector, TInlineAllocator<16>> ClusterAccumDelta;
	TArray<double, TInlineAllocator<16>> ClusterAccumWeight;
	ClusterAccumDelta.SetNumZeroed(NumEffectors);
	ClusterAccumWeight.SetNumZeroed(NumEffectors);

	for (int32 PinIdx = 0; PinIdx < PinTotalDelta.Num(); ++PinIdx)
	{
		const FProximityAttachPin& Pin = Settings.AttachPins[PinIdx];
		if (!Pin.bEnabled || !PinHasVolume[PinIdx]) { continue; }

		const FVector& PinDelta = PinTotalDelta[PinIdx];
		if (PinDelta.IsNearlyZero()) { continue; }

		const FCachedVolumeTransform& SrcVol = PinSrcCachedVolumes[PinIdx];
		const double Radius = SrcVol.MaxExtent * 2.0;
		if (Radius < UE_KINDA_SMALL_NUMBER) { continue; }

		for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
		{
			// Only Tactile effectors cluster with pins — Grounded (feet) are floor-constrained,
			// Structural (pelvis) doesn't track weapon displacement.
			if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Tactile) { continue; }

			const int32 SrcEffBone = EffectorBoneIndices[EffIdx].Key;
			if (SrcEffBone == INDEX_NONE) { continue; }

			const FVector SrcHandPos = InSourceGlobalPose[SrcEffBone].GetLocation();
			const double DistSq = FVector::DistSquared(SrcHandPos, SrcVol.Center);
			if (DistSq >= Radius * Radius) { continue; }
			const double Dist = FMath::Sqrt(DistSq);

			// SmoothStep falloff: full weight inside volume, zero at 2x extent
			const double T = FMath::Clamp(1.0 - Dist / Radius, 0.0, 1.0);
			double W = SmoothStep01(T);

			// Suppress held-pin authority: the prop the hand is holding shouldn't
			// pull it — the hand IS the holder, props follow hands.
			// HoldStrength = engagement × proximity: both high = confidently holding.
			if (EffHeldPinIdx[EffIdx] == PinIdx)
			{
				const double Engagement = CachedPinEngagement.IsValidIndex(PinIdx)
					? CachedPinEngagement[PinIdx] : 0.0;
				const double HoldStrength = FMath::Clamp(Engagement * W, 0.0, 1.0);
				W *= (1.0 - HoldStrength * 0.85); // Keep 15% minimum for cohesion
				if (bDoLog)
				{
					LogV(TEXT("Eff"), EffIdx, TEXT("ClustW"),
						FVector(W, (double)PinIdx, HoldStrength));
				}
			}

			ClusterAccumDelta[EffIdx] += W * PinDelta;
			ClusterAccumWeight[EffIdx] += W;
		}
	}

	// --- Track pelvis correction delta for planting adjustment ---
	// Captures pelvis goal position before belly nudge + reachability corrections.
	// Delta used in planting spring to shift feet with pelvis, not leave them glued.
	FVector PelvisCorrectionDelta = FVector::ZeroVector;
	FVector PelvisPreCorrectionPos = FVector::ZeroVector;
	int32 CachedStructuralEffIdx = INDEX_NONE;
	for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
	{
		if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Structural)
		{
			CachedStructuralEffIdx = EffIdx;
			if (const FIKRigGoal* Goal = EffectorGoals[EffIdx])
			{
				PelvisPreCorrectionPos = Goal->Position;
			}
			break;
		}
	}

	// Structural belly clearance nudge — REMOVED: pin anti-pen handles this at pin level.
	// Pelvis reachability compensation — REMOVED: pin reachability (.bak65) handles this.
	// ~250 lines of disabled code cleaned up in v114.

	if (bDoLog) { PerfT2 = FPlatformTime::Seconds(); }

	// --- Apply pass: write blended result per effector ---
	// Capture per-effector DnD delta for clustering residual calculation.
	TArray<FVector, TInlineAllocator<8>> EffDnDDelta;
	EffDnDDelta.SetNumZeroed(NumEffectors);

	for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
	{
		// Smoothstep gate replaces binary on/off at MinAccumulatedWeight.
		// Correction fades in across [0, MinAccumulatedWeight] instead of snapping on at the threshold.
		const double AW = AccumWeight[EffIdx];
		if (AW < UE_KINDA_SMALL_NUMBER)
		{
			if (!CachedDnDCorrection[EffIdx].IsNearlyZero())
			{
				CachedDnDCorrection[EffIdx] *= CorrectionDecay;
			}
			continue;
		}

		const double MinW = Settings.MinAccumulatedWeight;
		double GateAlpha = 1.0;
		if (MinW > UE_KINDA_SMALL_NUMBER && AW < MinW)
		{
			const double t = FMath::Clamp(AW / MinW, 0.0, 1.0);
			GateAlpha = SmoothStep01(t); // smoothstep
		}

		// Guard: BlendedIdeal requires AW > 0 (division by zero otherwise)
		FVector BlendedIdeal = FVector::ZeroVector;
		double FinalAlpha = 0.0;
		if (AW > UE_KINDA_SMALL_NUMBER)
		{
			BlendedIdeal = AccumWeightedPos[EffIdx] / AW;
			FinalAlpha = FMath::Min(AW, 1.0) * Settings.Alpha * GateAlpha;
		}

		// Grounded: floor Z is geometry-based (source height → target height),
		// independent of body-volume overlap (AW). Bypass FinalAlpha attenuation.
		const bool bIsGrounded = (Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded);
		// Decoupled from FloorWeight: use HeightDelta directly as rate limiter target
		// when touching, 0 when airborne. Rate limiter handles ALL transitions.
		// FloorWeight multiplication killed us: FloorWeight=0 on a flicker frame →
		// target=0 → rate limiter ramps toward 0 → FK passthrough (proportionally
		// wrong on short chars, foot at chest height). Now the rate limiter IS the
		// sole authority on correction magnitude. FloorWeight only controls planting
		// and spring blend, not the Z correction itself. (.bak132.4)
		double GroundedFloorZ = bIsGrounded
			? CachedFloorHeightDelta[EffIdx]
			: 0.0;

		// Rate-limit correction for Grounded. 2-frame sustained-airborne gate:
		// single-frame CachedSrcTouching=false does NOT trigger release. Require
		// BOTH current AND previous frame airborne before ramping toward zero.
		// This prevents the cascade: flicker → release 5cm → spring bypass → spike.
		// (.bak131, .bak131.2, .bak132.3, .bak132.4, .bak132.5)
		if (bIsGrounded)
		{
			double& PrevFloorZ = PreviousGroundedFloorZ[EffIdx];
			const bool bTouchingNow = CachedSrcTouching[EffIdx];
			const bool bWasTouchingForRate = RateLimiterWasTouching[EffIdx];
			// Sustained airborne = not touching NOW and was NOT touching last frame either.
			const bool bSustainedAirborne = !bTouchingNow && !bWasTouchingForRate;
			RateLimiterWasTouching[EffIdx] = bTouchingNow;

			// Fast departure override: when source foot is far beyond the activation
			// band, release IMMEDIATELY. The 2-frame gate and rate limiter exist for
			// dance bounces (2-10cm flicker near threshold). A foot at 3x PropOffset
			// is unambiguously airborne (breakdance flip, jump) — no sustained gate
			// or ramp needed. Distance IS the confidence signal (P15). (.bak132.9)
			const double FastDepartureThreshold = 3.0
				* Settings.Effectors[EffIdx].FloorFalloffOffset * FloorProportionScale[EffIdx];
			const double SrcDist = CachedSrcFloorDists[EffIdx];

			if (SrcDist > FastDepartureThreshold)
			{
				// Unambiguously airborne — snap to zero, no ramp.
				GroundedFloorZ = 0.0;
			}
			else if (!bSustainedAirborne)
			{
				// Near floor OR single-frame flicker — keep targeting HeightDelta.
				const bool bEngaging = FMath::Abs(GroundedFloorZ) > FMath::Abs(PrevFloorZ);
				const double Rate = bEngaging ? 300.0 : 100.0;
				const double MaxDelta = Rate * InDeltaTime;
				GroundedFloorZ = FMath::Clamp(GroundedFloorZ, PrevFloorZ - MaxDelta, PrevFloorZ + MaxDelta);
			}
			else
			{
				// Sustained airborne (2+ frames): release toward zero.
				// Scale release rate by correction magnitude — small corrections
				// (rosebro: 3-5cm) should not vanish in a single frame at 300cm/s.
				// Floor 50cm/s prevents lingering, cap 300cm/s preserves large chars. (.bak132.8)
				const double ProportionalRate = FMath::Clamp(FMath::Abs(PrevFloorZ) * 5.0, 50.0, 300.0);
				const double MaxDelta = ProportionalRate * InDeltaTime;
				GroundedFloorZ = FMath::Clamp(0.0, PrevFloorZ - MaxDelta, PrevFloorZ + MaxDelta);
			}
			PrevFloorZ = GroundedFloorZ;
		}

		if (FinalAlpha < UE_KINDA_SMALL_NUMBER)
		{
			// Grounded with active floor correction: fall through to apply
			if (bIsGrounded && FMath::Abs(GroundedFloorZ) >= UE_KINDA_SMALL_NUMBER)
			{
				// Floor Z applied below — don't skip
			}
			else
			{
				if (!CachedDnDCorrection[EffIdx].IsNearlyZero())
				{
					CachedDnDCorrection[EffIdx] *= CorrectionDecay;
				}
				continue;
			}
		}
		const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
		if (TgtBoneIdx == INDEX_NONE)
		{
			continue;
		}
		const FVector EffectorBonePos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
		if (bDoLog)
		{
			LogV(TEXT("Eff"), EffIdx, TEXT("FK"), EffectorBonePos, AW);
			// For structural: log pre-D&D goal showing floor+belly+reach corrections
			if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Structural)
			{
				if (const FIKRigGoal* Goal = EffectorGoals[EffIdx])
				{
					LogV(TEXT("Eff"), EffIdx, TEXT("PreDnD"), Goal->Position, AW);
				}
			}
		}

		if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
		{
			if (!Settings.bDryRun)
			{
				if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Structural)
				{
					// Additive for structural: preserve floor + belly nudge + reachability
					// corrections already on the goal. Replacement would overwrite them,
					// causing oscillation when D&D weight fluctuates near threshold.
					FVector DnDDelta = (BlendedIdeal - EffectorBonePos) * FinalAlpha;
					// Direction-aware EMA: damp correction reversals when hand sweeps
					// across pin center. α=0.15 same-dir, α=0.05 reversal.
					{
						FVector& Cached = CachedDnDCorrection[EffIdx];
						if (!Cached.IsNearlyZero())
						{
							const double EMAAlpha = ((DnDDelta | Cached) >= 0.0) ? 0.15 : 0.05;
							DnDDelta = FMath::Lerp(Cached, DnDDelta, EMAAlpha);
						}
						Cached = DnDDelta;
					}
					Goal->Position += DnDDelta;
				}
				else
				{
					FVector DnDVec;
					if (bIsGrounded)
					{
						// Direct floor Z — geometry-based, bypass FinalAlpha.
						// FloorW modulates: 1.0 planted (full correction), 0.0 airborne (FK only).
						DnDVec = CachedPlaneNormal * GroundedFloorZ;
					}
					else
					{
						DnDVec = (BlendedIdeal - EffectorBonePos) * FinalAlpha;
					}
					Goal->Position = EffectorBonePos + DnDVec;
					EffDnDDelta[EffIdx] = DnDVec;

					// DnD body-volume surface cap (.bak133.9):
					// Multi-volume weighted DnD can place the hand inside a body volume
					// even though each per-volume ideal was outside its own volume.
					// Cap: don't create penetrations that source doesn't have (P1).
					// QPen then sees hand at/near surface → near-zero push → stable.
					if (!bIsGrounded)
					{
						const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
						const FVector SrcBonePos = (SrcBoneIdx != INDEX_NONE)
							? InSourceGlobalPose[SrcBoneIdx].GetLocation() : FVector::ZeroVector;
						const int32 NumVols = Settings.TrackingVolumes.Num();

						for (int32 v = 0; v < NumVols; ++v)
						{
							const FCachedVolumeTransform& TgtVol = CachedTrackingVolumes[2 * v + 1];
							if (TgtVol.MaxExtent < UE_KINDA_SMALL_NUMBER) continue;

							FVector GradDir;
							const double TgtClearance = NearestSurfaceClearance(TgtVol, Goal->Position, GradDir);
							if (TgtClearance >= 0.0) continue; // not inside

							// Target bone inside body volume — check source
							const FCachedVolumeTransform& SrcVol = CachedTrackingVolumes[2 * v];
							if (SrcVol.MaxExtent < UE_KINDA_SMALL_NUMBER) continue;
							FVector SrcGradDir;
							const double SrcClearance = NearestSurfaceClearance(SrcVol, SrcBonePos, SrcGradDir);

							const double ScaleRatio = TgtVol.MaxExtent / SrcVol.MaxExtent;
							const double AllowedDepth = FMath::Min(SrcClearance * ScaleRatio, 0.0);

							if (TgtClearance < AllowedDepth)
							{
								const double Excess = AllowedDepth - TgtClearance;
								Goal->Position += (-GradDir) * Excess;
								EffDnDDelta[EffIdx] = Goal->Position - EffectorBonePos;
								if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("DnDCap"), Goal->Position, v, TgtClearance, Excess); }
							}
						}
					}
				}
				Goal->PositionAlpha = 1.0f;
			}
			if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("DnD"), Goal->Position, AW, bIsGrounded ? GroundedFloorZ : FinalAlpha); }
		}
		else
		{
			if (!Settings.bDryRun)
			{
				FVector DnDVec;
				if (bIsGrounded)
				{
					DnDVec = CachedPlaneNormal * GroundedFloorZ;
				}
				else
				{
					DnDVec = (BlendedIdeal - EffectorBonePos) * FinalAlpha;
				}
				const FVector NewPos = EffectorBonePos + DnDVec;
				EffDnDDelta[EffIdx] = DnDVec;
				if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("DnD"), NewPos, AW, bIsGrounded ? GroundedFloorZ : FinalAlpha); }
				FTransform NewTfm = OutTargetGlobalPose[TgtBoneIdx];
				NewTfm.SetLocation(NewPos);
				InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(TgtBoneIdx, NewTfm, OutTargetGlobalPose);
			}
		}
	}

	// --- Pin displacement clustering: apply residual (pin delta minus effector's own DnD) ---
	// Prevents double-counting: effector already got belly clearance from its own DnD.
	// Clustering adds only the gap between pin displacement and effector displacement.
	for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
	{
		const double CW = ClusterAccumWeight[EffIdx];
		if (CW < UE_KINDA_SMALL_NUMBER) { continue; }

		const FVector AvgPinDelta = ClusterAccumDelta[EffIdx] / CW;
		const FVector Residual = AvgPinDelta - EffDnDDelta[EffIdx];
		if (Residual.IsNearlyZero()) { continue; }

		const double ClusterAlpha = FMath::Min(CW, 1.0) * Settings.Alpha;
		if (ClusterAlpha < UE_KINDA_SMALL_NUMBER) { continue; }

		if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
		{
			if (!Settings.bDryRun)
			{
				Goal->Position += Residual * ClusterAlpha;
			}
			if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Clus"), Goal->Position, CW, ClusterAlpha); }
		}
		else
		{
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE) { continue; }
			if (!Settings.bDryRun)
			{
				FTransform NewTfm = OutTargetGlobalPose[TgtBoneIdx];
				NewTfm.SetLocation(NewTfm.GetLocation() + Residual * ClusterAlpha);
				InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(
					TgtBoneIdx, NewTfm, OutTargetGlobalPose);
			}
			if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Clus"), OutTargetGlobalPose[EffectorBoneIndices[EffIdx].Value].GetLocation(), CW, ClusterAlpha); }
		}
	}

	// Compute pelvis correction delta for planting adjustment.
	// Captured HERE (after D&D + clustering) so ALL pelvis-affecting corrections
	// propagate to feet via planting springs. Earlier capture missed D&D additive
	// and clustering residual → feet didn't follow pelvis → leg stretch.
	if (CachedStructuralEffIdx != INDEX_NONE)
	{
		if (const FIKRigGoal* Goal = EffectorGoals[CachedStructuralEffIdx])
		{
			PelvisCorrectionDelta = Goal->Position - PelvisPreCorrectionPos;
			if (bDoLog) { LogV(TEXT("Pelv"), 0, TEXT("Delta"), PelvisCorrectionDelta, PelvisCorrectionDelta.Size()); }
		}
	}

	// --- Contact hold-off: asymmetric decay prevents threshold toggle ---
	// Instant activation (no lag when hand touches prop), slow deactivation
	// (~3-frame decay at 0.7). When raw contact drops but held weight decays,
	// use the previous ideal position to avoid snapping to zero.
	for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
	{
		const double RawCW = ContactAccumWeight[EffIdx];
		const double HeldCW = PrevContactWeight[EffIdx] * ContactHoldDecay;
		if (RawCW >= HeldCW)
		{
			// Fresh contact dominates — use current accumulation
			ContactAccumWeight[EffIdx] = RawCW;
			if (RawCW > UE_KINDA_SMALL_NUMBER)
			{
				PrevContactIdeal[EffIdx] = ContactAccumWeightedPos[EffIdx] / RawCW;
			}
		}
		else
		{
			// Decaying — hold previous ideal at decayed weight
			ContactAccumWeight[EffIdx] = HeldCW;
			ContactAccumWeightedPos[EffIdx] = PrevContactIdeal[EffIdx] * HeldCW;
		}
		PrevContactWeight[EffIdx] = ContactAccumWeight[EffIdx];
	}

	// --- Per-effector pair gate for contact ---
	// When a weapon pair is inactive (SmoothedPairAlpha→0), contact corrections pull
	// hands toward anti-pen displaced pins of invisible props (up to 48cm observed on
	// guitar/bass emotes that cycle WeaponMode None↔TwoHanded).
	// Gate contact authority by the max SmoothedPairAlpha across all pairs the effector
	// belongs to. Effectors not in any pair are ungated (-1 sentinel → 1.0).
	TArray<double, TInlineAllocator<8>> EffPairAlpha;
	EffPairAlpha.Init(-1.0, Settings.Effectors.Num());
	for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
	{
		const auto& Pair = Settings.EffectorPairs[PairIdx];
		if (!Pair.bEnabled) { continue; }
		const double SPA = SmoothedPairAlpha[PairIdx];
		EffPairAlpha[Pair.EffectorA] = FMath::Max(EffPairAlpha[Pair.EffectorA], SPA);
		EffPairAlpha[Pair.EffectorB] = FMath::Max(EffPairAlpha[Pair.EffectorB], SPA);
	}

	// --- Contact post-correction: snap effectors toward pin contact positions ---
	// Separate from D&D so contact weight isn't diluted by body volume votes.
	// Applied after D&D blend — contact is a final "snap to prop" adjustment.
	for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
	{
		const double CW = ContactAccumWeight[EffIdx];
		if (CW < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// Structural effectors handled by reachability compensation above
		if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Structural)
		{
			continue;
		}

		// Gate contact by pair activation — suppress when weapon pair inactive.
		// Strong contact evidence (CW near 1) overrides pair deactivation:
		// hand demonstrably ON prop surface is physical fact, not heuristic.
		const double ClampedCW = FMath::Min(CW, 1.0);
		const double RawPairGate = (EffPairAlpha[EffIdx] < 0.0) ? 1.0 : EffPairAlpha[EffIdx];
		const double PairGate = FMath::Max(RawPairGate, ClampedCW);

		const FVector ContactIdeal = ContactAccumWeightedPos[EffIdx] / CW;
		// Contact confidence reduces D&D damping. Strong contact (hand on prop surface)
		// dominates; weak contact (hand far from surface) defers to D&D.
		// Floor of 0.5: when contact fires at all, it always has at least 50% authority.
		// Without floor, medium-strength contact (CW 0.3-0.7) gets crushed by D&D weight,
		// letting D&D push the hand OFF the prop surface faster than contact pulls it back.
		const double DDDamping = FMath::Max(
			FMath::Lerp(
				1.0 / (1.0 + FMath::Min(AccumWeight[EffIdx], 1.0)),
				1.0,
				ClampedCW),
			0.5);
		const double ContactAlpha = ClampedCW * Settings.Alpha * DDDamping * PairGate;
		if (ContactAlpha < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}

		if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
		{
			if (!Settings.bDryRun)
			{
				Goal->Position = FMath::Lerp(Goal->Position, ContactIdeal, ContactAlpha);
			}
			if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Cont"), Goal->Position, CW, DDDamping, ContactAlpha); }
		}
		else
		{
			if (!Settings.bDryRun)
			{
				const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
				if (TgtBoneIdx == INDEX_NONE)
				{
					continue;
				}
				const FVector NewPos = FMath::Lerp(
					OutTargetGlobalPose[TgtBoneIdx].GetLocation(), ContactIdeal, ContactAlpha);
				if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Cont"), NewPos, CW, DDDamping, ContactAlpha); }
				FTransform NewTfm = OutTargetGlobalPose[TgtBoneIdx];
				NewTfm.SetLocation(NewPos);
				InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(
					TgtBoneIdx, NewTfm, OutTargetGlobalPose);
			}
		}
	}

	// --- Resolve attach bone indices once per frame for all pairs ---
	if (Settings.bEnableEffectorPairs)
	{
		const FRetargetSkeleton& SourceSkeleton = InProcessor.GetSkeleton(ERetargetSourceOrTarget::Source);
		const FTargetSkeleton& TargetSkeleton = InProcessor.GetTargetSkeleton();

		// Helper: check if BoneIdx is a descendant of (or equal to) AncestorIdx in target skeleton
		auto IsDescendantOfTarget = [&TargetSkeleton](int32 BoneIdx, int32 AncestorIdx) -> bool
		{
			int32 Current = BoneIdx;
			while (Current != INDEX_NONE)
			{
				if (Current == AncestorIdx) return true;
				Current = TargetSkeleton.ParentIndices[Current];
			}
			return false;
		};

		// Helper: resolve bone name with socket fallback.
		// Returns bone index + socket-to-bone relative transform (Identity for direct bones).
		auto ResolveAttachBone = [](const FRetargetSkeleton& Skel, FName BoneName) -> TPair<int32, FTransform>
		{
			int32 Idx = Skel.FindBoneIndexByName(BoneName);
			if (Idx != INDEX_NONE)
			{
				return {Idx, FTransform::Identity};
			}
			if (const USkeletalMesh* Mesh = Skel.SkeletalMesh)
			{
				if (const USkeletalMeshSocket* Socket = Mesh->FindSocket(BoneName))
				{
					Idx = Skel.FindBoneIndexByName(Socket->BoneName);
					if (Idx != INDEX_NONE)
					{
						return {Idx, FTransform(Socket->RelativeRotation.Quaternion(),
							Socket->RelativeLocation, Socket->RelativeScale)};
					}
				}
			}
			return {INDEX_NONE, FTransform::Identity};
		};

		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			auto& C = CachedPairBones[PairIdx];

			if (Pair.WeaponMode == EWeaponMode::None || Pair.AttachBoneName.IsNone())
			{
				if (bDoLog && C.CachedWeaponMode != EWeaponMode::None)
				{
					LogV(TEXT("Pair"), PairIdx, TEXT("ModeOff"),
						FVector(static_cast<double>(C.SrcAttachIdx),
								static_cast<double>(C.TgtAttachIdx),
								static_cast<double>(C.MainEffIdx)),
						static_cast<double>(C.CachedWeaponMode),
						static_cast<double>(C.OffHandEffIdx), 0.0);
				}
				C.SrcAttachIdx = C.TgtAttachIdx = INDEX_NONE;
				C.SrcAttachIdxB = C.TgtAttachIdxB = INDEX_NONE;
				C.SrcSocketOffset = C.TgtSocketOffset = FTransform::Identity;
				C.SrcSocketOffsetB = C.TgtSocketOffsetB = FTransform::Identity;
				C.SrcParentIdx = C.TgtParentIdx = INDEX_NONE;
				C.MainEffIdx = -1;
				C.OffHandEffIdx = -1;
				C.CachedNameA = NAME_None;
				C.CachedNameB = NAME_None;
				C.CachedWeaponMode = EWeaponMode::None;
				continue;
			}

			// Skip re-resolution when names and weapon mode are unchanged
			if (Pair.AttachBoneName == C.CachedNameA
				&& Pair.WeaponMode == C.CachedWeaponMode
				&& (Pair.WeaponMode != EWeaponMode::DualWield || Pair.AttachBoneNameB == C.CachedNameB))
			{
				continue;
			}

			// Names or mode changed — re-resolve everything
			if (bDoLog)
			{
				const double OldAttachScale = (C.SrcAttachIdx != INDEX_NONE)
						? InSourceGlobalPose[C.SrcAttachIdx].GetScale3D().GetAbsMin()
						: -1.0;
					LogV(TEXT("Pair"), PairIdx, TEXT("ModeChg"),
					FVector(static_cast<double>(C.SrcAttachIdx),
							static_cast<double>(C.TgtAttachIdx),
							static_cast<double>(C.MainEffIdx)),
					static_cast<double>(C.CachedWeaponMode),
					static_cast<double>(Pair.WeaponMode), OldAttachScale);
					LogV(TEXT("Pair"), PairIdx, TEXT("WpnBnd"),
					Pair.WeaponBoundsExtent,
					Pair.WeaponBoundsRadius,
					FMath::Max(Pair.WeaponBoundsRadius, Pair.WeaponBoundsExtent.GetAbsMax()),
					Pair.WeaponBoundsOrigin.Size());
			}
			// Reset temporal state — stale directions/contacts from previous
			// prop config would blend toward ghost prop for 2-3 frames.
			for (auto& PVP : AttachPinVolumePairs) { PVP.CachedSrcDir = FVector::ZeroVector; }
			for (auto& EPP : AttachPinEffectorPairs) { EPP.CachedSrcDir = FVector::ZeroVector; }
			for (double& W : PrevContactWeight) { W = 0.0; }
			for (FVector& P : PrevContactIdeal) { P = FVector::ZeroVector; }
			for (FVector& V : CachedAntiPenPush) { V = FVector::ZeroVector; }
			for (double& E : CachedPinEngagement) { E = 0.0; }
		
			for (FVector& V : CachedClearancePush) { V = FVector::ZeroVector; }
			for (FVector& V : CachedWeaponPush) { V = FVector::ZeroVector; }
			// Only clear the pair's effectors — avoid nuking feet DnD/intersection caches
			if (CachedDnDCorrection.IsValidIndex(Pair.EffectorA)) { CachedDnDCorrection[Pair.EffectorA] = FVector::ZeroVector; }
			if (CachedDnDCorrection.IsValidIndex(Pair.EffectorB)) { CachedDnDCorrection[Pair.EffectorB] = FVector::ZeroVector; }
			if (CachedIntersectionPush.IsValidIndex(Pair.EffectorA)) { CachedIntersectionPush[Pair.EffectorA] = FVector::ZeroVector; }
			if (CachedIntersectionPush.IsValidIndex(Pair.EffectorB)) { CachedIntersectionPush[Pair.EffectorB] = FVector::ZeroVector; }
			SmoothedPairAlpha[PairIdx] = 0.0;
			CachedGripClearance[PairIdx] = 0.0; // re-calibrate for new weapon OBB
			// Warmup on weapon swap — suppresses ModeChg intersection spikes
			// (14-17cm QPen bursts that decay over 5-8 frames), prevents SPA
			// contamination, and cold-starts filters for the new prop. (.bak133.91)
			FilterWarmupFrames = FMath::Max(FilterWarmupFrames, 5);
			C.CachedNameA = Pair.AttachBoneName;
			C.CachedNameB = Pair.AttachBoneNameB;
			C.CachedWeaponMode = Pair.WeaponMode;
			C.SrcAttachIdxB = C.TgtAttachIdxB = INDEX_NONE;
			C.MainEffIdx = -1;
			C.OffHandEffIdx = -1;

			// Primary attach bone (all weapon modes)
			{
				auto [Idx, Off] = ResolveAttachBone(SourceSkeleton, Pair.AttachBoneName);
				C.SrcAttachIdx = Idx;
				C.SrcSocketOffset = Off;
			}
			{
				auto [Idx, Off] = ResolveAttachBone(TargetSkeleton, Pair.AttachBoneName);
				C.TgtAttachIdx = Idx;
				C.TgtSocketOffset = Off;
			}
			C.SrcParentIdx = (C.SrcAttachIdx != INDEX_NONE) ? SourceSkeleton.ParentIndices[C.SrcAttachIdx] : INDEX_NONE;
			C.TgtParentIdx = (C.TgtAttachIdx != INDEX_NONE) ? TargetSkeleton.ParentIndices[C.TgtAttachIdx] : INDEX_NONE;

			// Secondary attach bone (DualWield only)
			if (Pair.WeaponMode == EWeaponMode::DualWield && !Pair.AttachBoneNameB.IsNone())
			{
				auto [SrcIdx, SrcOff] = ResolveAttachBone(SourceSkeleton, Pair.AttachBoneNameB);
				C.SrcAttachIdxB = SrcIdx;
				C.SrcSocketOffsetB = SrcOff;
				auto [TgtIdx, TgtOff] = ResolveAttachBone(TargetSkeleton, Pair.AttachBoneNameB);
				C.TgtAttachIdxB = TgtIdx;
				C.TgtSocketOffsetB = TgtOff;
			}

			// DualWield: detect which effector holds which weapon (for finger registration routing)
			if (Pair.WeaponMode == EWeaponMode::DualWield && C.TgtAttachIdx != INDEX_NONE)
			{
				const int32 TgtEffA = EffectorBoneIndices[Pair.EffectorA].Value;
				C.bSideAHoldsWeaponA = (TgtEffA != INDEX_NONE)
					&& IsDescendantOfTarget(C.TgtAttachIdx, TgtEffA);
			}

			// Auto-detect main/off-hand from skeleton hierarchy
			if ((Pair.WeaponMode == EWeaponMode::TwoHanded || Pair.WeaponMode == EWeaponMode::Glider)
				&& C.TgtAttachIdx != INDEX_NONE)
			{
				const auto& [SrcIdxA, TgtIdxA] = EffectorBoneIndices[Pair.EffectorA];
				const auto& [SrcIdxB, TgtIdxB] = EffectorBoneIndices[Pair.EffectorB];
				if (TgtIdxA != INDEX_NONE && IsDescendantOfTarget(C.TgtAttachIdx, TgtIdxA))
				{
					C.MainEffIdx = 0;   // EffectorA is main hand (weapon bone under A's chain)
					C.OffHandEffIdx = 1;
				}
				else if (TgtIdxB != INDEX_NONE && IsDescendantOfTarget(C.TgtAttachIdx, TgtIdxB))
				{
					C.MainEffIdx = 1;   // EffectorB is main hand
					C.OffHandEffIdx = 0;
				}
			}

			// Post-resolve diagnostics: bone indices, effector assignment, attach position
			if (bDoLog)
			{
				const double NewAttachScale = (C.SrcAttachIdx != INDEX_NONE)
					? InSourceGlobalPose[C.SrcAttachIdx].GetScale3D().GetAbsMin()
					: -1.0;
				LogV(TEXT("Pair"), PairIdx, TEXT("Resolve"),
					FVector(static_cast<double>(C.SrcAttachIdx),
							static_cast<double>(C.TgtAttachIdx),
							static_cast<double>(C.SrcParentIdx)),
					static_cast<double>(C.MainEffIdx),
					static_cast<double>(C.OffHandEffIdx), NewAttachScale);
				// Source attach bone position: shows WHERE weapon is in source space
				if (C.SrcAttachIdx != INDEX_NONE)
				{
					LogV(TEXT("Pair"), PairIdx, TEXT("WpnSrc"),
						InSourceGlobalPose[C.SrcAttachIdx].GetLocation(),
						static_cast<double>(C.SrcAttachIdxB),
						static_cast<double>(C.TgtAttachIdxB), 0.0);
				}
			}
		}
	}

	// --- Weapon attach bone pre-pass: pin source transform to target ---
	// Must run before pair constraint so the pair loop sees the pinned weapon position.
	{
		// Helper: pin a single attach bone (local translation + global rotation from source)
		auto PinAttachBone = [&](int32 SrcAttachIdx, int32 TgtAttachIdx, int32 SrcParentIdx, int32 TgtParentIdx)
		{
			if (SrcAttachIdx == INDEX_NONE || TgtAttachIdx == INDEX_NONE
				|| SrcParentIdx == INDEX_NONE || TgtParentIdx == INDEX_NONE)
			{
				return;
			}
			const FVector SrcLocalVector = InSourceGlobalPose[SrcAttachIdx].GetLocation()
				- InSourceGlobalPose[SrcParentIdx].GetLocation();
			const FVector NewTgtTranslation = OutTargetGlobalPose[TgtParentIdx].GetLocation() + SrcLocalVector;
			const FQuat NewTgtRotation = InSourceGlobalPose[SrcAttachIdx].GetRotation();
			const FVector NewTgtScale = OutTargetGlobalPose[TgtAttachIdx].GetScale3D();
			const FTransform NewTgtGlobal(NewTgtRotation, NewTgtTranslation, NewTgtScale);
			InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(TgtAttachIdx, NewTgtGlobal, OutTargetGlobalPose);
		};

		// Body-volume clearance: maintain source clearance on target.
		// Source is ground truth — if the target body encroaches more
		// on the weapon OR its grip positions, push the weapon further.
		// Checks weapon bone + projected hand positions + hand-to-hand midpoint
		// (rigid grip geometry) so the pair constraint doesn't later place
		// hands inside the body.
		auto PushAttachBoneForClearance = [&](int32 SrcAttachIdx, int32 TgtAttachIdx,
			int32 SrcHandIdxA, int32 SrcHandIdxB, const TArray<bool, TInlineAllocator<16>>& ExcludedMask, FVector& InOutCachedPush) -> FVector
		{
			if (SrcAttachIdx == INDEX_NONE || TgtAttachIdx == INDEX_NONE) return FVector::ZeroVector;

			const FVector SrcAttachPos = InSourceGlobalPose[SrcAttachIdx].GetLocation();
			const FVector TgtAttachPos = OutTargetGlobalPose[TgtAttachIdx].GetLocation();

			// Grip checkpoints: weapon bone + projected hand positions + midpoint.
			// All projected rigidly from weapon (source offset applied to target).
			struct FGripCheck { FVector SrcPos; FVector TgtPos; };
			TArray<FGripCheck, TInlineAllocator<4>> GripChecks;
			GripChecks.Add({SrcAttachPos, TgtAttachPos});

			if (SrcHandIdxA != INDEX_NONE)
			{
				const FVector SrcHandA = InSourceGlobalPose[SrcHandIdxA].GetLocation();
				GripChecks.Add({SrcHandA, TgtAttachPos + (SrcHandA - SrcAttachPos)});
			}
			if (SrcHandIdxB != INDEX_NONE)
			{
				const FVector SrcHandB = InSourceGlobalPose[SrcHandIdxB].GetLocation();
				GripChecks.Add({SrcHandB, TgtAttachPos + (SrcHandB - SrcAttachPos)});
			}

			// Hand-to-hand midpoint: catches the case where individual hands
			// clear the body surface but the line between them crosses through
			// a volume (e.g. katana grip line through fat belly).
			if (SrcHandIdxA != INDEX_NONE && SrcHandIdxB != INDEX_NONE)
			{
				const FVector SrcHandA = InSourceGlobalPose[SrcHandIdxA].GetLocation();
				const FVector SrcHandB = InSourceGlobalPose[SrcHandIdxB].GetLocation();
				const FVector SrcMid = (SrcHandA + SrcHandB) * 0.5;
				GripChecks.Add({SrcMid, TgtAttachPos + (SrcMid - SrcAttachPos)});
			}

			// Weighted-direction push with proportional dead zone.
			// Direction + magnitude: natural vector sum of shortfall-weighted push directions.
			// Dead zone: ignore shortfalls < 10% of source clearance (scale-independent noise filter).
			constexpr double kClearanceDeadZone = 0.1;
			FVector WeightedPushDir = FVector::ZeroVector;

			for (int32 VolIdx = 0; VolIdx < Settings.TrackingVolumes.Num(); ++VolIdx)
			{
				if (!Settings.TrackingVolumes[VolIdx].bEnabled) continue;
				if (ExcludedMask.IsValidIndex(VolIdx) && ExcludedMask[VolIdx]) continue; // P7: respect ExcludedVolumeBones (.bak133.1)

				const FCachedVolumeTransform& SrcVol = CachedTrackingVolumes[2 * VolIdx];
				const FCachedVolumeTransform& TgtVol = CachedTrackingVolumes[2 * VolIdx + 1];

				// Bounding sphere pre-gate (generous: any grip point could be close)
				const double BoundDist = TgtVol.MaxExtent * 4.0;
				if (FVector::DistSquared(TgtAttachPos, TgtVol.Center) > BoundDist * BoundDist) continue;

				for (const FGripCheck& Check : GripChecks)
				{
					FVector SrcPushDir;
					const double SrcClearance = NearestSurfaceClearance(SrcVol, Check.SrcPos, SrcPushDir);

					FVector TgtPushDir;
					const double TgtClearance = NearestSurfaceClearance(TgtVol, Check.TgtPos, TgtPushDir);

					if (TgtClearance < SrcClearance)
					{
						const double Shortfall = SrcClearance - TgtClearance;
						if (Shortfall > FMath::Abs(SrcClearance) * kClearanceDeadZone)
						{
							WeightedPushDir += TgtPushDir * Shortfall;
						}
					}
				}
			}

			// EMA on clearance push: same pattern as pin anti-pen
			FVector Push = FVector::ZeroVector;
			if (!WeightedPushDir.IsNearlyZero())
			{
				if (InOutCachedPush.IsNearlyZero())
				{
					Push = WeightedPushDir;
				}
				else
				{
					const double Alpha = DtAlpha(((WeightedPushDir | InOutCachedPush) >= 0.0) ? 0.15 : 0.05);
					Push = FMath::Lerp(InOutCachedPush, WeightedPushDir, Alpha);
				}
			}
			InOutCachedPush = Push;
			// (.bak133.4) Don't move the weapon bone here — Pass 1.5 (ComputeWeaponVolPush)
			// feeds through EffectorPushDeltas → pair blending → IK goals, so the entire
			// cluster (weapon + both effectors) moves together. Moving the bone here
			// prevents Pass 1.5 from detecting the intersection. Principle 12.

			return Push;
		};

		const FRetargetSkeleton& SourceSkeleton = InProcessor.GetSkeleton(ERetargetSourceOrTarget::Source);
		if (Settings.bEnableEffectorPairs)
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::None)
			{
				continue;
			}
			const auto& C = CachedPairBones[PairIdx];

			// Primary weapon pin: TwoHanded always; DualWield if bPinAttachBone
			const bool bPinA = Pair.bPinAttachBone;
			if (bPinA)
			{
				PinAttachBone(C.SrcAttachIdx, C.TgtAttachIdx, C.SrcParentIdx, C.TgtParentIdx);

				if (Pair.WeaponMode != EWeaponMode::Glider && Pair.WeaponMode != EWeaponMode::DualWield)
				{
					const int32 SrcHandA = EffectorBoneIndices[Pair.EffectorA].Key;
					const int32 SrcHandB = EffectorBoneIndices[Pair.EffectorB].Key;
					PushAttachBoneForClearance(C.SrcAttachIdx, C.TgtAttachIdx, SrcHandA, SrcHandB, C.ExcludedVolumeMask, CachedClearancePush[PairIdx * 2]);
				}
				// Glider: recenter on hand midpoint — PinAttachBone uses source local offset
				// from parent, which produces an off-center position when the target skeleton
				// has different arm lengths. Recentering preserves the source's vertical/depth
				// offset from hand midpoint but uses the TARGET hands for lateral centering.
				if (Pair.WeaponMode == EWeaponMode::Glider && C.TgtAttachIdx != INDEX_NONE)
				{
					const int32 SrcIdxA = EffectorBoneIndices[Pair.EffectorA].Key;
					const int32 SrcIdxB = EffectorBoneIndices[Pair.EffectorB].Key;
					const int32 TgtIdxA = EffectorBoneIndices[Pair.EffectorA].Value;
					const int32 TgtIdxB = EffectorBoneIndices[Pair.EffectorB].Value;

					if (SrcIdxA != INDEX_NONE && SrcIdxB != INDEX_NONE
						&& TgtIdxA != INDEX_NONE && TgtIdxB != INDEX_NONE)
					{
						const FVector SrcMid = (InSourceGlobalPose[SrcIdxA].GetLocation()
											  + InSourceGlobalPose[SrcIdxB].GetLocation()) * 0.5;
						const FVector SrcOffset = InSourceGlobalPose[C.SrcAttachIdx].GetLocation() - SrcMid;

						const FVector TgtMid = (OutTargetGlobalPose[TgtIdxA].GetLocation()
											  + OutTargetGlobalPose[TgtIdxB].GetLocation()) * 0.5;
						OutTargetGlobalPose[C.TgtAttachIdx].SetLocation(TgtMid + SrcOffset);
					}

					// Apply GliderOffset pre-IK: shift glider bone so volume-frame grip
					// and IK solver naturally position hands at offset locations.
					// TgtCenter in step 6a.5 reads from this bone — offset cascades to hands.
					if (!Pair.GliderOffset.IsNearlyZero())
					{
						const FVector WorldOffset = OutTargetGlobalPose[C.TgtAttachIdx].GetRotation()
							.RotateVector(Pair.GliderOffset);
						OutTargetGlobalPose[C.TgtAttachIdx].SetLocation(
							OutTargetGlobalPose[C.TgtAttachIdx].GetLocation() + WorldOffset);
					}

					auto& Cached = CachedPairBones[PairIdx];
					Cached.CachedGliderPinPos = OutTargetGlobalPose[C.TgtAttachIdx].GetLocation();
					Cached.CachedGliderPinRot = OutTargetGlobalPose[C.TgtAttachIdx].GetRotation();
				}
			}

			// Secondary weapon pin (DualWield only)
			if (Pair.WeaponMode == EWeaponMode::DualWield && Pair.bPinAttachBoneB)
			{
				const int32 SrcParentB = (C.SrcAttachIdxB != INDEX_NONE) ? SourceSkeleton.ParentIndices[C.SrcAttachIdxB] : INDEX_NONE;
				const int32 TgtParentB = (C.TgtAttachIdxB != INDEX_NONE) ? InProcessor.GetTargetSkeleton().ParentIndices[C.TgtAttachIdxB] : INDEX_NONE;
				PinAttachBone(C.SrcAttachIdxB, C.TgtAttachIdxB, SrcParentB, TgtParentB);
				PushAttachBoneForClearance(C.SrcAttachIdxB, C.TgtAttachIdxB, INDEX_NONE, INDEX_NONE, C.ExcludedVolumeMask, CachedClearancePush[PairIdx * 2 + 1]);
			}

			// Per-frame weapon bone position: XYZ=target weapon pos,
			// S1/S2=source hand-to-weapon dist (A/B), S3=clearance push magnitude
			if (bDoLog && C.TgtAttachIdx != INDEX_NONE)
			{
				const FVector TgtWpnPos = OutTargetGlobalPose[C.TgtAttachIdx].GetLocation();
				const FVector SrcWpnPos = (C.SrcAttachIdx != INDEX_NONE)
					? InSourceGlobalPose[C.SrcAttachIdx].GetLocation()
					: FVector::ZeroVector;
				const int32 SrcHandA = EffectorBoneIndices[Pair.EffectorA].Key;
				const int32 SrcHandB = EffectorBoneIndices[Pair.EffectorB].Key;
				LogV(TEXT("Pair"), PairIdx, TEXT("WpnPos"),
					TgtWpnPos,
					(SrcHandA != INDEX_NONE) ? FVector::Dist(SrcWpnPos, InSourceGlobalPose[SrcHandA].GetLocation()) : -1.0,
					(SrcHandB != INDEX_NONE) ? FVector::Dist(SrcWpnPos, InSourceGlobalPose[SrcHandB].GetLocation()) : -1.0,
					CachedClearancePush[PairIdx * 2].Size());
			}
		}
	}

	// --- Effector pair constraint pass ---
	// Preserves relative positioning between paired effectors (e.g. both hands on face, two-handed weapons).
	// Runs after volume accumulation apply, before One Euro filter.
	// Local debug staging (stack-allocated, small count) — flushed under single lock after loop
#if WITH_EDITOR
	struct FPairDebugStage
	{
		FVector SourcePosA, SourcePosB, TargetPosA, TargetPosB, DesiredPosA, DesiredPosB;
		double PairAlpha, FactorA, FactorB, SourceDistance;
		EAimAxisDirection AimAxisDirection;
		double WeaponScaleVal;
		EWeaponMode WeaponModeVal;
		bool bActive, bEnabled, bPinned;
	};
	TArray<FPairDebugStage, TInlineAllocator<4>> PairDebugStaging;
	PairDebugStaging.SetNum(Settings.EffectorPairs.Num());
#endif

	if (Settings.bEnableEffectorPairs)
	for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
	{
		const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
		AimCorrectionQuats[PairIdx] = FQuat::Identity;

		if (!Pair.bEnabled)
		{
			PairAlphas[PairIdx] = 0.0;
#if WITH_EDITOR
			PairDebugStaging[PairIdx].bEnabled = false;
			PairDebugStaging[PairIdx].bActive = false;
#endif
			continue;
		}

		if (!Settings.Effectors.IsValidIndex(Pair.EffectorA) || !Settings.Effectors.IsValidIndex(Pair.EffectorB))
		{
			PairAlphas[PairIdx] = 0.0;
#if WITH_EDITOR
			PairDebugStaging[PairIdx].bEnabled = false;
			PairDebugStaging[PairIdx].bActive = false;
#endif
			continue;
		}

		const auto& [SrcIdxA, TgtIdxA] = EffectorBoneIndices[Pair.EffectorA];
		const auto& [SrcIdxB, TgtIdxB] = EffectorBoneIndices[Pair.EffectorB];
		if (SrcIdxA == INDEX_NONE || SrcIdxB == INDEX_NONE || TgtIdxA == INDEX_NONE || TgtIdxB == INDEX_NONE)
		{
#if WITH_EDITOR
			PairDebugStaging[PairIdx].bEnabled = false;
			PairDebugStaging[PairIdx].bActive = false;
#endif
			continue;
		}

		// 1. Source effector-to-effector vector
		const FVector SrcPosA = InSourceGlobalPose[SrcIdxA].GetLocation();
		const FVector SrcPosB = InSourceGlobalPose[SrcIdxB].GetLocation();
		const FVector SrcRelVec = SrcPosB - SrcPosA;
		const double SrcDist = SrcRelVec.Size();

		// Cache source attach transform and unscaled weapon volume once per pair.
		// Reused by activation distance (scaled) and PairSoftness (unscaled).
		const auto& PairBones = CachedPairBones[PairIdx];

		// Gate pair on unresolved attach bone.
		// When mode requires a weapon bone (anything except bare-hand None)
		// but the bone doesn't exist in the source skeleton, the pair has no
		// valid weapon volume, activation distance is meaningless, and weapon
		// push operates on degenerate data. Skip entirely.
		if (Pair.WeaponMode != EWeaponMode::None
			&& PairBones.SrcAttachIdx == INDEX_NONE)
		{
			PairAlphas[PairIdx] = 0.0;
			SmoothedPairAlpha[PairIdx] = 0.0;
			CachedWeaponPush[PairIdx * 2] = FVector::ZeroVector;
			CachedWeaponPush[PairIdx * 2 + 1] = FVector::ZeroVector;
#if WITH_EDITOR
			PairDebugStaging[PairIdx].bEnabled = true;
			PairDebugStaging[PairIdx].bActive = false;
#endif
			continue;
		}

		// Gate pair on degenerate source attach bone scale (invisible/faded prop).
		// When the prop skeleton scales to zero, child bones collapse and produce
		// degenerate weapon volumes, ActivationT, and corrections.
		// Glider mode is exempt (board doesn't fade).
		if (Pair.WeaponMode != EWeaponMode::Glider
			&& Pair.WeaponMode != EWeaponMode::None
			&& PairBones.SrcAttachIdx != INDEX_NONE)
		{
			const FVector AttachScale = InSourceGlobalPose[PairBones.SrcAttachIdx].GetScale3D();
			if (AttachScale.GetAbsMin() < 0.01)
			{
				PairAlphas[PairIdx] = 0.0;
				SmoothedPairAlpha[PairIdx] = 0.0;
				CachedWeaponPush[PairIdx * 2] = FVector::ZeroVector;
				CachedWeaponPush[PairIdx * 2 + 1] = FVector::ZeroVector;
#if WITH_EDITOR
				PairDebugStaging[PairIdx].bEnabled = true;
				PairDebugStaging[PairIdx].bActive = false;
#endif
				continue;
			}
		}

		FCachedVolumeTransform CachedSrcWeaponVol;
		FTransform CachedSrcAttachTfm;
		FQuat CachedAttachRot = FQuat::Identity;
		bool bHasCachedSrcWeapon = false;
		if (PairBones.SrcAttachIdx != INDEX_NONE && Pair.bEnableWeaponVolume)
		{
			CachedSrcAttachTfm = PairBones.SrcSocketOffset * InSourceGlobalPose[PairBones.SrcAttachIdx];
			CachedAttachRot = CachedSrcAttachTfm.GetRotation();

			CachedSrcWeaponVol.Center = CachedSrcAttachTfm.GetLocation()
				+ CachedAttachRot.RotateVector(Pair.WeaponBoundsOrigin);
			CachedSrcWeaponVol.AxisX = CachedAttachRot.GetAxisX();
			CachedSrcWeaponVol.AxisY = CachedAttachRot.GetAxisY();
			CachedSrcWeaponVol.AxisZ = CachedAttachRot.GetAxisZ();
			CachedSrcWeaponVol.Extents = Pair.WeaponBoundsExtent;
			CachedSrcWeaponVol.MaxExtent = FMath::Max(
				Pair.WeaponBoundsRadius,
				CachedSrcWeaponVol.Extents.GetAbsMax());
			CachedSrcWeaponVol.ShapeType = Pair.WeaponVolumeShape;
			bHasCachedSrcWeapon = true;
		}

		// 1b. Activation distance: off-hand-to-weapon for TwoHanded, hand-to-hand otherwise.
		// TwoHanded: off-hand distance to weapon volume (best) → attach bone → hand-to-hand.
		// All other modes: hand-to-hand distance.
		double ActivationDist = SrcDist;
		{
			const auto& C = CachedPairBones[PairIdx];
			if ((Pair.WeaponMode == EWeaponMode::TwoHanded || Pair.WeaponMode == EWeaponMode::Glider) && C.OffHandEffIdx >= 0)
			{
				const auto& OffHandBones = EffectorBoneIndices[C.OffHandEffIdx == 0 ? Pair.EffectorA : Pair.EffectorB];
				const int32 SrcOffHandIdx = OffHandBones.Key;  // source bone index
				if (SrcOffHandIdx != INDEX_NONE)
				{
					const FVector OffHandPos = InSourceGlobalPose[SrcOffHandIdx].GetLocation();

					if (C.SrcAttachIdx != INDEX_NONE)
					{
						const FVector AttachPos = InSourceGlobalPose[C.SrcAttachIdx].GetLocation();
						const double OffHandToAttach = FVector::Dist(OffHandPos, AttachPos);

						// Cheap pre-check: if off-hand is clearly beyond any activation range,
						// skip expensive weapon volume surface distance computation
						const double SafeWS = FMath::Max(Pair.WeaponScale, 0.0);
						const double WorstReach = Pair.WeaponBoundsOrigin.Size() * SafeWS
							+ FMath::Max(Pair.WeaponBoundsRadius * SafeWS, (Pair.WeaponBoundsExtent * SafeWS).GetAbsMax());
						const double MaxActDist = Pair.PairRange;

						if (OffHandToAttach > MaxActDist + WorstReach)
						{
							// Off-hand beyond activation range — use cheap center distance
							ActivationDist = OffHandToAttach;
						}
						else if (Pair.bEnableWeaponVolume && bHasCachedSrcWeapon)
						{
							// Scaled version from cached axes — only Center offset and Extents differ
							FCachedVolumeTransform SrcWeaponVol = CachedSrcWeaponVol;
							SrcWeaponVol.Center = CachedSrcAttachTfm.GetLocation()
								+ CachedAttachRot.RotateVector(Pair.WeaponBoundsOrigin * SafeWS);
							SrcWeaponVol.Extents = Pair.WeaponBoundsExtent * SafeWS;
							SrcWeaponVol.MaxExtent = FMath::Max(Pair.WeaponBoundsRadius * SafeWS, SrcWeaponVol.Extents.GetAbsMax());

							const FVector ToHand = OffHandPos - SrcWeaponVol.Center;
							const double ToHandLen = ToHand.Size();
							if (ToHandLen > UE_KINDA_SMALL_NUMBER)
							{
								const FVector Dir = ToHand / ToHandLen;
								const FVector SurfPt = ComputeSupportPointCached(SrcWeaponVol, Dir);
								const double CenterToSurf = FVector::Dist(SrcWeaponVol.Center, SurfPt);
								ActivationDist = (ToHandLen <= CenterToSurf) ? 0.0 : FVector::Dist(OffHandPos, SurfPt);
							}
							else
							{
								ActivationDist = 0.0;
							}
						}
						else
						{
							// Fallback: off-hand to attach bone center distance
							ActivationDist = OffHandToAttach;
						}
					}
					// else: falls through to SrcDist (hand-to-hand)
				}
			}
		}

		// Source surface-to-surface for bare-hand pairs
		if (Pair.WeaponMode == EWeaponMode::None
			&& SrcDist > UE_KINDA_SMALL_NUMBER)
		{
			const FCachedVolumeTransform& SrcVolA = CachedEffectorVolumes[2 * Pair.EffectorA];
			const FCachedVolumeTransform& SrcVolB = CachedEffectorVolumes[2 * Pair.EffectorB];
			const FVector DirAB = SrcRelVec / SrcDist;

			const FVector SurfA = ComputeSupportPointCached(SrcVolA,  DirAB);
			const FVector SurfB = ComputeSupportPointCached(SrcVolB, -DirAB);
			ActivationDist = FVector::Dist(SurfA, SurfB);
		}
		// DualWield: per-hand weapon proximity — activate when either hand is near its weapon
		else if (Pair.WeaponMode == EWeaponMode::DualWield)
		{
			const auto& C = CachedPairBones[PairIdx];
			double DistA = SrcDist, DistB = SrcDist;
			if (C.SrcAttachIdx != INDEX_NONE)
			{
				DistA = FVector::Dist(SrcPosA, InSourceGlobalPose[C.SrcAttachIdx].GetLocation());
			}
			if (C.SrcAttachIdxB != INDEX_NONE)
			{
				DistB = FVector::Dist(SrcPosB, InSourceGlobalPose[C.SrcAttachIdxB].GetLocation());
			}
			ActivationDist = FMath::Min(DistA, DistB);
			if (bDoLog)
			{
				LogV(TEXT("Pair"), PairIdx, TEXT("DWAct"),
					FVector(DistA, DistB, ActivationDist),
					SrcDist, 0.0, 0.0);
			}
		}

		// 2. Activation gate — single ramp from PairRange
		double ActivationT = 0.0;
		if (Pair.WeaponMode == EWeaponMode::Glider)
		{
			ActivationT = 1.0;
		}
		else if (Pair.PairRange > UE_KINDA_SMALL_NUMBER && ActivationDist < Pair.PairRange)
		{
			const double RawT = 1.0 - FMath::Clamp(ActivationDist / Pair.PairRange, 0.0, 1.0);
				ActivationT = ApplyFalloff(RawT, Pair.ActivationFalloff);
		}
		double PairAlpha = ActivationT * Pair.PairWeight;
		const bool bActive = PairAlpha > UE_KINDA_SMALL_NUMBER;
		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("Act"), SrcPosA, ActivationDist, ActivationT, static_cast<double>(Pair.WeaponMode)); }

		// Cache for intersection check pass
		PairAlphas[PairIdx] = PairAlpha;

		// 3. Map source relative vector to target frame
		const FQuat SrcRotA = InSourceGlobalPose[SrcIdxA].GetRotation();
		const FQuat TgtRotA = OutTargetGlobalPose[TgtIdxA].GetRotation();
		FVector DesiredRelVec;
		if (Pair.AimAxisDirection != EAimAxisDirection::None)
		{
			// Project source aim to a world target point, then aim target weapon at that point.
			// This accounts for height/position differences so both characters converge on the same aim target.
			// The AimCorrection quat is also cached so RunAfterParent() can rotate the attach bone to match.
			DesiredRelVec = SrcRelVec;  // start with component-space vector, then apply aim correction
			if (!Pair.AttachBoneName.IsNone())
			{
				const int32 SrcAimIdx = CachedPairBones[PairIdx].SrcAttachIdx;
				const int32 TgtAimIdx = CachedPairBones[PairIdx].TgtAttachIdx;
				if (SrcAimIdx != INDEX_NONE && TgtAimIdx != INDEX_NONE)
				{
					const FVector AxisDir = GetAimAxisDir(Pair);

					// Source aim direction and projected world target point
					const FVector SrcAimDir = InSourceGlobalPose[SrcAimIdx].GetRotation().RotateVector(AxisDir);
					const FVector SrcAttachPos = InSourceGlobalPose[SrcAimIdx].GetLocation();
					const FVector AimTarget = SrcAttachPos + SrcAimDir * Pair.AimProjectionDistance;

					// Target's required aim direction to converge on the same world point
					const FVector TgtAttachPos = OutTargetGlobalPose[TgtAimIdx].GetLocation();
					const FVector TgtDesiredAimDir = (AimTarget - TgtAttachPos).GetSafeNormal();

					// Current target aim direction
					const FVector TgtCurrentAimDir = OutTargetGlobalPose[TgtAimIdx].GetRotation().RotateVector(AxisDir);

					if (!TgtCurrentAimDir.IsNearlyZero() && !TgtDesiredAimDir.IsNearlyZero())
					{
						const FQuat AimCorrection = FQuat::FindBetweenNormals(TgtCurrentAimDir.GetSafeNormal(), TgtDesiredAimDir);
						DesiredRelVec = AimCorrection.RotateVector(DesiredRelVec);
						AimCorrectionQuats[PairIdx] = AimCorrection;
					}
				}
			}
		}
		else
		{
			const FQuat DeltaRot = TgtRotA * SrcRotA.Inverse();
			DesiredRelVec = DeltaRot.RotateVector(SrcRelVec);
		}

		const double SafeWeaponScale = FMath::Max(Pair.WeaponScale, 0.0);

		// 4. Asymmetry — stable AnchorBias for all modes (no per-frame fluctuation)
		double FactorA = Pair.AnchorBias;
		double FactorB = 1.0 - Pair.AnchorBias;
		// Glider + DualWield: both hands fully track grip positions (no anchor asymmetry).
		// DualWield: each hand independently grips its own weapon — bias is meaningless.
		if (Pair.WeaponMode == EWeaponMode::Glider || Pair.WeaponMode == EWeaponMode::DualWield)
		{
			FactorA = FactorB = 1.0;
		}

		// 5. Current target positions (post volume-accumulation)
		FVector TgtPosA, TgtPosB;
		if (FIKRigGoal* GoalA = EffectorGoals[Pair.EffectorA])
		{
			TgtPosA = GoalA->Position;
		}
		else
		{
			TgtPosA = OutTargetGlobalPose[TgtIdxA].GetLocation();
		}
		if (FIKRigGoal* GoalB = EffectorGoals[Pair.EffectorB])
		{
			TgtPosB = GoalB->Position;
		}
		else
		{
			TgtPosB = OutTargetGlobalPose[TgtIdxB].GetLocation();
		}

		// 5b. Landmark pair refinement — refine DesiredRelVec using sub-bone measurements
		// Gate on PairAlpha + global landmark enable.
		// Skip for TwoHanded: cross-pair landmarks are all effector-side (fingertips/palms)
		// and introduce body proportion scaling via target dA/dB offsets.  The weapon is a
		// fixed-size object — its hand-to-hand distance should NOT scale with body proportions.
		// Weapon volume drives the grip relationship instead.  Tracking volume landmarks
		// (spine, pelvis) are a separate pipeline and remain active. (.bak133.5)
		if (Settings.bEnableLandmarks && CrossPairRanges[PairIdx].Count > 0 && PairAlpha > UE_KINDA_SMALL_NUMBER
			&& Pair.WeaponMode != EWeaponMode::TwoHanded)
		{
			// Aim/local rotation is constant for all cross-pairs — compute once
			const FQuat VecModeRot = (Pair.AimAxisDirection != EAimAxisDirection::None)
				? AimCorrectionQuats[PairIdx]
				: TgtRotA * SrcRotA.Inverse();
			// (WeaponScale is applied as a pivot correction on desired positions, not per-landmark vector)

			// FK hand positions (constant across all cross-pairs — hoist out of inner loop)
			const FVector FKHandA = OutTargetGlobalPose[TgtIdxA].GetLocation();
			const FVector FKHandB = OutTargetGlobalPose[TgtIdxB].GetLocation();

			FVector RefinedAccum = FVector::ZeroVector;
			double RefinedWeight = 0.0;

			const FCrossPairRange& CPRange = CrossPairRanges[PairIdx];
			for (int32 CPIdx = CPRange.Offset; CPIdx < CPRange.Offset + CPRange.Count; ++CPIdx)
			{
				const FLandmarkCrossPair& CP = LandmarkCrossPairs[CPIdx];
				const FProximityLandmark& LmkA = Settings.Landmarks[CP.LmkIdxA];
				const FProximityLandmark& LmkB = Settings.Landmarks[CP.LmkIdxB];
				if (!LmkA.bEnabled || !LmkB.bEnabled) continue;

				// Source landmark positions
				const FVector SrcLmkA = InSourceGlobalPose[CP.SrcBoneA].TransformPosition(LmkA.SourceLocalOffset);
				const FVector SrcLmkB = InSourceGlobalPose[CP.SrcBoneB].TransformPosition(LmkB.SourceLocalOffset);

				// Cross-over detection: if landmarks have crossed relative to effectors,
				// this cross-pair would pull hands through each other — skip it.
				const FVector SrcLmkVec = SrcLmkB - SrcLmkA;
				if (FVector::DotProduct(SrcRelVec, SrcLmkVec) < 0.0)
				{
					continue;
				}

				// Source distance gate (squared to defer sqrt) + weight
				const double SrcLmkDistSq = FVector::DistSquared(SrcLmkA, SrcLmkB);
				const double EffRadius = FMath::Max(LmkA.Radius, LmkB.Radius);
				const double GateDist = EffRadius * 3.0;
				if (SrcLmkDistSq > GateDist * GateDist) continue;

				const double SrcLmkDist = FMath::Sqrt(SrcLmkDistSq);
				constexpr double kLandmarkLambda = 0.5;
				double W = CachedWeightFn(SrcLmkDist, EffRadius, kLandmarkLambda);
				W *= LmkA.Weight * LmkB.Weight * Settings.PairLandmarkWeightMultiplier;
				if (W < UE_KINDA_SMALL_NUMBER) continue;

#if WITH_EDITOR
				// Mark both landmarks as active for debug draw
				if (DebugDrawInfo.Landmarks.IsValidIndex(CP.LmkIdxA))
				{
					DebugDrawInfo.Landmarks[CP.LmkIdxA].bActive = true;
				}
				if (DebugDrawInfo.Landmarks.IsValidIndex(CP.LmkIdxB))
				{
					DebugDrawInfo.Landmarks[CP.LmkIdxB].bActive = true;
				}
#endif

				// Map source landmark vector through aim/local rotation (hoisted above)
				const FVector DesiredLmkVec = VecModeRot.RotateVector(SrcLmkB - SrcLmkA);

				// Target landmark positions (FK-posed, current hand position)
				const FVector ResTgtOffA = LmkA.TargetLocalOffset.IsZero()
					? AutoLandmarkTargetOffsets[CP.LmkIdxA] : LmkA.TargetLocalOffset;
				const FVector ResTgtOffB = LmkB.TargetLocalOffset.IsZero()
					? AutoLandmarkTargetOffsets[CP.LmkIdxB] : LmkB.TargetLocalOffset;
				const FVector TgtLmkA = OutTargetGlobalPose[CP.TgtBoneA].TransformPosition(ResTgtOffA);
				const FVector TgtLmkB = OutTargetGlobalPose[CP.TgtBoneB].TransformPosition(ResTgtOffB);

				// Rigid offsets: FK hand -> FK landmark (both from OutTargetGlobalPose).
				// TgtPosA/B are post-accumulation (from Goal->Position) but TgtLmkA/B are FK
				// (OutTargetGlobalPose isn't updated by the goal-path apply pass), so we must
				// use FK hand positions for a consistent subtraction.
				// FKHandA/B hoisted above the cross-pair loop.
				const FVector dA = TgtLmkA - FKHandA;
				const FVector dB = TgtLmkB - FKHandB;

				// Convert landmark-level desired vector to effector-level:
				// Want: (HandB + dB) - (HandA + dA) = DesiredLmkVec
				// So:   HandB - HandA = DesiredLmkVec + dA - dB
				const FVector EffDesired = DesiredLmkVec + dA - dB;

				RefinedAccum += W * EffDesired;
				RefinedWeight += W;
			}

			if (RefinedWeight > UE_KINDA_SMALL_NUMBER)
			{
				const FVector AvgRefined = RefinedAccum / RefinedWeight;
				const double BlendAlpha = FMath::Min(RefinedWeight, 1.0);
				DesiredRelVec = FMath::Lerp(DesiredRelVec, AvgRefined, BlendAlpha);
			}
		}

		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("Rel"), DesiredRelVec, SafeWeaponScale, SrcDist, DesiredRelVec.Size()); }

		// 5c. Interposition pair gate.
		// Signal 1 (TwoHanded only): CONNECTION — hands on weapon OBB? → PairSoftness (0=rigid, 1=soft)
		// Signal 2 (all modes except Glider): INTERPOSITION — body between hands more on target than source?
		// Reduction = PairSoftness × Interposition. Non-weapon pairs are always fully soft.
		// Also computes SourceProx for step 5c.5 (source proximity gate).
		double SourceProx = 1.0;
		// Pair-level body proportion scale — distances between hands scale with body size
		const double PairBodyScale = 0.5 * (EffectorChainInfos[Pair.EffectorA].AvgProportionScale
			+ EffectorChainInfos[Pair.EffectorB].AvgProportionScale);
		{
			const auto& C = CachedPairBones[PairIdx];
			double PairSoftness = 1.0; // No rigid link → fully soft (interposition alone drives reduction)

			// Signal 1: Weapon connection (TwoHanded only — needs weapon OBB)
			if (C.SrcAttachIdx != INDEX_NONE && C.TgtAttachIdx != INDEX_NONE
				&& Pair.WeaponMode == EWeaponMode::TwoHanded && bHasCachedSrcWeapon)
			{
				// Unscaled source weapon — use cached directly
				FVector PushDirA, PushDirB;
				const double SrcClearA = NearestSurfaceClearance(CachedSrcWeaponVol, SrcPosA, PushDirA);
				const double SrcClearB = NearestSurfaceClearance(CachedSrcWeaponVol, SrcPosB, PushDirB);

				// Self-calibrating ContactSlack: source IS gripping, so source
				// clearance on first active frame defines the grip baseline.
				// Adapts to weapon OBB size — small pistol gives ~12cm, large
				// rifle gives ~3cm. No PairBodyScale: source vs source. (.bak133.5)
				if (CachedGripClearance[PairIdx] < UE_KINDA_SMALL_NUMBER)
				{
					CachedGripClearance[PairIdx] = FMath::Max(SrcClearA, SrcClearB);
				}
				const double ContactSlack = CachedGripClearance[PairIdx] + 4.0; // margin for animation variance
				const double DisconnectA = FMath::Max(0.0, SrcClearA - ContactSlack);
				const double DisconnectB = FMath::Max(0.0, SrcClearB - ContactSlack);
				const double WorstDisconnect = FMath::Max(DisconnectA, DisconnectB);

				// Source proximity: dual-signal authority gate.
				// Signal A: OBB surface distance — precise when bounds correct.
				// Signal B: attach-bone distance — robust when bounds inflated by attachments.
				// SourceProx = max(A, B): optimistic — if EITHER signal says hands
				// are near weapon, pair stays active. OBB wins for correct bounds
				// (small sign), attach wins for inflated bounds (scene component).
				{
					const double ProxRamp = 30.0 * PairBodyScale; // cm — scales with body proportion
					auto SrcProxFn = [](double Disconnect, double Ramp) -> double
					{
						const double T = FMath::Clamp(Disconnect / Ramp, 0.0, 1.0);
						return (1.0 - T) * (1.0 - T) * (1.0 + 2.0 * T); // C1-smooth inverse step
					};
					// Best-case (Max) across hands: if EITHER hand is on the weapon,
					// the pair stays active. The pair constraint preserves the hand-to-hand
					// vector — killing it because one hand intentionally departs (bow string
					// draw, drumstick lift, reload off-hand) defeats the purpose.
					// Both hands must leave for the pair to fully relax.
					const double OBBProx = FMath::Max(SrcProxFn(DisconnectA, ProxRamp),
													  SrcProxFn(DisconnectB, ProxRamp));

					// Attach-bone distance signal: how far is each hand from the grip point?
					// Normalized by MaxExtent so it self-calibrates to weapon size.
					// Onset at 1.0x MaxExtent, full fade at 1.5x.
					// Best-case: closest hand, not farthest.
					const FVector AttachPos = CachedSrcAttachTfm.GetLocation();
					const double AttachDistA = FVector::Dist(SrcPosA, AttachPos);
					const double AttachDistB = FVector::Dist(SrcPosB, AttachPos);
					const double SafeMaxExtent = FMath::Max(CachedSrcWeaponVol.MaxExtent, 1.0);
					const double BestAttachNorm = FMath::Min(AttachDistA, AttachDistB) / SafeMaxExtent;
					const double AttachProx = SrcProxFn(
						FMath::Max(0.0, BestAttachNorm - 1.0) * SafeMaxExtent,
						0.5 * SafeMaxExtent);

					SourceProx = FMath::Max(OBBProx, AttachProx);

					if (bDoLog)
					{
						LogV(TEXT("Pair"), PairIdx, TEXT("SrcD"),
							FVector(SrcClearA, SrcClearB, FMath::Max(AttachDistA, AttachDistB)),
							DisconnectA, DisconnectB, CachedSrcWeaponVol.MaxExtent);

						// Hand positions in weapon OBB local frame — shows exactly where
						// hands sit relative to box faces (compare against WepVolExt)
						const FVector DeltaA = SrcPosA - CachedSrcWeaponVol.Center;
						const FVector LocalA(DeltaA | CachedSrcWeaponVol.AxisX,
							DeltaA | CachedSrcWeaponVol.AxisY, DeltaA | CachedSrcWeaponVol.AxisZ);
						const FVector DeltaB = SrcPosB - CachedSrcWeaponVol.Center;
						const FVector LocalB(DeltaB | CachedSrcWeaponVol.AxisX,
							DeltaB | CachedSrcWeaponVol.AxisY, DeltaB | CachedSrcWeaponVol.AxisZ);
						LogV(TEXT("Pair"), PairIdx, TEXT("WpnLA"), LocalA,
							CachedSrcWeaponVol.Extents.X, CachedSrcWeaponVol.Extents.Y, CachedSrcWeaponVol.Extents.Z);
						LogV(TEXT("Pair"), PairIdx, TEXT("WpnLB"), LocalB,
							static_cast<double>(CachedSrcWeaponVol.ShapeType), 0.0, 0.0);
					}
				}

				// Pair softness: 0 = both hands on weapon (rigid), 1 = hand far off (soft)
				// ContactRamp also self-calibrates: ramp over one grip-clearance width
				// beyond the slack boundary. (.bak133.5)
				const double ContactRamp = FMath::Max(CachedGripClearance[PairIdx], 4.0);
				PairSoftness = FMath::Clamp(WorstDisconnect / ContactRamp, 0.0, 1.0);
			} // end Signal 1 (TwoHanded)

			// Save weapon-OBB softness before proximity override.
			// Interposition gate uses this so body-between-hands can still
			// reduce pair alpha even when ActivationT fires for thin weapons.
			const double WeaponSoftness = PairSoftness;

			// Activation proximity override: close hands = gripping regardless of weapon OBB geometry.
			// Handles small/narrow weapons (pistol X=4cm) where surface clearance exceeds ContactSlack.
			PairSoftness = FMath::Min(PairSoftness, 1.0 - ActivationT);

			// Grip confirmation boost: when weapon-OBB contact indicates hands
			// are near weapon (low PairSoftness), boost ActivationT to match.
			// Self-limiting: 1.0-PairSoftness naturally scales with disconnect.
			// Soft=0→boost to 1.0, =0.3→boost to 0.7, =1.0→no boost. (.bak133.5)
			if (ActivationT < (1.0 - PairSoftness))
			{
				ActivationT = 1.0 - PairSoftness;
				PairAlpha = ActivationT * Pair.PairWeight;
				PairAlphas[PairIdx] = PairAlpha;
			}

			// Signal 2: Body interposition (all modes except Glider)
			// Gated on WeaponSoftness (pre-override) so interposition runs
			// even when ActivationT overrides PairSoftness for proximity.
			double WorstShortfall = 0.0;
			if (Pair.WeaponMode != EWeaponMode::Glider && WeaponSoftness > UE_KINDA_SMALL_NUMBER)
			{
				const FVector SrcMid = (SrcPosA + SrcPosB) * 0.5;
				const FVector TgtMid = (TgtPosA + TgtPosB) * 0.5;
				const int32 NumVolumes = Settings.TrackingVolumes.Num();
				for (int32 VolIdx = 0; VolIdx < NumVolumes; ++VolIdx)
				{
					if (!Settings.TrackingVolumes[VolIdx].bEnabled)
					{
						continue;
					}
					if (C.ExcludedVolumeMask.IsValidIndex(VolIdx) && C.ExcludedVolumeMask[VolIdx])
					{
						continue;
					}
					const FCachedVolumeTransform& SrcVol = CachedTrackingVolumes[2 * VolIdx];
					const FCachedVolumeTransform& TgtVol = CachedTrackingVolumes[2 * VolIdx + 1];

					// Opposite-side test: is this volume genuinely between the hands?
					// If both hands are pushed the same direction from the volume,
					// the volume is on one side of the pair — not interposing.
					FVector TgtPushA, TgtPushB;
					NearestSurfaceClearance(TgtVol, TgtPosA, TgtPushA);
					NearestSurfaceClearance(TgtVol, TgtPosB, TgtPushB);
					if ((TgtPushA | TgtPushB) > 0.0)
					{
						continue;
					}

					FVector SrcMidPush, TgtMidPush;
					const double SrcMidClear = NearestSurfaceClearance(SrcVol, SrcMid, SrcMidPush);
					const double TgtMidClear = NearestSurfaceClearance(TgtVol, TgtMid, TgtMidPush);

					// Gate: target midpoint deeper than source.
					// Ramped penetration factor replaces the old binary TgtMidClear < 0
					// threshold — that hard gate toggled frame-to-frame when the midpoint
					// sat near a volume surface (campussire: two hand props with crossing
					// hands), feeding an alternating signal into PairAlpha that the
					// temporal filter couldn't fully damp.
					if (TgtMidClear < SrcMidClear)
					{
						const double Shortfall = SrcMidClear - TgtMidClear;
						// Smooth ramp: full effect when midpoint well inside volume,
						// fades to zero at surface. 2 cm transition zone.
						const double PenRamp = FMath::Clamp(-TgtMidClear / 2.0, 0.0, 1.0);
						WorstShortfall = FMath::Max(WorstShortfall, Shortfall * PenRamp);
					}
				}

				if (WorstShortfall > 0.0)
				{
					const double RampDist = 10.0 * PairBodyScale; // cm — scales with body proportion
					const double Interposition = FMath::Clamp(WorstShortfall / RampDist, 0.0, 1.0);
					const double Reduction = WeaponSoftness * Interposition;
					PairAlpha *= (1.0 - Reduction);
					PairAlphas[PairIdx] = PairAlpha;
				}
			}
			if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("Gate"), FVector::ZeroVector, PairSoftness, PairAlpha, WorstShortfall); }
		}

		// 5c.5. Source proximity gate — when source animation moves a hand away
		// from the weapon, pair relaxes. Observation, not prescription.
		if (SourceProx < 1.0 - UE_KINDA_SMALL_NUMBER)
		{
			PairAlpha *= SourceProx;
			PairAlphas[PairIdx] = PairAlpha;
		}
		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("SrcP"), FVector::ZeroVector, SourceProx, PairAlpha); }

		// 5d. Rate-clamp on PairAlpha — constant-speed transitions prevent
		// arm pops from rapid pair alpha oscillation during mode changes
		// and transient interposition signals.
		// 4.0/s = full 0→1 in ~0.25s. Frame-rate independent.
		if (Settings.bFilterPairAlpha)
		{
			const double MaxDelta = 4.0 * InDeltaTime;
			const double Prev = SmoothedPairAlpha[PairIdx];
			PairAlpha = FMath::Clamp(PairAlpha, Prev - MaxDelta, Prev + MaxDelta);
			SmoothedPairAlpha[PairIdx] = PairAlpha;
			PairAlphas[PairIdx] = PairAlpha;
		}

		// 5e. Force SPA to zero during warmup — prevent stale pair authority
		// from previous emote contaminating new emote's first frames.
		// ResetTemporalState zeros SPA, but pair activation above recomputes
		// it from the current FK pose in the same frame.
		if (FilterWarmupFrames > 0)
		{
			SmoothedPairAlpha[PairIdx] = 0.0;
			PairAlphas[PairIdx] = 0.0;
			PairAlpha = 0.0;
		}

		// 6. Compute desired positions
		FVector DesiredB_fromA = TgtPosA + DesiredRelVec;
		FVector DesiredA_fromB = TgtPosB - DesiredRelVec;

		// 6a.5. Weapon-bone-relative grip (Glider + DualWield): each hand at source
		// offset from weapon bone, with SafeWeaponScale.
		// Glider: both hands relative to SAME weapon bone.
		// DualWield: each hand relative to its OWN weapon bone (independent props).
		// TwoHanded uses DesiredRelVec (step 6) -- corrected main hand anchor is more stable.
		{
			const auto& C = CachedPairBones[PairIdx];
			const bool bWeaponAnchor = (C.SrcAttachIdx != INDEX_NONE && C.TgtAttachIdx != INDEX_NONE);
			if (bWeaponAnchor && Pair.WeaponMode == EWeaponMode::Glider)
			{
				const FTransform SrcSocketTfm = C.SrcSocketOffset * InSourceGlobalPose[C.SrcAttachIdx];
				const FTransform TgtSocketTfm = C.TgtSocketOffset * OutTargetGlobalPose[C.TgtAttachIdx];
				const FVector SrcCenter = SrcSocketTfm.TransformPosition(Pair.WeaponBoundsOrigin);
				const FQuat  SrcRot    = SrcSocketTfm.GetRotation();
				const FVector TgtCenter = TgtSocketTfm.TransformPosition(Pair.WeaponBoundsOrigin);
				const FQuat  TgtRot    = TgtSocketTfm.GetRotation();

				auto VolumeRelativeGrip = [&](int32 SrcBoneIdx) -> FVector
				{
					const FVector SrcHandPos = InSourceGlobalPose[SrcBoneIdx].GetLocation();
					const FVector LocalVec = SrcRot.UnrotateVector(SrcHandPos - SrcCenter);
					return TgtCenter + TgtRot.RotateVector(LocalVec * SafeWeaponScale);
				};

				DesiredA_fromB = VolumeRelativeGrip(SrcIdxA);
				DesiredB_fromA = VolumeRelativeGrip(SrcIdxB);
			}
			else if (Pair.WeaponMode == EWeaponMode::DualWield
					 && bWeaponAnchor
					 && C.SrcAttachIdxB != INDEX_NONE && C.TgtAttachIdxB != INDEX_NONE)
			{
				// DualWield: each hand grips its OWN weapon independently.
				// Hand A → weapon A (AttachIdx), Hand B → weapon B (AttachIdxB).
				auto PerWeaponGrip = [&](int32 SrcBoneIdx,
										  int32 SrcWpnIdx, const FTransform& SrcSocketOff,
										  int32 TgtWpnIdx, const FTransform& TgtSocketOff) -> FVector
				{
					const FTransform SrcTfm = SrcSocketOff * InSourceGlobalPose[SrcWpnIdx];
					const FTransform TgtTfm = TgtSocketOff * OutTargetGlobalPose[TgtWpnIdx];
					const FVector SrcCenter = SrcTfm.TransformPosition(Pair.WeaponBoundsOrigin);
					const FQuat   SrcRot   = SrcTfm.GetRotation();
					const FVector TgtCenter = TgtTfm.TransformPosition(Pair.WeaponBoundsOrigin);
					const FQuat   TgtRot   = TgtTfm.GetRotation();

					const FVector SrcHandPos = InSourceGlobalPose[SrcBoneIdx].GetLocation();
					const FVector LocalVec = SrcRot.UnrotateVector(SrcHandPos - SrcCenter);
					return TgtCenter + TgtRot.RotateVector(LocalVec * SafeWeaponScale);
				};

				DesiredA_fromB = PerWeaponGrip(SrcIdxA,
					C.SrcAttachIdx, C.SrcSocketOffset,
					C.TgtAttachIdx, C.TgtSocketOffset);
				DesiredB_fromA = PerWeaponGrip(SrcIdxB,
					C.SrcAttachIdxB, C.SrcSocketOffsetB,
					C.TgtAttachIdxB, C.TgtSocketOffsetB);

				if (bDoLog)
				{
					LogV(TEXT("Pair"), PairIdx, TEXT("DWGrip"),
						DesiredA_fromB,
						FVector::Dist(DesiredA_fromB, TgtPosA),
						FVector::Dist(DesiredB_fromA, TgtPosB), 0.0);
				}
			}
		}

		// 6b. Source-aware weapon scale (.bak131.4)
		// Observe source hand→weapon offsets, apply WeaponScale, shift cluster to preserve DnD midpoint.
		// Cache scaled offsets so RunAfterParent can position weapon from IK-solved hands.
		if (Pair.WeaponMode == EWeaponMode::TwoHanded
			&& !FMath::IsNearlyEqual(SafeWeaponScale, 1.0))
		{
			const auto& C = CachedPairBones[PairIdx];
			if (C.SrcAttachIdx != INDEX_NONE && C.TgtAttachIdx != INDEX_NONE)
			{
				// Source hand positions relative to weapon bone
				const FVector SrcWeaponPos = InSourceGlobalPose[C.SrcAttachIdx].GetLocation();
				const FVector SrcOffsetA = SrcPosA - SrcWeaponPos;
				const FVector SrcOffsetB = SrcPosB - SrcWeaponPos;

				// Rotate offsets to target frame (same rotation as DesiredRelVec)
				const FQuat VecRot = (Pair.AimAxisDirection != EAimAxisDirection::None)
					? AimCorrectionQuats[PairIdx]
					: (TgtRotA * SrcRotA.Inverse());
				const FVector TgtOffsetA = VecRot.RotateVector(SrcOffsetA) * SafeWeaponScale;
				const FVector TgtOffsetB = VecRot.RotateVector(SrcOffsetB) * SafeWeaponScale;

				// Scaled hand positions from weapon bone (pre-IK)
				const FVector TgtWeaponPos = OutTargetGlobalPose[C.TgtAttachIdx].GetLocation();
				const FVector ScaledA = TgtWeaponPos + TgtOffsetA;
				const FVector ScaledB = TgtWeaponPos + TgtOffsetB;

				// DnD preservation: shift cluster so midpoint matches DnD midpoint
				const FVector DnDMid = (DesiredA_fromB + DesiredB_fromA) * 0.5;
				const FVector ScaledMid = (ScaledA + ScaledB) * 0.5;
				const FVector ClusterShift = DnDMid - ScaledMid;

				DesiredA_fromB = ScaledA + ClusterShift;
				DesiredB_fromA = ScaledB + ClusterShift;

				// Cache scaled offsets for RunAfterParent: weapon pos = hand - offset
				CachedWeaponScale[PairIdx].OffsetA = TgtOffsetA;
				CachedWeaponScale[PairIdx].OffsetB = TgtOffsetB;
				CachedWeaponScale[PairIdx].bActive = true;
			}
		}
		else if (CachedWeaponScale.IsValidIndex(PairIdx))
		{
			CachedWeaponScale[PairIdx].bActive = false;
		}


		// 7. Apply with asymmetric blending + per-effector feasibility weight
		// Same quadratic falloff as volume pairs and landmarks — prevents the pair
		// constraint from pushing hands into the IK solver's near-singularity zone
		// (near full arm extension), which causes pops on shorter-limbed characters.
		auto ComputePairFeasWeight = [&](int32 EffIdx, const FVector& DesiredPos) -> double
		{
			const FEffectorChainInfo& CI = EffectorChainInfos[EffIdx];
			if (CI.ChainRootIdx == INDEX_NONE || CI.ChainLength <= 0.0)
			{
				return 1.0;
			}
			const FVector RootPos = OutTargetGlobalPose[CI.ChainRootIdx].GetLocation();
			const double DistSq = FVector::DistSquared(DesiredPos, RootPos);
			const double ChainLenSq = CI.ChainLength * CI.ChainLength;
			if (DistSq <= ChainLenSq)
			{
				return 1.0;
			}
			const double SlackBound = CI.ChainLength * (1.0 + Settings.FeasibilityReachSlack);
			const double SlackBoundSq = SlackBound * SlackBound;
			if (DistSq >= SlackBoundSq)
			{
				return 0.0;
			}
			const double SlackDist = SlackBound - CI.ChainLength;
			if (SlackDist <= UE_KINDA_SMALL_NUMBER)
			{
				return 0.0;
			}
			const double Overshoot = FMath::Sqrt(DistSq) - CI.ChainLength;
			const double T = Overshoot / SlackDist;
			return (1.0 - T) * (1.0 - T) * (1.0 + 2.0 * T); // C1-continuous smoothstep
		};

		FVector FinalPosA = TgtPosA;
		FVector FinalPosB = TgtPosB;
		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("Pre"), TgtPosA, PairAlpha, ActivationDist, ActivationT); }
		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("PreB"), TgtPosB, SafeWeaponScale, FactorA, FactorB); }
		if (bActive && PairAlpha > UE_KINDA_SMALL_NUMBER && !Settings.bDryRun)
		{
			const double FeasWA = ComputePairFeasWeight(Pair.EffectorA, DesiredA_fromB);
			const double FeasWB = ComputePairFeasWeight(Pair.EffectorB, DesiredB_fromA);
			if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("Feas"), DesiredA_fromB, FeasWA, FeasWB, PairAlpha * FactorA * FeasWA); }
			FinalPosA = FMath::Lerp(TgtPosA, DesiredA_fromB, PairAlpha * FactorA * FeasWA);
			FinalPosB = FMath::Lerp(TgtPosB, DesiredB_fromA, PairAlpha * FactorB * FeasWB);

			if (FIKRigGoal* GoalA = EffectorGoals[Pair.EffectorA])
			{
				GoalA->Position = FinalPosA;
			}
			else
			{
				FTransform NewTfm = OutTargetGlobalPose[TgtIdxA];
				NewTfm.SetLocation(FinalPosA);
				InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(TgtIdxA, NewTfm, OutTargetGlobalPose);
			}

			if (FIKRigGoal* GoalB = EffectorGoals[Pair.EffectorB])
			{
				GoalB->Position = FinalPosB;
			}
			else
			{
				FTransform NewTfm = OutTargetGlobalPose[TgtIdxB];
				NewTfm.SetLocation(FinalPosB);
				InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(TgtIdxB, NewTfm, OutTargetGlobalPose);
			}
		}
		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("PostA"), FinalPosA, PairAlpha, (FinalPosA - TgtPosA).Size()); }
		if (bDoLog) { LogV(TEXT("Pair"), PairIdx, TEXT("PostB"), FinalPosB, PairAlpha, (FinalPosB - TgtPosB).Size()); }

#if WITH_EDITOR
		{
			auto& D = PairDebugStaging[PairIdx];
			D.bEnabled = true;
			D.bActive = bActive;
			D.SourcePosA = SrcPosA;
			D.SourcePosB = SrcPosB;
			D.TargetPosA = FinalPosA;
			D.TargetPosB = FinalPosB;
			D.DesiredPosA = DesiredA_fromB;
			D.DesiredPosB = DesiredB_fromA;
			D.PairAlpha = PairAlpha;
			D.FactorA = FactorA;
			D.FactorB = FactorB;
			D.SourceDistance = ActivationDist;
			D.AimAxisDirection = Pair.AimAxisDirection;
			D.WeaponScaleVal = SafeWeaponScale;
			D.WeaponModeVal = Pair.WeaponMode;
			D.bPinned = Pair.bPinAttachBone && Pair.WeaponMode != EWeaponMode::None;
		}
#endif
	}

#if WITH_EDITOR
	// Flush all pair constraint debug data under a single lock
	if (Settings.bEnableEffectorPairs)
	{
		FScopeLock Lock(&DebugDataMutex);
		for (int32 PairIdx = 0; PairIdx < PairDebugStaging.Num(); ++PairIdx)
		{
			if (!DebugDrawInfo.PairConstraints.IsValidIndex(PairIdx))
			{
				continue;
			}
			const auto& S = PairDebugStaging[PairIdx];
			auto& D = DebugDrawInfo.PairConstraints[PairIdx];
			D.bEnabled = S.bEnabled;
			D.bActive = S.bActive;
			D.SourcePosA = S.SourcePosA;
			D.SourcePosB = S.SourcePosB;
			D.TargetPosA = S.TargetPosA;
			D.TargetPosB = S.TargetPosB;
			D.DesiredPosA = S.DesiredPosA;
			D.DesiredPosB = S.DesiredPosB;
			D.PairAlpha = S.PairAlpha;
			D.FactorA = S.FactorA;
			D.FactorB = S.FactorB;
			D.SourceDistance = S.SourceDistance;
			D.AimAxisDirection = S.AimAxisDirection;
			D.WeaponScale = S.WeaponScaleVal;
			D.WeaponMode = S.WeaponModeVal;
			D.bPinned = S.bPinned;
		}
	}
#endif

	// --- Weapon volume contact pass (post-pair-constraint) ---
	// Pin contact (line 4212) ran pre-pair but weapon pins have zero BoundsExtent.
	// The pair constraint built weapon volumes as locals. Now we re-build them and
	// accumulate contact votes into the same ContactAccumWeight/ContactAccumWeightedPos
	// that pin contact uses. Mode-independent: fires for ANY pair with valid weapon vol.
	if (Settings.bEnableEffectorPairs)
	{
		// Helper: build a weapon volume transform from an attach bone + socket offset.
		// Same math as CachedSrcWeaponVol (line 5457-5477).
		struct FWpnVolInput
		{
			FVector BoundsOrigin;
			FVector BoundsExtent;
			double  BoundsRadius;
			ERetargetVolumeShapeType ShapeType;
		};

		auto BuildWeaponVol = [](const FTransform& SocketOff,
								 const FTransform& BonePose,
								 const FWpnVolInput& In) -> FCachedVolumeTransform
		{
			const FTransform Tfm = SocketOff * BonePose;
			const FQuat Rot = Tfm.GetRotation();
			// Bone scale affects weapon mesh size — authored bounds are weapon-local,
			// must be scaled to world-space so UVW normalization handles Src/Tgt scale diffs.
			const FVector Scale3D = Tfm.GetScale3D();
			const double BoneScale = (FMath::Abs(Scale3D.X) + FMath::Abs(Scale3D.Y) + FMath::Abs(Scale3D.Z)) / 3.0;
			FCachedVolumeTransform Vol;
			Vol.Center   = Tfm.GetLocation() + Rot.RotateVector(In.BoundsOrigin * BoneScale);
			Vol.AxisX    = Rot.GetAxisX();
			Vol.AxisY    = Rot.GetAxisY();
			Vol.AxisZ    = Rot.GetAxisZ();
			Vol.Extents  = In.BoundsExtent * BoneScale;
			Vol.MaxExtent = FMath::Max(In.BoundsRadius * BoneScale, Vol.Extents.GetAbsMax());
			Vol.ShapeType = In.ShapeType;
			return Vol;
		};

		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled) { continue; }

			// Weapon CW is a source-aware observation: "source hand IS on weapon surface."
			// This is true regardless of pair constraint activation (interposition, etc.).
			// Don't gate on SmoothedPairAlpha — CW must survive pair deactivation so
			// contact reinforcement keeps hands on props even when body is between hands.
			// PairGate CW override (max(RawPairGate, CW)) handles snap authority.

			const auto& C = CachedPairBones[PairIdx];

			// Weapon A volume
			const bool bHasWeaponA = Pair.bEnableWeaponVolume
				&& C.SrcAttachIdx != INDEX_NONE && C.TgtAttachIdx != INDEX_NONE
				&& Pair.WeaponBoundsExtent.GetMin() > UE_KINDA_SMALL_NUMBER;

			// Weapon B volume (DualWield secondary)
			const bool bHasWeaponB = Pair.bEnableWeaponVolumeB
				&& C.SrcAttachIdxB != INDEX_NONE && C.TgtAttachIdxB != INDEX_NONE
				&& Pair.WeaponBoundsExtentB.GetMin() > UE_KINDA_SMALL_NUMBER;

			if (!bHasWeaponA && !bHasWeaponB) { continue; }

			// Weapon bone scale gate (same as pair constraint line 5442)
			if (bHasWeaponA)
			{
				const FVector AttachScale = InSourceGlobalPose[C.SrcAttachIdx].GetScale3D();
				if (AttachScale.GetAbsMin() < 0.01) { continue; }
			}

			// Pair effectors to test
			const int32 EffIndices[2] = { Pair.EffectorA, Pair.EffectorB };

			// Process weapon A
			if (bHasWeaponA)
			{
				const FWpnVolInput InA = { Pair.WeaponBoundsOrigin, Pair.WeaponBoundsExtent,
					Pair.WeaponBoundsRadius, Pair.WeaponVolumeShape };
				const FCachedVolumeTransform SrcVol = BuildWeaponVol(
					C.SrcSocketOffset, InSourceGlobalPose[C.SrcAttachIdx], InA);
				const FCachedVolumeTransform TgtVol = BuildWeaponVol(
					C.TgtSocketOffset, OutTargetGlobalPose[C.TgtAttachIdx], InA);

				// Scale threshold by prop extent — small props (signs, drumsticks) have hands
				// gripping handles/edges that extend ~10cm beyond the tight OBB. Big weapons
				// engulf hands inside the OBB so any threshold works. MaxExtent already
				// includes bone scale from BuildWeaponVol.
				const double Threshold = FMath::Clamp(SrcVol.MaxExtent * 0.85, 8.0, 15.0);

				for (int32 Ei = 0; Ei < 2; ++Ei)
				{
					const int32 EffIdx = EffIndices[Ei];
					if (EffIdx < 0 || EffIdx >= NumEffectors) { continue; }
					if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Tactile) { continue; }

					const int32 SrcBone = EffectorBoneIndices[EffIdx].Key;
					if (SrcBone == INDEX_NONE) { continue; }

					const FVector SrcHandPos = InSourceGlobalPose[SrcBone].GetLocation();
					const FVector SrcOffset = SrcHandPos - SrcVol.Center;

					// Bounding sphere pre-gate
					const double OuterBound = SrcVol.MaxExtent + Threshold;
					if (SrcOffset.SizeSquared() > OuterBound * OuterBound) { continue; }

					FVector SurfDir;
					const double SurfaceDist = NearestSurfaceClearance(SrcVol, SrcHandPos, SurfDir);
					if (SurfaceDist > Threshold) { continue; }

					// Plateau + smoothstep falloff (same as pin contact lines 4288-4293)
					const double FalloffDist = FMath::Max(0.0, SurfaceDist);
					const double ContactZone = Threshold * 0.3;
					const double RampDist = FMath::Max(0.0, FalloffDist - ContactZone);
					const double RampRange = Threshold - ContactZone;
					const double T = FMath::Clamp(1.0 - RampDist / RampRange, 0.0, 1.0);
					const double ContactW = SmoothStep01(T);

					if (ContactW < UE_KINDA_SMALL_NUMBER) { continue; }

					// Defer position accumulation until after intersection push (line ~6990).
					// CW is the useful signal: "source hand IS on weapon surface."
					// Goal->Position will be read post-intersection so ContP resists drift
					// from the intersection-corrected position, not the pre-intersection one.
					WeaponContactWeight[EffIdx] += ContactW;

					if (bDoLog)
					{
						LogV(TEXT("Pair"), PairIdx, TEXT("WpnCont"),
							FVector(SurfaceDist, ContactW, Threshold),
							(double)Pair.WeaponMode, (double)EffIdx, 1.0);
					}
				}
			}

			// Process weapon B (DualWield secondary — separate bounds/origin/scale)
			if (bHasWeaponB)
			{
				// Weapon B scale gate
				const FVector AttachScaleB = InSourceGlobalPose[C.SrcAttachIdxB].GetScale3D();
				if (AttachScaleB.GetAbsMin() < 0.01) { continue; }

				const FWpnVolInput InB = { Pair.WeaponBoundsOriginB, Pair.WeaponBoundsExtentB,
					Pair.WeaponBoundsRadiusB, Pair.WeaponVolumeShapeB };
				const FCachedVolumeTransform SrcVolB = BuildWeaponVol(
					C.SrcSocketOffsetB, InSourceGlobalPose[C.SrcAttachIdxB], InB);
				const FCachedVolumeTransform TgtVolB = BuildWeaponVol(
					C.TgtSocketOffsetB, OutTargetGlobalPose[C.TgtAttachIdxB], InB);

				const double ThresholdB = FMath::Clamp(SrcVolB.MaxExtent * 0.85, 8.0, 15.0);

				for (int32 Ei = 0; Ei < 2; ++Ei)
				{
					const int32 EffIdx = EffIndices[Ei];
					if (EffIdx < 0 || EffIdx >= NumEffectors) { continue; }
					if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Tactile) { continue; }

					const int32 SrcBone = EffectorBoneIndices[EffIdx].Key;
					if (SrcBone == INDEX_NONE) { continue; }

					const FVector SrcHandPos = InSourceGlobalPose[SrcBone].GetLocation();
					const FVector SrcOffset = SrcHandPos - SrcVolB.Center;

					const double OuterBound = SrcVolB.MaxExtent + ThresholdB;
					if (SrcOffset.SizeSquared() > OuterBound * OuterBound) { continue; }

					FVector SurfDir;
					const double SurfaceDist = NearestSurfaceClearance(SrcVolB, SrcHandPos, SurfDir);
					if (SurfaceDist > ThresholdB) { continue; }

					const double FalloffDist = FMath::Max(0.0, SurfaceDist);
					const double ContactZone = ThresholdB * 0.3;
					const double RampDist = FMath::Max(0.0, FalloffDist - ContactZone);
					const double RampRange = ThresholdB - ContactZone;
					const double T = FMath::Clamp(1.0 - RampDist / RampRange, 0.0, 1.0);
					const double ContactW = SmoothStep01(T);

					if (ContactW < UE_KINDA_SMALL_NUMBER) { continue; }

					WeaponContactWeight[EffIdx] += ContactW;

					if (bDoLog)
					{
						LogV(TEXT("Pair"), PairIdx, TEXT("WpnContB"),
							FVector(SurfaceDist, ContactW, ThresholdB),
							(double)Pair.WeaponMode, (double)EffIdx, 1.0);
					}
				}
			}
		}
	}

	// No weapon contact snap — pair constraint is authoritative for hand positioning.
	// Weapon CW + Goal->Position accumulated above. Post-filter reinforcement uses CW
	// to resist One Euro filter drift from the pair-corrected grip position.
	// UVW reconstruction is NOT used for position (TgtVol is FK bone, not IK-solved).

	if (bDoLog) { PerfT3 = FPlatformTime::Seconds(); }

	// --- Intersection check pass: push effector goals out of tracking volumes ---
	// Two-pass: (1) compute independent push per effector, (2) blend paired pushes, (3) apply.
	if (Settings.bEnableIntersectionCheck)
	{
		// Pass 1: compute each effector's independent push delta.
		// Iterates PairStates (grouped by effector from Initialize) to reuse cached SrcDistances
		// instead of recomputing ComputeVolumePairDistance for the source side.
		TArray<FVector, TInlineAllocator<8>> EffectorPushDeltas;
		EffectorPushDeltas.SetNumZeroed(NumEffectors);

		// Glider effectors skip intersection — volume-frame grip is authoritative.
		TBitArray<TInlineAllocator<4>> GliderEffectors;
		GliderEffectors.Init(false, NumEffectors);
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& GlPair = Settings.EffectorPairs[PairIdx];
			if (!GlPair.bEnabled)
			{
				continue;
			}
			if (GlPair.WeaponMode == EWeaponMode::Glider)
			{
				if (Settings.Effectors.IsValidIndex(GlPair.EffectorA)) { GliderEffectors[GlPair.EffectorA] = true; }
				if (Settings.Effectors.IsValidIndex(GlPair.EffectorB)) { GliderEffectors[GlPair.EffectorB] = true; }
			}
		}

		int32 CurEffIdx = INDEX_NONE;
		FVector CurPush = FVector::ZeroVector;
		FCachedVolumeTransform CurCachedEff;  // effector volume at modified goal position
		bool bCurEffValid = false;

		auto FinalizeEffector = [&]()
		{
			if (bCurEffValid && CurEffIdx != INDEX_NONE)
			{
				// Hand-vs-body push stays active even for paired effectors — hands are
				// physically between weapon and body and need body clearance. Only
				// hand-vs-hand (Pass 1.75) is suppressed by PairAlpha. (.bak133.4)
				EffectorPushDeltas[CurEffIdx] = CurPush;
			}
		};

		for (int32 i = 0; i < NumPairs; ++i)
		{
			const FProximityPairState& State = PairStates[i];

			// Skip pairs already rejected by weight pass (saves bounding-sphere check)
			if (PairWeights[i] < UE_KINDA_SMALL_NUMBER && State.EffectorIdx == CurEffIdx)
			{
				continue;
			}

			// Entering a new effector group?
			if (State.EffectorIdx != CurEffIdx)
			{
				FinalizeEffector();
				CurEffIdx = State.EffectorIdx;
				CurPush = FVector::ZeroVector;
				bCurEffValid = false;
				// Skip Glider effectors — grip is authoritative
				if (GliderEffectors[CurEffIdx])
				{
					continue;
				}

				if (AccumWeight[CurEffIdx] < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				if (State.TgtEffectorBoneIdx == INDEX_NONE)
				{
					continue;
				}

				// Copy cached target effector volume, overwrite center with goal position
				CurCachedEff = CachedEffectorVolumes[2 * CurEffIdx + 1];
				if (FIKRigGoal* Goal = EffectorGoals[CurEffIdx])
				{
					CurCachedEff.Center = Goal->Position;
				}
				else
				{
					CurCachedEff.Center = OutTargetGlobalPose[State.TgtEffectorBoneIdx].GetLocation();
				}
				bCurEffValid = true;
			}

			if (!bCurEffValid)
			{
				continue;
			}

			const FCachedVolumeTransform& CachedTgtVol = CachedTrackingVolumes[2 * State.VolumeIdx + 1];

			// Bounding-sphere early-out: if centers are farther apart than sum of max extents, skip
			const double CenterDistSq = FVector::DistSquared(CurCachedEff.Center, CachedTgtVol.Center);
			const double IntersectBound = CurCachedEff.MaxExtent + CachedTgtVol.MaxExtent;
			if (CenterDistSq > IntersectBound * IntersectBound)
			{
				continue;
			}

			// Source distance: reuse cached value from weight pass (same source pose, same volumes)
			// Scale by tracking volume extent ratio for proportional body size awareness.
			const double SrcSignedDist = SrcDistances[i];
			const FCachedVolumeTransform& CachedSrcVol = CachedTrackingVolumes[2 * State.VolumeIdx];
			const double IntersectScaleRatio = (CachedSrcVol.MaxExtent > UE_KINDA_SMALL_NUMBER)
				? (CachedTgtVol.MaxExtent / CachedSrcVol.MaxExtent) : 1.0;
			const double ScaledSrcDist = SrcSignedDist * IntersectScaleRatio;
			const double AllowedThreshold = FMath::Min(ScaledSrcDist, 0.0) + Settings.IntersectionPadding;

			// Intersection push direction (.bak133.7):
			// Gradient detection catches center-inside-body.  Surface-to-surface
			// handles shallow overlap.  Source-aware direction removed — support-point
			// chord along an off-axis source escape inflated depths by 2-3x. (.bak133.7)
			FVector GradientDir;
			const double GradientDist = NearestSurfaceClearance(CachedTgtVol, CurCachedEff.Center, GradientDir);

			FVector PushDir;
			double SignedDist;

			if (GradientDist < 0.0) // Effector center inside body volume — gradient escape
			{
				PushDir = -GradientDir;
				SignedDist = GradientDist;
			}
			else
			{
				// Outside body: surface-to-surface gap (nearest surface direction)
				FVector SurfEff, SurfVol;
				ComputeVolumeSurfacePointsCached(CurCachedEff, CachedTgtVol, SurfEff, SurfVol, PushDir, SignedDist);
			}

			if (SignedDist < AllowedThreshold)
			{
				const double PenetrationDepth = AllowedThreshold - SignedDist;
				CurPush -= PushDir * PenetrationDepth;

				// Update cached effector center for subsequent volume checks
				CurCachedEff.Center += -PushDir * PenetrationDepth;
			}
		}
		FinalizeEffector();

		// Pass 1.5: weapon volume de-intersection — push effectors when weapon clips body volumes
		{
			// Helper: build weapon volume at attach bone, apply padding, and de-intersect against tracking volumes.
			// Returns push delta. Source-aware: preserves intentional source weapon-body overlap.
			auto ComputeWeaponVolPush = [&](
				int32 SrcAttachIdx, int32 TgtAttachIdx,
				const FTransform& SrcSocketOff, const FTransform& TgtSocketOff,
				const FVector& BoundsOrigin, const FVector& BoundsExtent, double BoundsRadius,
				ERetargetVolumeShapeType VolumeShape, double WeapScale, double Padding,
				const TArray<bool, TInlineAllocator<16>>& VolExclusionMask, int32 PairIdxForLog) -> FVector
			{
				if (TgtAttachIdx == INDEX_NONE)
				{
					return FVector::ZeroVector;
				}
				const FTransform TgtAttachTfm = TgtSocketOff * OutTargetGlobalPose[TgtAttachIdx];
				const FQuat AttachRot = TgtAttachTfm.GetRotation();
				const double SafeWS = FMath::Max(WeapScale, 0.0);

				// Padding as threshold offset (not geometry inflation).
				// Ellipsoid support points weight axes by Extents² — inflating geometry
				// barely moves the surface along thin axes. Threshold offset gives uniform
				// clearance regardless of which axis faces the body.
				// Positive = weapon appears bigger (more push), negative = smaller (less push).
				const double PaddingCm = Padding;
				const FVector NaturalExtent = BoundsExtent * SafeWS;

				FCachedVolumeTransform WeaponVol;
				WeaponVol.Center = TgtAttachTfm.GetLocation() + AttachRot.RotateVector(BoundsOrigin * SafeWS);
				WeaponVol.AxisX = AttachRot.GetAxisX();
				WeaponVol.AxisY = AttachRot.GetAxisY();
				WeaponVol.AxisZ = AttachRot.GetAxisZ();
				WeaponVol.Extents = NaturalExtent;
				WeaponVol.MaxExtent = FMath::Max(BoundsRadius * SafeWS, NaturalExtent.GetAbsMax()) + PaddingCm;
				WeaponVol.ShapeType = VolumeShape;

				// Source weapon volume for orientation-correct tolerance.
				// Unpadded: source measures real weapon overlap, not the user-tuned volume.
				FCachedVolumeTransform SrcWeaponVol;
				bool bHasSrcVol = false;
				if (SrcAttachIdx != INDEX_NONE)
				{
					const FTransform SrcAttachTfm = SrcSocketOff * InSourceGlobalPose[SrcAttachIdx];
					const FQuat SrcAttachRot = SrcAttachTfm.GetRotation();
					// Source weapon is UNSCALED: WeaponScale adjusts the target volume
					// for character proportions, but source is the authored animation
					// with the weapon at its real size.
					SrcWeaponVol.Center = SrcAttachTfm.GetLocation()
						+ SrcAttachRot.RotateVector(BoundsOrigin);
					SrcWeaponVol.AxisX = SrcAttachRot.GetAxisX();
					SrcWeaponVol.AxisY = SrcAttachRot.GetAxisY();
					SrcWeaponVol.AxisZ = SrcAttachRot.GetAxisZ();
					SrcWeaponVol.Extents = BoundsExtent;
					SrcWeaponVol.MaxExtent = FMath::Max(BoundsRadius, BoundsExtent.GetAbsMax());
					SrcWeaponVol.ShapeType = VolumeShape;
					bHasSrcVol = true;
				}

				// Weapon long axis for lateral projection (computed once per weapon).
				// When the weapon is alongside the body (e.g. aiming up), the center-to-center
				// direction misses lateral contact. Projecting perpendicular to the long axis
				// catches this case.
				const FVector& TgtLongDir =
					(NaturalExtent.X >= NaturalExtent.Y && NaturalExtent.X >= NaturalExtent.Z) ? WeaponVol.AxisX
					: (NaturalExtent.Y >= NaturalExtent.Z) ? WeaponVol.AxisY : WeaponVol.AxisZ;
				// Source long axis: same local axis index (longest extent) but in source world orientation.
				// Uses BoundsExtent (unscaled) since source weapon is unscaled.
				FVector SrcLongDir = FVector::ForwardVector;
				if (bHasSrcVol)
				{
					SrcLongDir =
						(BoundsExtent.X >= BoundsExtent.Y && BoundsExtent.X >= BoundsExtent.Z) ? SrcWeaponVol.AxisX
						: (BoundsExtent.Y >= BoundsExtent.Z) ? SrcWeaponVol.AxisY : SrcWeaponVol.AxisZ;
				}

				// Weighted-direction push with proportional dead zone (same as PushAttachBoneForClearance).
				constexpr double kWeaponVolDeadZone = 0.1;
				FVector WeightedPushDir = FVector::ZeroVector;
				// Track worst-case penetration for logging.
				double WorstEffDist = 0.0, WorstAllowed = 0.0, WorstSrcDist = 0.0;
				int32 WorstVolIdx = INDEX_NONE;
				const int32 NumVolumes = Settings.TrackingVolumes.Num();
				for (int32 VolIdx = 0; VolIdx < NumVolumes; ++VolIdx)
				{
					if (!Settings.TrackingVolumes[VolIdx].bEnabled)
					{
						continue;
					}
					if (VolExclusionMask.IsValidIndex(VolIdx) && VolExclusionMask[VolIdx])
					{
						continue;
					}
					const FCachedVolumeTransform& CachedTgtVol = CachedTrackingVolumes[2 * VolIdx + 1];

					// Hoist WeapToBody — shared with bounding-sphere early-out and lateral projection.
					const FVector WeapToBody = CachedTgtVol.Center - WeaponVol.Center;

					// Bounding-sphere early-out
					const double WepCenterDistSq = WeapToBody.SizeSquared();
					const double WepBound = WeaponVol.MaxExtent + CachedTgtVol.MaxExtent;

					if (WepCenterDistSq > WepBound * WepBound)
					{
						continue;
					}

					// Weapon push direction (.bak133.7):
					// Source-aware direction removed — support-point chord along off-axis
					// source escape inflated depths 2-3x.  Gradient for deep penetration,
					// lateral projection for shallow, center-to-center fallback.
					const FCachedVolumeTransform& CachedSrcVol = CachedTrackingVolumes[2 * VolIdx];
					FVector PushDir = FVector::ZeroVector;
					double SignedDist = 0.0;
					bool bUsedLateral = false;
					{
						// Gradient detection: is weapon center inside this body volume?
						FVector GradientDir;
						const double GradientDist = NearestSurfaceClearance(CachedTgtVol, WeaponVol.Center, GradientDir);

						if (GradientDist < 0.0) // Weapon center inside body — gradient escape
						{
							PushDir = -GradientDir;
							SignedDist = GradientDist;
							bUsedLateral = true;
						}

						if (!bUsedLateral) // Outside body — lateral projection
						{
							const FVector Lateral = WeapToBody - TgtLongDir * (WeapToBody | TgtLongDir);
							const double LatLenSq = Lateral.SizeSquared();
							if (LatLenSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
							{
								const FVector LatDir = Lateral * FMath::InvSqrt(LatLenSq);
								const FVector LatSurfW = ComputeSupportPointCached(WeaponVol, LatDir);
								const FVector LatSurfB = ComputeSupportPointCached(CachedTgtVol, -LatDir);
								SignedDist = (LatSurfB - LatSurfW) | LatDir;
								PushDir = LatDir;
								bUsedLateral = true;
							}
						}
					}
					if (!bUsedLateral)
					{
						FVector SurfWeapon, SurfBody;
						ComputeVolumeSurfacePointsCached(WeaponVol, CachedTgtVol,
							SurfWeapon, SurfBody, PushDir, SignedDist);
					}

					// Apply padding as threshold offset: acts as if weapon surface is
					// PaddingCm closer to body, uniform across all orientations.
					const double EffectiveDist = SignedDist - PaddingCm;

					// Soft approach zone: extend contribution kApproachCm past the surface
					// so exiting volumes fade out smoothly instead of snapping to zero.
					// When the weapon sweeps between tracking volumes, both the exiting
					// and entering volume contribute in the overlap → WeightedPushDir
					// transitions direction gradually. Non-temporal. (.bak133.4)
					constexpr double kApproachCm = 3.0;
					if (EffectiveDist >= kApproachCm)
					{
						continue;
					}
					// Approach weight: 1.0 when inside body, fades to 0 at kApproachCm
					const double ApproachWeight = (EffectiveDist <= 0.0) ? 1.0
						: 1.0 - SmoothStep01(EffectiveDist / kApproachCm);

					// Source-aware tolerance — use matching direction for apples-to-apples.
					double AllowedThreshold = Settings.IntersectionPadding;
					double SrcDist = 0.0;
					if (bHasSrcVol)
					{
						// CachedSrcVol already hoisted above (.bak131.3)
						if (bUsedLateral)
						{
							const FVector SrcW2B = CachedSrcVol.Center - SrcWeaponVol.Center;
							const FVector SrcLat = SrcW2B - SrcLongDir * (SrcW2B | SrcLongDir);
							const double SrcLatLenSq = SrcLat.SizeSquared();
							if (SrcLatLenSq > UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER)
							{
								const FVector SrcLatDir = SrcLat * FMath::InvSqrt(SrcLatLenSq);
								const FVector S1 = ComputeSupportPointCached(SrcWeaponVol, SrcLatDir);
								const FVector S2 = ComputeSupportPointCached(CachedSrcVol, -SrcLatDir);
								SrcDist = (S2 - S1) | SrcLatDir;
							}
							else
							{
								SrcDist = ComputeVolumePairDistanceCached(SrcWeaponVol, CachedSrcVol);
							}
						}
						else
						{
							SrcDist = ComputeVolumePairDistanceCached(SrcWeaponVol, CachedSrcVol);
						}
						// Weapon is a fixed-size world object — doesn't scale with character
						// proportions. Use raw source weapon-body distance as tolerance,
						// NOT body-proportion-scaled. Body ratio is correct for effector-to-body
						// (both scale together) but wrong here: bigger belly doesn't mean
						// the same gun should clip more.
						// Padding eats into source tolerance: of the source's natural overlap,
						// PaddingCm is declared unacceptable on target. Source observation
						// stays at scale=1 (unpadded); padding only tightens the target threshold.
						AllowedThreshold = FMath::Min(SrcDist + PaddingCm, 0.0) + Settings.IntersectionPadding;
					}

					{
						// Three zones of contribution, all purely spatial (.bak133.4):
						//
						// 1. Past AllowedThreshold (EffDist < AllowedT): real penetration push,
						//    ramped by OnsetT over first kOnsetCm to prevent magnitude jump.
						//
						// 2. Approach zone (EffDist in [0, kApproachCm]): weapon is outside body
						//    but nearby. Small proximity push keeps this volume's direction alive
						//    in WeightedPushDir during volume transitions. Without this, exiting
						//    volumes snap to zero at EffDist=0 and the accumulated direction flips.
						//
						// 3. Within source tolerance (EffDist in [AllowedT, 0]): no push — source
						//    says this overlap is acceptable.
						constexpr double kOnsetCm = 2.0;
						double ScaledPush = 0.0;
						bool bRealPenetration = false;
						if (EffectiveDist < AllowedThreshold)
						{
							const double PenetrationDepth = AllowedThreshold - EffectiveDist;
							const double OnsetT = SmoothStep01(FMath::Min(PenetrationDepth / kOnsetCm, 1.0));
							ScaledPush = PenetrationDepth * OnsetT;
							bRealPenetration = true;
						}
						else if (EffectiveDist > 0.0 && EffectiveDist < kApproachCm)
						{
							// Approach zone: proximity push for direction blending.
							// Max ~0.9cm (kApproachCm * 0.3), fades to 0 at boundary.
							ScaledPush = (kApproachCm - EffectiveDist) * ApproachWeight * 0.3;
						}
						const double AbsThreshold = FMath::Max(FMath::Abs(AllowedThreshold), 0.1);
						if (ScaledPush > AbsThreshold * kWeaponVolDeadZone)
						{
							WeightedPushDir -= PushDir * ScaledPush;
							// Only update center for real penetration, not approach zone ghost push.
							// Approach zone is for direction blending only — shifting the center
							// would compound across volumes.
							if (bRealPenetration)
							{
								WeaponVol.Center -= PushDir * ScaledPush;
							}
						}
						// Track worst penetration for logging.
						if (EffectiveDist - AllowedThreshold < WorstEffDist - WorstAllowed)
						{
							WorstEffDist = EffectiveDist;
							WorstAllowed = AllowedThreshold;
							WorstSrcDist = SrcDist;
							WorstVolIdx = VolIdx;
						}
					}
				}
				FVector Push = FVector::ZeroVector;
				if (!WeightedPushDir.IsNearlyZero())
				{
					Push = WeightedPushDir;
				}
				// WpnVol: worst-case volume decision data (pre-EMA raw push).
				// S1 = EffectiveDist (padded target dist), S2 = AllowedThreshold (source tolerance - padding),
				// S3 = raw SrcDist (source weapon-body overlap at scale=1). VolIdx in X.
				if (bDoLog && WorstVolIdx != INDEX_NONE)
				{
					LogV(TEXT("Pair"), PairIdxForLog, TEXT("WpnVol"),
						FVector(static_cast<double>(WorstVolIdx), Push.Size(), PaddingCm),
						WorstEffDist, WorstAllowed, WorstSrcDist);
				}
				return Push;
			};

			for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
			{
				const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
				if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::None || Pair.WeaponMode == EWeaponMode::Glider)
				{
					continue;
				}
				if (PairAlphas[PairIdx] < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				if (!Settings.Effectors.IsValidIndex(Pair.EffectorA) || !Settings.Effectors.IsValidIndex(Pair.EffectorB))
				{
					continue;
				}
				const auto& C = CachedPairBones[PairIdx];

				// Primary weapon volume (A)
				FVector WeaponPushA = FVector::ZeroVector;
				if (Pair.bEnableWeaponVolume)
				{
					WeaponPushA = ComputeWeaponVolPush(
						C.SrcAttachIdx, C.TgtAttachIdx,
						C.SrcSocketOffset, C.TgtSocketOffset,
						Pair.WeaponBoundsOrigin, Pair.WeaponBoundsExtent, Pair.WeaponBoundsRadius,
						Pair.WeaponVolumeShape, Pair.WeaponScale, Pair.WeaponVolumePadding,
						C.ExcludedVolumeMask, PairIdx);
				}

				// Secondary weapon volume (B, DualWield only)
				FVector WeaponPushB = FVector::ZeroVector;
				if (Pair.WeaponMode == EWeaponMode::DualWield && Pair.bEnableWeaponVolumeB)
				{
					WeaponPushB = ComputeWeaponVolPush(
						C.SrcAttachIdxB, C.TgtAttachIdxB,
						C.SrcSocketOffsetB, C.TgtSocketOffsetB,
						Pair.WeaponBoundsOriginB, Pair.WeaponBoundsExtentB, Pair.WeaponBoundsRadiusB,
						Pair.WeaponVolumeShapeB, Pair.WeaponScaleB, Pair.WeaponVolumePaddingB,
						C.ExcludedVolumeMask, PairIdx);
				}

				// EMA on weapon push: same direction-aware pattern as pin anti-pen.
				// Weapon volume orientation changes frame-to-frame as props rotate,
				// causing push magnitude/direction oscillation.
				{
					auto ApplyWeaponEMA = [&DtAlpha](FVector& Raw, FVector& Cached)
					{
						if (Cached.IsNearlyZero())
						{
							// Cold start: accept raw as-is
							Cached = Raw;
							return;
						}
						// Decay toward raw (which may be zero if no intersection this frame)
						const double Alpha = DtAlpha(((Raw | Cached) >= 0.0) ? 0.16 : 0.08);
						Raw = FMath::Lerp(Cached, Raw, Alpha);
						Cached = Raw;
					};
					ApplyWeaponEMA(WeaponPushA, CachedWeaponPush[PairIdx * 2]);
					ApplyWeaponEMA(WeaponPushB, CachedWeaponPush[PairIdx * 2 + 1]);
				}

				// WpnPsh: post-EMA weapon volume push. XYZ = push vector (cm),
				// S1 = push magnitude, S2 = padding (cm), S3 = weapon scale.
				if (bDoLog && (!WeaponPushA.IsNearlyZero() || !WeaponPushB.IsNearlyZero()))
				{
					LogV(TEXT("Pair"), PairIdx, TEXT("WpnPsh"), WeaponPushA,
						WeaponPushA.Size(), Pair.WeaponVolumePadding, Pair.WeaponScale);
					if (Pair.WeaponMode == EWeaponMode::DualWield && !WeaponPushB.IsNearlyZero())
					{
						LogV(TEXT("Pair"), PairIdx, TEXT("WpnPsB"), WeaponPushB,
							WeaponPushB.Size(), Pair.WeaponVolumePaddingB, Pair.WeaponScaleB);
					}
				}

				// Apply push to effectors based on weapon mode
				switch (Pair.WeaponMode)
				{
				case EWeaponMode::Glider:
				case EWeaponMode::TwoHanded:
					// Both effectors pushed together by primary weapon
					if (!WeaponPushA.IsNearlyZero())
					{
						if (EffectorPushDeltas.IsValidIndex(Pair.EffectorA))
							EffectorPushDeltas[Pair.EffectorA] += WeaponPushA;
						if (EffectorPushDeltas.IsValidIndex(Pair.EffectorB))
							EffectorPushDeltas[Pair.EffectorB] += WeaponPushA;
					}
					break;
				case EWeaponMode::DualWield:
					// A weapon pushes A effector, B weapon pushes B effector
					if (!WeaponPushA.IsNearlyZero() && EffectorPushDeltas.IsValidIndex(Pair.EffectorA))
						EffectorPushDeltas[Pair.EffectorA] += WeaponPushA;
					if (!WeaponPushB.IsNearlyZero() && EffectorPushDeltas.IsValidIndex(Pair.EffectorB))
						EffectorPushDeltas[Pair.EffectorB] += WeaponPushB;
					break;
				default:
					break;
				}

#if WITH_EDITOR
				// Cache weapon volume debug data (primary)
				{
					FScopeLock Lock(&DebugDataMutex);
					if (DebugDrawInfo.PairConstraints.IsValidIndex(PairIdx))
					{
						auto& D = DebugDrawInfo.PairConstraints[PairIdx];
						if (Pair.bEnableWeaponVolume && C.TgtAttachIdx != INDEX_NONE)
						{
							const FTransform TgtSocketTfm = C.TgtSocketOffset * OutTargetGlobalPose[C.TgtAttachIdx];
							const FQuat SocketRot = TgtSocketTfm.GetRotation();
							const double SafeWS = FMath::Max(Pair.WeaponScale, 0.0);
							const double PaddingCm = FMath::Max(Pair.WeaponVolumePadding, 0.0);
							FVector PaddedExtent = Pair.WeaponBoundsExtent * SafeWS + FVector(PaddingCm);
							D.WeaponVolCenter = TgtSocketTfm.GetLocation() + SocketRot.RotateVector(Pair.WeaponBoundsOrigin * SafeWS);
							D.WeaponVolExtents = PaddedExtent;
							D.WeaponVolAxisX = SocketRot.GetAxisX();
							D.WeaponVolAxisY = SocketRot.GetAxisY();
							D.WeaponVolAxisZ = SocketRot.GetAxisZ();
							D.WeaponVolShape = Pair.WeaponVolumeShape;
						}
						D.WeaponPushDelta = WeaponPushA;
						D.bWeaponVolumeActive = !WeaponPushA.IsNearlyZero() || !WeaponPushB.IsNearlyZero();
					}
				}
#endif
			}
		}

		// Pass 1.75: effector-to-effector de-intersection — push paired effector volumes apart
		// when they penetrate more on target than on source (source-aware tolerance).
		if (Settings.bEnableEffectorIntersection)
		{
			for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
			{
				const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
				if (!Pair.bEnabled || !Pair.bEnablePairIntersection || Pair.WeaponMode == EWeaponMode::Glider)
				{
					continue;
				}

				const double Alpha = PairAlphas[PairIdx];
				if (Alpha < UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				const int32 A = Pair.EffectorA;
				const int32 B = Pair.EffectorB;
				if (!Settings.Effectors.IsValidIndex(A) || !Settings.Effectors.IsValidIndex(B))
				{
					continue;
				}

				// Build target effector volumes at current goal positions
				FCachedVolumeTransform TgtEffA = CachedEffectorVolumes[2 * A + 1];
				FCachedVolumeTransform TgtEffB = CachedEffectorVolumes[2 * B + 1];
				if (FIKRigGoal* GoalA = EffectorGoals[A])
				{
					TgtEffA.Center = GoalA->Position + EffectorPushDeltas[A];
				}
				if (FIKRigGoal* GoalB = EffectorGoals[B])
				{
					TgtEffB.Center = GoalB->Position + EffectorPushDeltas[B];
				}

				// Bounding-sphere early-out
				const double CenterDistSq = FVector::DistSquared(TgtEffA.Center, TgtEffB.Center);
				const double BoundSum = TgtEffA.MaxExtent + TgtEffB.MaxExtent;
				if (CenterDistSq > BoundSum * BoundSum)
				{
					continue;
				}

				// Target signed distance between effector volumes
				FVector SurfA, SurfB, PushDir;
				double TgtSignedDist;
				ComputeVolumeSurfacePointsCached(TgtEffA, TgtEffB, SurfA, SurfB, PushDir, TgtSignedDist);

				// Source signed distance between source effector volumes
				const FCachedVolumeTransform& SrcEffA = CachedEffectorVolumes[2 * A];
				const FCachedVolumeTransform& SrcEffB = CachedEffectorVolumes[2 * B];
				FVector SrcSurfA, SrcSurfB, SrcPushDir;
				double SrcSignedDist;
				ComputeVolumeSurfacePointsCached(SrcEffA, SrcEffB, SrcSurfA, SrcSurfB, SrcPushDir, SrcSignedDist);

				// Scale source distance by effector volume extent ratio — surface-to-surface
				// signed distance is volume-size-dependent, so source and target measurements
				// aren't comparable without normalizing for volume scale. At identical bone
				// positions, bigger target volumes produce more negative signed distance.
				// This is body-vs-body, so proportional scaling is correct (P3). Matches
				// Pass 1 IntersectScaleRatio pattern (line ~6996). (.bak133.3)
				const double SrcExtentAvg = (SrcEffA.MaxExtent + SrcEffB.MaxExtent) * 0.5;
				const double TgtExtentAvg = (TgtEffA.MaxExtent + TgtEffB.MaxExtent) * 0.5;
				const double EffScaleRatio = (SrcExtentAvg > UE_KINDA_SMALL_NUMBER)
					? (TgtExtentAvg / SrcExtentAvg) : 1.0;
				const double ScaledSrcDist = SrcSignedDist * EffScaleRatio;

				// Source-aware tolerance: allow target to overlap proportionally as much as source
				const double AllowedThreshold = FMath::Min(ScaledSrcDist, 0.0) + Settings.IntersectionPadding;

				if (TgtSignedDist < AllowedThreshold)
				{
					// Scale by (1 - PairAlpha): when pair constraint is active, it governs
					// hand-to-hand positioning via source-aware D&D — de-intersection must
					// yield to avoid fighting it. Without this, stacked-hand poses (pistol)
					// get pushed apart. Principle 16: independent authorities. (.bak133.4)
					const double PenetrationDepth = (AllowedThreshold - TgtSignedDist) * (1.0 - Alpha);
					if (PenetrationDepth < UE_KINDA_SMALL_NUMBER) continue;
					const FVector TotalPush = PushDir * PenetrationDepth;

					// Anchor-weighted split via AnchorBias:
					// 0.0 = A anchors (B moves fully), 0.5 = symmetric, 1.0 = B anchors (A moves fully)
					const double SplitA = Pair.AnchorBias;
					const double SplitB = 1.0 - Pair.AnchorBias;

					// PushDir points from A toward B — A moves in -PushDir, B moves in +PushDir
					EffectorPushDeltas[A] -= TotalPush * SplitA;
					EffectorPushDeltas[B] += TotalPush * SplitB;
				}
			}
		}

		// Pass 2: blend paired effectors' pushes based on PairAlpha
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::Glider)
			{
				continue;
			}
			const double Alpha = PairAlphas[PairIdx];
			if (Alpha < UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const int32 A = Pair.EffectorA;
			const int32 B = Pair.EffectorB;
			if (!EffectorPushDeltas.IsValidIndex(A) || !EffectorPushDeltas.IsValidIndex(B))
			{
				continue;
			}

			const FVector PushA = EffectorPushDeltas[A];
			const FVector PushB = EffectorPushDeltas[B];
			if (PushA.IsNearlyZero() && PushB.IsNearlyZero())
			{
				continue;
			}

			// Shared push: weighted average by penetration magnitude
			const double MagA = PushA.Size();
			const double MagB = PushB.Size();
			FVector SharedPush;
			if (MagA + MagB > UE_KINDA_SMALL_NUMBER)
			{
				SharedPush = (PushA * MagA + PushB * MagB) / (MagA + MagB);
			}
			else
			{
				SharedPush = (PushA + PushB) * 0.5;
			}

			// Blend: PairAlpha=0 → independent push, PairAlpha=1 → shared push
			EffectorPushDeltas[A] = FMath::Lerp(PushA, SharedPush, Alpha);
			EffectorPushDeltas[B] = FMath::Lerp(PushB, SharedPush, Alpha);
		}

		// EMA + apply: single pass over effectors.
		// EMA damps oscillation, SmoothStep warmup prevents emote-entry pops.
		// (.bak132.1: removed deadband + PushRho double warmup — hold frames prevent ratcheting)
		for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
		{
			// --- EMA: direction hysteresis + temporal smoothing (.bak131.4: hold frames) ---
			// When detection flip-flops (weapon orientation changes, gradient center
			// check misses), hold the cached push for up to 3 frames before decaying.
			// Prevents ratcheting to zero during consistent penetration.
			FVector& Raw = EffectorPushDeltas[EffIdx];
			if (Raw.IsNearlyZero())
			{
				if (!CachedIntersectionPush[EffIdx].IsNearlyZero())
				{
					if (IntersectionHoldFrames[EffIdx] < 3)
					{
						// Hold: use cached push as-is, no decay
						Raw = CachedIntersectionPush[EffIdx];
						IntersectionHoldFrames[EffIdx]++;
					}
					else
					{
						// Hold expired: decay normally
						CachedIntersectionPush[EffIdx] *= CorrectionDecay;
						Raw = CachedIntersectionPush[EffIdx];
					}
				}
				else
				{
					continue; // zero push, nothing to do
				}
			}
			else
			{
				IntersectionHoldFrames[EffIdx] = 0; // reset hold on detection
				FVector& Cached = CachedIntersectionPush[EffIdx];
				if (Cached.IsNearlyZero())
				{
					Cached = Raw;
				}
				else
				{
					const double DotDir = (Raw | Cached);
					const bool bSameDir = DotDir >= 0.0;
					const bool bStronger = Raw.SizeSquared() > Cached.SizeSquared() * 1.1;
					const double Alpha = DtAlpha((bSameDir || bStronger) ? 0.7 : 0.35); // (.bak132.1: bumped from 0.6/0.25, .bak133.1: dt-scaled)
					Raw = FMath::Lerp(Cached, Raw, Alpha);
					Cached = Raw;
				}
			}

			// --- Warmup ramp: suppress intersection push during first frames after emote MRES ---
			// Hands start inside body volumes on emote transition, producing 3+ unit push spikes.
			// SmoothStep ramp-in over warmup period prevents pop.
			if (FilterWarmupFrames > 0)
			{
				const double WarmupRamp = 1.0 - (FilterWarmupFrames / 5.0);
				Raw *= FMath::SmoothStep(0.0, 1.0, WarmupRamp);
			}

			// QPen: log post-EMA push magnitude
			if (bDoLog)
			{
				const double PushMag = Raw.Size();
				if (PushMag > 0.1)
				{
					LogV(TEXT("Eff"), EffIdx, TEXT("QPen"), Raw, PushMag, 0.0, 0.0);
				}
			}

			// --- Apply: warmup ramp + goal update ---
			// Grounded: strip floor-normal component from intersection push.
			// Floor correction owns the vertical — intersection push fighting it
			// creates Z-axis jitter (especially chimney hips near feet). (.bak132.1)
			if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded)
			{
				Raw -= CachedPlaneNormal * FVector::DotProduct(CachedPlaneNormal, Raw);
			}
			if (Raw.IsNearlyZero() || Settings.bDryRun) { continue; }
			const int32 TgtEffBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtEffBoneIdx == INDEX_NONE) { continue; }

			const FVector ScaledPush = Raw;
			if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
			{
				Goal->Position += ScaledPush;
			}
			else
			{
				FTransform NewTfm = OutTargetGlobalPose[TgtEffBoneIdx];
				NewTfm.SetLocation(NewTfm.GetLocation() + ScaledPush);
				InProcessor.GetTargetSkeleton().SetGlobalTransformAndUpdateChildren(
					TgtEffBoneIdx, NewTfm, OutTargetGlobalPose);
			}
		}

		// Synchronize EMA caches for paired effectors so clustered hands don't diverge.
		// Uses the same PairAlpha that controls raw push blending — when clustered (Alpha~1),
		// caches converge; when independent (reload, Alpha~0), caches drift freely. (.bak132.1)
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::Glider) { continue; }
			const double Alpha = PairAlphas[PairIdx];
			if (Alpha < UE_KINDA_SMALL_NUMBER) { continue; }

			const int32 A = Pair.EffectorA;
			const int32 B = Pair.EffectorB;
			if (!CachedIntersectionPush.IsValidIndex(A) || !CachedIntersectionPush.IsValidIndex(B)) { continue; }

			FVector& CacheA = CachedIntersectionPush[A];
			FVector& CacheB = CachedIntersectionPush[B];
			const double MagA = CacheA.Size();
			const double MagB = CacheB.Size();
			FVector SharedCache;
			if (MagA + MagB > UE_KINDA_SMALL_NUMBER)
			{
				SharedCache = (CacheA * MagA + CacheB * MagB) / (MagA + MagB);
			}
			else
			{
				SharedCache = (CacheA + CacheB) * 0.5;
			}
			CacheA = FMath::Lerp(CacheA, SharedCache, Alpha);
			CacheB = FMath::Lerp(CacheB, SharedCache, Alpha);
		}
	}

	// Weapon volume debug geometry is staged in RunAfterParent() where the pose is final (post-IK).
	// bWeaponVolumeActive and WeaponPushDelta are set by the intersection pass above if it ran.

	if (bDoLog) { PerfT4 = FPlatformTime::Seconds(); }

	// --- Grip sensors: per-effector hand-to-weapon observation (log-only) ---
	// Pure sensors — no consumers in gameplay (GripSw disabled). Gated by bDoLog
	// to avoid per-frame cost when not recording diagnostics.
	if (bDoLog)
	{
		for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
		{
			const double CW = WeaponContactWeight[EffIdx];
			GripAccum[EffIdx] = FMath::Max(CW, GripAccum[EffIdx] * 0.97);
			const double GripVelocity = CW - PrevGripCW[EffIdx];
			PrevGripCW[EffIdx] = CW;

			LogV(TEXT("Eff"), EffIdx, TEXT("Grip"),
				FVector(GripAccum[EffIdx], GripVelocity, CW), 0.0, 0.0, 0.0);
		}
		if (Settings.bEnableEffectorPairs)
		{
			for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
			{
				const auto& Pair = Settings.EffectorPairs[PairIdx];
				if (!Pair.bEnabled) continue;
				const double GA = (Pair.EffectorA >= 0 && Pair.EffectorA < NumEffectors)
					? GripAccum[Pair.EffectorA] : 0.0;
				const double GB = (Pair.EffectorB >= 0 && Pair.EffectorB < NumEffectors)
					? GripAccum[Pair.EffectorB] : 0.0;
				const double Dominance = (GA - GB) / (GA + GB + UE_KINDA_SMALL_NUMBER);
				LogV(TEXT("Pair"), PairIdx, TEXT("GripDom"),
					FVector(Dominance, GA, GB), 0.0, 0.0, 0.0);
			}
		}
	}

	// --- Deferred weapon contact accumulation (post-intersection) ---
	// CW was computed pre-intersection (source hand near weapon surface).
	// Position is read HERE so post-filter reinforcement resists drift from the
	// intersection-corrected position, not the pre-intersection pair output.
	for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
	{
		const double WCW = WeaponContactWeight[EffIdx];
		if (WCW < UE_KINDA_SMALL_NUMBER) { continue; }
		if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
		{
			ContactAccumWeightedPos[EffIdx] += WCW * Goal->Position;
			ContactAccumWeight[EffIdx] += WCW;
		}
	}

	// --- Per-effector post-pass: One Euro filtering + resolved volume debug data ---
	// Always updates resolved volumes (even when no correction active) so they track the bone.
	for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
	{
		const bool bCorrected = AccumWeight[EffIdx] > UE_KINDA_SMALL_NUMBER;
		const int32 FilterBoneIdx = EffectorBoneIndices[EffIdx].Value;

		// Always-on One Euro filter: feed corrected pos when active, FK bone pos when inactive.
		// Keeps the filter's velocity estimate fresh across activation boundaries so there is no
		// stale-velocity spike when correction resumes, and no hard snap when it deactivates.
		if (Settings.bEnableFiltering && !Settings.bDryRun
			&& EffectorFilters.IsValidIndex(EffIdx)
			&& FilterBoneIdx != INDEX_NONE)
		{
			const FVector FKBonePos = OutTargetGlobalPose[FilterBoneIdx].GetLocation();

			// Filter target: corrected goal when active, FK bone pos when inactive.
			// Structural effectors (pelvis) always use Goal->Position because floor/belly/reach
			// corrections modify Goal directly without incrementing AccumWeight. Without this,
			// bCorrected toggles frame-to-frame when pin D&D weight fluctuates near zero,
			// causing the filter to alternate between corrected and FK positions → oscillation.
			const bool bStructural = (Settings.Effectors[EffIdx].Category == EEffectorCategory::Structural);
			FVector RawPos = FKBonePos;
			if (bCorrected || bStructural)
			{
				if (const FIKRigGoal* Goal = EffectorGoals[EffIdx])
				{
					RawPos = Goal->Position;
				}
			}

			// On FloorWeight toggle for Grounded, reset filter to raw position.
			// Prevents 2-5cm position jump: filter and raw diverge during motion,
			// binary FloorWeight Lerp jumps between 100% raw and 100% filtered. (.bak132.1)
			if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded)
			{
				const bool bFloorActive = CachedFloorWeight[EffIdx] > UE_KINDA_SMALL_NUMBER;
				const bool bWasFloorActive = WasFloorWeightActive[EffIdx];
				if (bFloorActive != bWasFloorActive)
				{
					EffectorFilters[EffIdx].Reset(RawPos);
				}
			}

			// Always update filter (keeps velocity estimate current even across inactive frames)
			FVector FilteredPos = EffectorFilters[EffIdx].Update(RawPos, InDeltaTime, Settings.FilterSettings);

			// Cold-start blend for non-Grounded (hands, pelvis).
			// Same principle as pin filters — blend from raw toward filtered
			// as filter builds velocity history. Grounded (feet) excluded
			// because their floor-proximity bypass already handles cold start.
			if (FilterWarmupFrames > 0
				&& Settings.Effectors[EffIdx].Category != EEffectorCategory::Grounded)
			{
				const float BlendT = 1.0f - (float)FilterWarmupFrames / 5.0f;
				FilteredPos = FMath::Lerp(RawPos, FilteredPos, BlendT);
			}

			if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("PreF"), RawPos); LogV(TEXT("Eff"), EffIdx, TEXT("Filt"), FilteredPos); }

			// Floor-proximity filter blend: near floor uses filtered (stable planting),
			// airborne uses raw (instant response, zero lag).
			FVector FinalFilteredPos = FilteredPos;
			// Airborne bypass only for Grounded (feet) — they need instant response
			// when airborne. Tactile/Structural always use filtered to absorb
			// contact correction jitter on upper-body props.
			if (Settings.bEnableFloor
				&& Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded)
			{
				const double FloorProximity = CachedFloorWeight[EffIdx];

				FinalFilteredPos = FMath::Lerp(RawPos, FilteredPos, FloorProximity);
			}

			// Write goal when filter output diverges from FK bone pos.
			// When uncorrected and converged, skip writing to avoid holding IK goal active.
			// Structural always writes: floor/belly/reach corrections bypass AccumWeight,
			// so bCorrected can be false even when Goal has real corrections to smooth.
			constexpr double kConvergenceThresholdSq = 0.1 * 0.1; // 0.1 cm
			if (bCorrected || bStructural || FVector::DistSquared(FinalFilteredPos, FKBonePos) > kConvergenceThresholdSq)
			{
				if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
				{
					Goal->Position = FinalFilteredPos;
					Goal->PositionAlpha = 1.0f;
				}
			}
		}

#if WITH_EDITOR
		{
			FScopeLock Lock(&DebugDataMutex);

			const int32 TgtIdx = EffectorBoneIndices[EffIdx].Value;

			// Determine final position: post-filter if corrected, current bone pos if not
			FVector FinalPos = FVector::ZeroVector;
			if (bCorrected)
			{
				if (FIKRigGoal* Goal = EffectorGoals[EffIdx])
				{
					FinalPos = Goal->Position;
				}
				else if (TgtIdx != INDEX_NONE)
				{
					FinalPos = OutTargetGlobalPose[TgtIdx].GetLocation();
				}
			}
			else
			{
				if (TgtIdx != INDEX_NONE)
				{
					FinalPos = OutTargetGlobalPose[TgtIdx].GetLocation();
				}
			}

			// Resolved effector volume — always tracks bone (corrected or not)
			if (DebugDrawInfo.EffectorResolvedVolumes.IsValidIndex(EffIdx)
				&& DebugDrawInfo.EffectorTargetVolumes.IsValidIndex(EffIdx))
			{
				FProximityDebugVolume& Resolved = DebugDrawInfo.EffectorResolvedVolumes[EffIdx];
				Resolved = DebugDrawInfo.EffectorTargetVolumes[EffIdx];
				Resolved.Center = FinalPos;
			}

			// Update CorrectedGoalPos for all debug pairs of this effector
			if (bCorrected)
			{
				for (FProximityDebugPairInfo& D : DebugDrawInfo.Pairs)
				{
					if (D.bActive && D.EffectorIdx == EffIdx)
					{
						D.CorrectedGoalPos = FinalPos;
					}
				}
			}

			// Update PairConstraint target positions to reflect post-push/post-filter final positions
			for (int32 PairIdx = 0; PairIdx < DebugDrawInfo.PairConstraints.Num(); ++PairIdx)
			{
				if (!Settings.EffectorPairs.IsValidIndex(PairIdx)) continue;
				auto& PC = DebugDrawInfo.PairConstraints[PairIdx];
				if (!PC.bActive) continue;
				const auto& Pair = Settings.EffectorPairs[PairIdx];
				if (Pair.EffectorA == EffIdx) PC.TargetPosA = FinalPos;
				if (Pair.EffectorB == EffIdx) PC.TargetPosB = FinalPos;
			}
		}
#endif
	}

	// Decrement warmup counter after both pin + effector filter passes complete.
	// Not reset on playback reset — second play benefits from warm filters immediately.
	if (FilterWarmupFrames > 0)
	{
		--FilterWarmupFrames;
	}

	// --- Contact priority post-correction (post-filter) ---
	// Same pattern as floor priority: reinforces contact after the One Euro filter.
	// Contact is a physical constraint (hand on prop surface), not a weighted
	// preference — filter lag should not pull hands off props.
	if ((Settings.bEnableAttachPins || Settings.bEnableEffectorPairs) && !Settings.bDryRun)
	{
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			if (Settings.Effectors[EffIdx].Category != EEffectorCategory::Tactile) continue;

			const double CW = ContactAccumWeight[EffIdx];
			if (CW < UE_KINDA_SMALL_NUMBER) continue;

			FIKRigGoal* Goal = EffectorGoals[EffIdx];
			if (!Goal) continue;

			// PairGate: suppress contact when weapon pair is inactive.
			// Strong CW overrides pair deactivation (same override as pre-filter).
			const double ClampedCW = FMath::Min(CW, 1.0);
			const double RawPairGate = (EffPairAlpha[EffIdx] < 0.0) ? 1.0 : EffPairAlpha[EffIdx];
			const double PairGate = FMath::Max(RawPairGate, ClampedCW);
			const double ContactAlpha = ClampedCW * Settings.Alpha * PairGate;
			if (ContactAlpha < UE_KINDA_SMALL_NUMBER) continue;

			const FVector ContactIdeal = ContactAccumWeightedPos[EffIdx] / CW;
			Goal->Position = FMath::Lerp(Goal->Position, ContactIdeal, ContactAlpha);

			if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("ContP"), Goal->Position, CW, ContactAlpha); }
		}
	}

	// --- Pre-cache goal volume rotation for floor-state effectors ---
	// Floor priority + hard clamp both build identical GoalVol from bone rotation.
	// Cache axes/extents/shape once; only Center changes (depends on Goal->Position).
	TArray<FCachedVolumeTransform, TInlineAllocator<8>> CachedGoalVols;
	CachedGoalVols.SetNumZeroed(NumEffectors);
	TArray<FVector, TInlineAllocator<8>> GoalVolCenterOffset;
	GoalVolCenterOffset.SetNumZeroed(NumEffectors);
	if (Settings.bEnableFloor)
	{
		for (const FEffectorFloorState& FloorState : EffectorFloorStates)
		{
			const int32 EffIdx = FloorState.EffectorIdx;
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE) continue;

			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			const FQuat BoneRot = OutTargetGlobalPose[TgtBoneIdx].GetRotation();
			const FQuat VolumeRot = BoneRot * FQuat(Eff.TargetVolume.LocalRotationOffset);

			FCachedVolumeTransform& Vol = CachedGoalVols[EffIdx];
			Vol.AxisX = VolumeRot.GetAxisX();
			Vol.AxisY = VolumeRot.GetAxisY();
			Vol.AxisZ = VolumeRot.GetAxisZ();
			Vol.Extents = Eff.TargetVolume.HalfExtents + FVector(Eff.TargetVolume.Padding);
			Vol.MaxExtent = Vol.Extents.GetMax();
			Vol.ShapeType = Eff.ShapeType;

			GoalVolCenterOffset[EffIdx] = BoneRot.RotateVector(Eff.TargetVolume.LocalCenterOffset);
		}
	}

	// Pre-cache per-effector floor support offset. ComputeSupportPointCached returns
	// Center + axis-dependent offset; the offset is constant when Goal->Position changes
	// (axes/extents don't depend on center). Cache once, reuse in floor priority + hard clamp.
	TArray<FVector, TInlineAllocator<8>> FloorSupportOffset;
	FloorSupportOffset.SetNumUninitialized(NumEffectors);
	for (int32 i = 0; i < NumEffectors; ++i)
	{
		FCachedVolumeTransform TempVol = CachedGoalVols[i];
		TempVol.Center = FVector::ZeroVector;
		FloorSupportOffset[i] = ComputeSupportPointCached(TempVol, FloorSupportDir[i]);
	}

	// --- Floor priority post-correction (post-filter, pre-planting) ---
	// Reinforces floor contact after the One Euro filter, ensuring the filter's
	// temporal smoothing doesn't leave feet hovering above the floor plane.
	// Same principle as contact post-correction: floor is a constraint, not a
	// weighted preference — it must not be diluted by volume D&D votes.
	if (Settings.bEnableFloor && !Settings.bDryRun)
	{
		for (const FEffectorFloorState& FloorState : EffectorFloorStates)
		{
			const int32 EffIdx = FloorState.EffectorIdx;
			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			if (!Eff.bEnabled) continue;

			// Structural effectors route floor through IK goal differently (handled in accumulation pass)
			if (Eff.Category == EEffectorCategory::Structural) continue;

			// Grounded: bak123 FK-baseline Z already provides correct proportional height
			// at DnD level. Floor priority would double-apply the same correction.
			// Tactile (hands) keeps floor priority — no FK-baseline treatment.
			if (Eff.Category == EEffectorCategory::Grounded) continue;

			// Contact suppresses floor: when hand is demonstrably on a prop surface
			// (CW > 0.5), the contact constraint is a stronger position reference
			// than proportional floor height. Floor priority fighting contact causes
			// 2-9cm hand drift on fat characters during bent-over instrument emotes.
			if (ContactAccumWeight[EffIdx] > 0.5) continue;

			FIKRigGoal* Goal = EffectorGoals[EffIdx];
			if (!Goal) continue;

			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE) continue;

			const double SrcFloorDist = CachedSrcFloorDists[EffIdx];

			double FloorWeight = CachedFloorWeight[EffIdx] * Eff.FloorCorrectionStrength * Settings.Alpha;
			if (FloorWeight < UE_KINDA_SMALL_NUMBER) continue;

			// D&D: proportional above floor, absolute below
			const double ScaledDist = (SrcFloorDist >= 0.0)
				? SrcFloorDist * FloorState.FloorDistanceRatio
				: SrcFloorDist;

			const FVector TgtFootSurface = Goal->Position + GoalVolCenterOffset[EffIdx] + FloorSupportOffset[EffIdx];
			const double BoneSurfOffset = FVector::DotProduct(CachedPlaneNormal, Goal->Position - TgtFootSurface);
			const double IdealBoneHeight = ScaledDist + BoneSurfOffset;
			const double CurrentBoneHeight = FVector::DotProduct(CachedPlaneNormal, Goal->Position - EffFloorRefPoint[EffIdx]);
			const double HeightDelta = IdealBoneHeight - CurrentBoneHeight;

			// Normal-axis only correction — no horizontal pollution
			Goal->Position += CachedPlaneNormal * HeightDelta * FloorWeight;
		}
	}

	// --- Foot planting pass (post-filter): locks Grounded effector goals during stance ---
	// Two-signal detection: source foot volume touching floor × bone velocity below threshold.
	// Source is ground truth — planting decision from source skeleton, applied to target goal.
	// Critically damped spring for smooth plant/release transitions.
	if (Settings.bEnableFloor && !Settings.bDryRun && InDeltaTime > UE_KINDA_SMALL_NUMBER)
	{
		// Save pre-plant goal positions for drift validation.
		// If a locked plant drifts above where the foot naturally wants to be
		// (e.g., QGnd elevated the goal during tapping), we release the plant.
		TArray<FVector, TInlineAllocator<8>> PrePlantGoalPositions;
		PrePlantGoalPositions.SetNumUninitialized(NumEffectors);
		for (int32 i = 0; i < NumEffectors; ++i)
		{
			PrePlantGoalPositions[i] = EffectorGoals[i] ? EffectorGoals[i]->Position : FVector::ZeroVector;
		}

		for (FGroundContactState& ContactState : GroundContactStates)
		{
			const int32 EffIdx = ContactState.EffectorIdx;
			const FProximityEffector& Eff = Settings.Effectors[EffIdx];
			if (!Eff.bEnabled || !Eff.bEnablePlanting)
			{
				continue;
			}

			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			if (SrcBoneIdx == INDEX_NONE)
			{
				continue;
			}

			FIKRigGoal* Goal = EffectorGoals[EffIdx];
			if (!Goal)
			{
				continue;
			}

			// Ankle bone-center speed (source FK — immune to DnD Z amplification)
			const FVector SrcBonePos = InSourceGlobalPose[SrcBoneIdx].GetLocation();

			// Source foot touching floor (volume-based distance from pre-cached array)
			double SrcFloorDist = CachedSrcFloorDists[EffIdx];

			// Floor-relative velocity decomposition (bak128): separate lift-off (normal)
			// from sliding (tangent). Source→floor relationship is ground truth.
			double SrcNormalSpeed = 0.0;
			double SrcTangentSpeed = 0.0;
			if (!ContactState.bFirstFrame)
			{
				const FVector SrcVelocity = (SrcBonePos - ContactState.PreviousSrcSupportPos) / InDeltaTime;
				SrcNormalSpeed = FMath::Abs(FVector::DotProduct(SrcVelocity, CachedPlaneNormal));
				SrcTangentSpeed = FMath::Sqrt(FMath::Max(0.0, SrcVelocity.SizeSquared() - SrcNormalSpeed * SrcNormalSpeed));
			}
			ContactState.PreviousSrcSupportPos = SrcBonePos;

			// Optional toe bone speed (two-signal discrimination)
			double ToeNormalSpeed = SrcNormalSpeed; // default: same as ankle (single-signal fallback)
			double ToeTangentSpeed = SrcTangentSpeed;
			FVector SrcToePos = SrcBonePos; // fallback: treat toe as ankle when no toe bone
			if (ContactState.SrcToeBoneIdx != INDEX_NONE)
			{
				SrcToePos = InSourceGlobalPose[ContactState.SrcToeBoneIdx].GetLocation();

				if (!ContactState.bFirstFrame)
				{
					const FVector ToeVelocity = (SrcToePos - ContactState.PreviousToePos) / InDeltaTime;
					ToeNormalSpeed = FMath::Abs(FVector::DotProduct(ToeVelocity, CachedPlaneNormal));
					ToeTangentSpeed = FMath::Sqrt(FMath::Max(0.0, ToeVelocity.SizeSquared() - ToeNormalSpeed * ToeNormalSpeed));
				}
				ContactState.PreviousToePos = SrcToePos;

			}

			// Use CachedSrcTouching — already has correct threshold (PropOffset),
			// correct hysteresis (WasFloorWeightActive), and toe enhancement (MIN of
			// ankle, toe). No need to recompute here. (.bak132.3)
			const bool bSrcTouching = CachedSrcTouching[EffIdx];

			// ── Contact type classification (.bak132.3) ──
			// What part of the foot is touching: Air, Flat, Heel, Toe, or Sliding.
			// Pitch from toe-ankle height differential; sliding from tangent speed.
			EFootContactType NewContactType = EFootContactType::Air;
			if (bSrcTouching)
			{
				if (ContactState.SrcToeBoneIdx == INDEX_NONE)
				{
					// No toe bone → can only detect Flat vs Sliding
					NewContactType = (SrcTangentSpeed > Eff.PlantSpeedThreshold)
						? EFootContactType::Sliding : EFootContactType::Flat;
				}
				else
				{
					// Toe-to-ankle height: positive = toe higher (heel contact),
					// negative = toe lower (toe contact / tiptoeing)
					const double ToeRelHeight = FVector::DotProduct(
						CachedPlaneNormal, SrcToePos - SrcBonePos);

					// Threshold proportional to foot volume Z extent
					constexpr double PitchThreshold = 1.5; // cm before scaling
					const double ScaledPitch = PitchThreshold * FloorProportionScale[EffIdx];

					if (SrcTangentSpeed > Eff.PlantSpeedThreshold)
					{
						NewContactType = EFootContactType::Sliding;
					}
					else if (ToeRelHeight > ScaledPitch)
					{
						NewContactType = EFootContactType::Heel;
					}
					else if (ToeRelHeight < -ScaledPitch)
					{
						NewContactType = EFootContactType::Toe;
					}
					else
					{
						NewContactType = EFootContactType::Flat;
					}
				}
			}
			// Contact-type-aware confirmation: Toe contact requires more evidence before
			// committing to a plant. Flat/Heel are stable contacts; Toe is often transient
			// (taps, steps). Sliding/Air don't gate planting (handled by bShouldPlant).
			// (.bak133.2 F2, replaces fixed 2-frame gate from .bak132.3 B5)
			{
				const int32 RequiredFrames = (NewContactType == EFootContactType::Toe) ? 4 : 2;

				if (NewContactType != ContactState.ContactType)
				{
					if (NewContactType == ContactState.PendingContactType)
					{
						++ContactState.ConfirmFrameCount;
						if (ContactState.ConfirmFrameCount >= RequiredFrames)
						{
							ContactState.ContactType = NewContactType;
						}
					}
					else
					{
						ContactState.PendingContactType = NewContactType;
						ContactState.ConfirmFrameCount = 1;
					}
				}
				else
				{
					ContactState.PendingContactType = NewContactType;
					ContactState.ConfirmFrameCount = 0;
				}
			}

			const bool bWasPlanted = ContactState.bIsPlanted;

			// Absolute threshold — floor is a fixed-size surface, planting speed
			// doesn't scale with body proportions (principle: floor is absolute).
			// (.bak132.1: 1.5x hysteresis when planted — higher speed required to release
			// than to engage. Prevents frame-to-frame toggling near threshold boundary.)
			const double EffectiveThreshold = Eff.PlantSpeedThreshold;
			const double ReleaseThreshold = bWasPlanted
				? EffectiveThreshold * 1.5 : EffectiveThreshold;

			// Plant = floor contact AND not lifting AND not sliding.
			// Each component is an independent, clean signal from the floor-relative
			// decomposition. OR gate: EITHER bone being slow on EITHER axis → plant.
			// Falls back to single-signal when SrcToeBoneIdx == INDEX_NONE.
			// Sliding: source foot is on floor but moving tangentially — plant lock would
			// fight the motion. Floor correction stays active, just no lock. (.bak132.3 B4)
			const bool bShouldPlant = !ContactState.bFirstFrame  // no velocity data on first frame after reset
				&& bSrcTouching
				&& ContactState.ContactType != EFootContactType::Sliding
				&& (SrcNormalSpeed < ReleaseThreshold || ToeNormalSpeed < ReleaseThreshold)
				&& (SrcTangentSpeed < ReleaseThreshold || ToeTangentSpeed < ReleaseThreshold);

			// Compatibility: downstream logging expects SrcSpeed / ToeSpeed
			const double SrcSpeed = SrcNormalSpeed;
			const double ToeSpeed = ToeNormalSpeed;

			// Log decomposed signals every frame (bak128 diagnostic)
			if (bDoLog)
			{
				// FlrSpd: S1=ankle normal, S2=ankle tangent, S3=contact type (0=Air,1=Flat,2=Heel,3=Toe,4=Sliding)
				LogV(TEXT("Eff"), EffIdx, TEXT("FlrSpd"), SrcBonePos,
					SrcNormalSpeed, SrcTangentSpeed, (double)ContactState.ContactType);
				// FlrSpd2: S1=toe normal, S2=toe tangent (only meaningful with toe bone)
				LogV(TEXT("Eff"), EffIdx, TEXT("FlrSpd2"), SrcBonePos,
					ToeNormalSpeed, ToeTangentSpeed);
			}

			// Grounded: zero pelvis adjust — floor is the authority, not pelvis.
			// PelvisDelta fights floor correction for thick characters (pelvis volume
			// near floor → large structural correction UP → feet pulled away from floor).
			// IK solver extends leg to bridge pelvis-floor gap. (.bak131)
			FVector PlantPelvisAdjust = PelvisCorrectionDelta;
			if (Eff.Category == EEffectorCategory::Grounded)
			{
				PlantPelvisAdjust = FVector::ZeroVector;
			}
			// NOTE: AdjustedPlant computed below (after drift/engage blocks modify PlantLocation)

			// Drift correction: if PlantLocation has drifted above where the foot
			// naturally wants to be (pre-plant goal), pull it down instead of releasing.
			// Compares PlantLocation (no PelvisDelta) vs PrePlantGoal (no PelvisDelta)
			// so pelvis corrections don't pollute the comparison.
			if (bShouldPlant && bWasPlanted)
			{
				const double PlantedHeight = FVector::DotProduct(CachedPlaneNormal, ContactState.PlantLocation);
				const double NaturalHeight = FVector::DotProduct(CachedPlaneNormal, PrePlantGoalPositions[EffIdx]);
				const double Drift = PlantedHeight - NaturalHeight;
				if (Drift > 1.0)
				{
					// Pull PlantLocation toward natural height (keep 0.5cm tolerance)
					ContactState.PlantLocation -= CachedPlaneNormal * (Drift - 0.5);
				}

				// Source-proportional tangent drift: track the SOURCE foot's horizontal
				// displacement (scaled by proportion), NOT the target FK goal.
				// Previous code tracked PrePlantGoalPositions (target FK + filter),
				// which includes proportional amplification + One Euro lag → swimming
				// even when source is still. Principle 1: Source Is Ground Truth. (.bak132.6)
				{
					const FVector SrcDelta = SrcBonePos - ContactState.SrcPosAtPlant;
					const FVector SrcTangentDelta = SrcDelta
						- CachedPlaneNormal * FVector::DotProduct(CachedPlaneNormal, SrcDelta);

					// Dead zone: sub-0.3cm source tangent drift is animation noise, not intent.
					// Soft onset: subtract threshold from magnitude to avoid pop at boundary.
					// 0.3cm is source-space (pre-scale), body-size independent. (.bak133.2 F1)
					const double DriftMag = SrcTangentDelta.Size();
					const FVector CleanDelta = (DriftMag > 0.3)
						? SrcTangentDelta * ((DriftMag - 0.3) / DriftMag)
						: FVector::ZeroVector;

					// Chain-length ratio = leg-specific proportion scale. Stride distance
					// correlates with leg reach, NOT body width. Body-average tangent (1.7 for
					// chimney) over-scales → drift. Leg chain ratio is typically 1.3-1.4 for
					// the same character. Fallback to body avg if chain data unavailable. (.bak133.2 F1b)
					double HorizontalScale = 1.0;
					if (EffectorChainInfos.IsValidIndex(EffIdx))
					{
						const auto& ECI = EffectorChainInfos[EffIdx];
						if (ECI.SrcChainLength > 1.0)
						{
							HorizontalScale = ECI.ChainLength / ECI.SrcChainLength;
						}
						else
						{
							HorizontalScale = ECI.AvgProportionScale; // fallback
						}
					}
					const FVector ScaledDrift = CleanDelta * HorizontalScale;
					// Apply: plant tangent = initial tangent + source-proportional drift
					const FVector CurrentTangent = ContactState.PlantLocation
						- CachedPlaneNormal * FVector::DotProduct(CachedPlaneNormal, ContactState.PlantLocation);
					const FVector DesiredTangent = ContactState.PlantTangentBase + ScaledDrift;
					ContactState.PlantLocation += (DesiredTangent - CurrentTangent);
				}
			}

			ContactState.bIsPlanted = bShouldPlant;

			if (bShouldPlant && !bWasPlanted)
			{
				// Plant transition: lock current corrected position (post-filter).
				// Reset spring to current goal — eliminates stale velocity from
				// the unplanted state that would overshoot on the first planted frame.
				ContactState.PlantLocation = Goal->Position;
				ContactState.CurrentPosition = Goal->Position;
				ContactState.SpringState = FVectorSpringState();
				// Cache source position + tangent baseline for source-proportional drift. (.bak132.6)
				ContactState.SrcPosAtPlant = SrcBonePos;
				ContactState.PlantTangentBase = ContactState.PlantLocation
					- CachedPlaneNormal * FVector::DotProduct(CachedPlaneNormal, ContactState.PlantLocation);
			}
			else if (!bShouldPlant && bWasPlanted)
			{
				// Release transition: DON'T reset spring. Source-proportional drift
				// kept PlantLocation close to the goal, so the spring's velocity is
				// small and physical. Let it smooth the residual gap (FK retarget error
				// only, typically <2cm) over a few frames instead of hard popping.
				// Safety: cap velocity to prevent overshoot from edge cases where
				// proportion scaling diverges from FK retarget scaling. (.bak132.6)
				const double MaxReleaseVelocity = Eff.PlantSpeedThreshold * 2.0
					* (EffectorChainInfos.IsValidIndex(EffIdx)
						? EffectorChainInfos[EffIdx].AvgProportionScale : 1.0);
				const double VelMag = ContactState.SpringState.Velocity.Size();
				if (VelMag > MaxReleaseVelocity)
				{
					ContactState.SpringState.Velocity *= MaxReleaseVelocity / VelMag;
				}
			}

			// Recompute AdjustedPlant AFTER drift/engage/release blocks have
			// finished modifying PlantLocation. Previously captured at line 8180
			// before drift → spring target was one frame stale. (.bak132.6 fix)
			const FVector AdjustedPlant = ContactState.PlantLocation + PlantPelvisAdjust;

			// --- Floor-clamp AdjustedPlant for Grounded effectors ---
			// PelvisDelta can pull AdjustedPlant below the floor boundary during
			// pelvis drops. Without clamping, the spring targets a below-floor
			// position and the post-spring Clamp must override every frame (hard lift).
			// Pre-clamping keeps the spring target floor-consistent, making the
			// Clamp a true safety net.
			FVector FloorClampedPlant = AdjustedPlant;
			if (bShouldPlant && Eff.Category == EEffectorCategory::Grounded
				&& Settings.bEnableFloor)
			{
				const FVector PlantLowest = FloorClampedPlant
					+ GoalVolCenterOffset[EffIdx] + FloorSupportOffset[EffIdx];
				const double PlantFloorPen = FVector::DotProduct(
					CachedPlaneNormal, PlantLowest - EffFloorRefPoint[EffIdx]);
				const double SrcPen = CachedSrcFloorDists[EffIdx];
				const double AllowedPen = (SrcPen < 0.0) ? SrcPen : 0.0;
				if (PlantFloorPen < AllowedPen)
				{
					FloorClampedPlant -= CachedPlaneNormal * (PlantFloorPen - AllowedPen);
				}
			}

			const FVector SpringTarget = bShouldPlant ? FloorClampedPlant : Goal->Position;
			if (bDoLog && bShouldPlant)
			{
				LogV(TEXT("Eff"), EffIdx, TEXT("Plant"), FloorClampedPlant,
					SrcSpeed, ToeSpeed);
			}

			// Initialize spring on first frame to avoid snapping
			if (ContactState.bFirstFrame)
			{
				ContactState.CurrentPosition = Goal->Position;
				ContactState.bFirstFrame = false;
			}

			// Spring always runs — provides smooth planted→free transition.
			// (.bak132.1: removed Grounded bypass. Spring tracks SpringTarget continuously
			// so CurrentPosition is never stale when FloorW re-engages. FloorWeight blend
			// at line below handles free→spring handoff: FloorWeight=0 → passthrough.)
			{
				// Proportion-aware spring: characters with larger proportion delta get stiffer
				// spring to compensate for larger FK-to-plant divergence. Scale factor:
				// 1.0x at proportion=1.0 (same size), ~1.4x at proportion=1.7 (chimney).
				// Clamped to prevent runaway stiffness. (.bak133.2 F3)
				const double PropDelta = EffectorChainInfos.IsValidIndex(EffIdx)
					? FMath::Abs(EffectorChainInfos[EffIdx].AvgProportionScale - 1.0) : 0.0;
				const double StiffnessScale = 1.0 + FMath::Min(PropDelta, 1.0) * 0.6;
				const float Omega = static_cast<float>(Eff.PlantSpringStrength * StiffnessScale * 2.0 * PI);
				const float StableDT = FMath::Min(static_cast<float>(InDeltaTime), 1.0f / Omega);
				ContactState.CurrentPosition = UKismetMathLibrary::VectorSpringInterp(
					ContactState.CurrentPosition,
					SpringTarget,
					ContactState.SpringState,
					Omega * Omega,  // stiffness = ω²
					1.0f,           // critical damping
					StableDT,
					1.0f,           // mass
					0.0f);          // target velocity amount

				// FloorW blend: near surface uses spring, lifting uses live goal.
				// Grounded: spring always active (SpringProximity=1). GroundedFloorZ
				// rate limiter is the sole authority on airborne transitions; the spring
				// just smooths. Decoupling prevents FloorWeight flicker from bypassing
				// the spring and exposing the partially-released correction. (.bak132.5)
				const double SpringProximity = (Eff.Category == EEffectorCategory::Grounded)
					? 1.0 : CachedFloorWeight[EffIdx];
				Goal->Position = FMath::Lerp(SpringTarget, ContactState.CurrentPosition, SpringProximity);

				// Non-Grounded: sync spring to goal when FloorWeight=0 to prevent
				// divergence during airborne frames. Grounded doesn't need this —
				// spring is always active, GroundedFloorZ handles the ramp. (.bak132.3, .bak132.5)
				if (SpringProximity < UE_KINDA_SMALL_NUMBER)
				{
					ContactState.CurrentPosition = Goal->Position;
				}
			}

			if (bDoLog)
			{
				LogV(TEXT("Eff"), EffIdx, TEXT("Sprng"), Goal->Position,
					ContactState.bIsPlanted ? 1.0 : 0.0, CachedFloorWeight[EffIdx]);
			}
			Goal->PositionAlpha = 1.0f;

#if WITH_EDITOR
			// Augment floor debug entry with planting state
			for (auto& FD : TempFloorDebug)
			{
				if (FD.EffectorIdx == EffIdx)
				{
					FD.bPlantingEnabled = true;
					FD.bIsPlanted = ContactState.bIsPlanted;
					FD.PlantLocation = ContactState.PlantLocation;
					FD.SrcSpeed = SrcSpeed;
					FD.ToeSpeed = ToeSpeed;
					FD.bSrcTouching = bSrcTouching;
					FD.bHasToeBone = (ContactState.SrcToeBoneIdx != INDEX_NONE);
					break;
				}
			}
#endif
		}
	}

	// --- Hard floor clamp (safety net, post-filter + post-planting) ---
	// After all corrections, ensure no effector goal penetrates the floor plane.
	// Should rarely fire — the proactive D&D floor correction handles normal cases.
	// Runs after filter per feedback: hard constraints must follow smoothing.
	if (Settings.bEnableFloor && !Settings.bDryRun)
	{
		for (const FEffectorFloorState& FloorState : EffectorFloorStates)
		{
			const int32 EffIdx = FloorState.EffectorIdx;
			FIKRigGoal* Goal = EffectorGoals[EffIdx];
			if (!Goal)
			{
				continue;
			}

			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE)
			{
				continue;
			}

			const FVector LowestPoint = Goal->Position + GoalVolCenterOffset[EffIdx] + FloorSupportOffset[EffIdx];
			const double FloorPenetration = FVector::DotProduct(CachedPlaneNormal, LowestPoint - EffFloorRefPoint[EffIdx]);

			// Source-aware: if source also penetrates floor, allow proportional penetration
			const double SrcFloorPenetration = CachedSrcFloorDists[EffIdx];

			if (SrcFloorPenetration < 0.0)
			{
				// Source below floor — allow target same absolute depth (floor doesn't scale with body)
				const double AllowedPenetration = SrcFloorPenetration;
				if (FloorPenetration >= AllowedPenetration)
				{
					continue; // within allowed depth
				}
				// Clamp to proportional depth (only excess)
				Goal->Position += CachedPlaneNormal * (AllowedPenetration - FloorPenetration);
				if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Clamp"), Goal->Position, FloorPenetration, SrcFloorPenetration); }
			}
			else if (FloorPenetration < 0.0)
			{
				// Source above floor — absolute clamp (existing behavior)
				Goal->Position -= CachedPlaneNormal * FloorPenetration;
				if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Clamp"), Goal->Position, FloorPenetration, 0.0); }
			}

			// Ceiling clamp for Grounded: when source foot is touching the floor,
			// don't allow the target foot to be more than a tolerance ABOVE the ideal
			// proportional floor height. Catches residual spikes from any upstream
			// transient (rate limiter flicker, spring recovery, filter lag).
			// Hard constraint post-filter — Principle 5. (.bak132.5)
			// Gate: fire when source is touching OR rate limiter still has residual
			// correction. Covers the 2+ frame CachedSrcTouching flicker window where
			// the rate limiter releases but the old gate left the clamp inactive.
			// During genuine liftoff, HeightError stays small (source also rising)
			// so the clamp is a no-op. Self-scaling: gate duration = release duration. (.bak132.8)
			if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded
				&& (CachedSrcTouching[EffIdx]
					|| FMath::Abs(PreviousGroundedFloorZ[EffIdx]) > UE_KINDA_SMALL_NUMBER))
			{
				const double SrcDist = CachedSrcFloorDists[EffIdx];
				const double ScaledDist = (SrcDist >= 0.0)
					? SrcDist * FloorState.FloorDistanceRatio : SrcDist;
				// BoneSurfOffset: bone is above the lowest volume surface point
				const double BoneSurfOffset = FVector::DotProduct(
					CachedPlaneNormal, Goal->Position - LowestPoint);
				const double IdealBoneHeight = ScaledDist + BoneSurfOffset;
				const double CurrentBoneHeight = FVector::DotProduct(
					CachedPlaneNormal, Goal->Position - EffFloorRefPoint[EffIdx]);
				const double HeightError = CurrentBoneHeight - IdealBoneHeight;
				// Tolerance: proportional to foot size, minimum 1cm. Allows normal
				// animation variation without clamping, catches >1cm spikes.
				const double CeilingTolerance = FMath::Max(1.0, 2.0 * FloorProportionScale[EffIdx]);
				if (HeightError > CeilingTolerance)
				{
					Goal->Position -= CachedPlaneNormal * (HeightError - CeilingTolerance);
					if (bDoLog) { LogV(TEXT("Eff"), EffIdx, TEXT("Ceil"), Goal->Position, HeightError, CeilingTolerance); }
				}
			}

			// Sync spring CurrentPosition to clamped Goal so the spring doesn't
			// accumulate velocity banging against the floor boundary. Without this,
			// the spring undershoots through floor each frame, clamp overrides, and
			// the cycle creates micro-bounce. (.bak132.1)
			if (Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded)
			{
				for (FGroundContactState& CS : GroundContactStates)
				{
					if (CS.EffectorIdx == EffIdx)
					{
						CS.CurrentPosition = Goal->Position;
						break;
					}
				}
			}
		}
	}

#if WITH_EDITOR
	{
		FScopeLock Lock(&DebugDataMutex);
		DebugDrawInfo.bFloorActive = Settings.bEnableFloor;
		if (Settings.bEnableFloor)
		{
			DebugDrawInfo.FloorPlanePoint = CachedPlanePoint;
			DebugDrawInfo.FloorPlaneNormal = CachedPlaneNormal;
			DebugDrawInfo.FloorEffectors = MoveTemp(TempFloorDebug);
		}
		else
		{
			DebugDrawInfo.FloorEffectors.Reset();
		}
		DebugDrawInfo.bValid = true;
	}
#endif

	// --- Quality metrics (logged only, zero gameplay cost) ---
	if (bDoLog)
	{
		// QGnd: ground penetration depth per floor effector (> 1cm)
		if (Settings.bEnableFloor)
		{
			for (const FEffectorFloorState& FloorState : EffectorFloorStates)
			{
				const int32 EffIdx = FloorState.EffectorIdx;
				const FIKRigGoal* Goal = EffectorGoals[EffIdx];
				if (!Goal) continue;

				FCachedVolumeTransform GoalVol = CachedGoalVols[EffIdx];
				GoalVol.Center = Goal->Position + GoalVolCenterOffset[EffIdx];
				const FVector LowestPoint = ComputeSupportPointCached(GoalVol, -CachedPlaneNormal);
				const double Penetration = FVector::DotProduct(CachedPlaneNormal, LowestPoint - EffFloorRefPoint[EffIdx]);
				if (Penetration < -1.0) // > 1cm below floor
				{
					LogV(TEXT("Eff"), EffIdx, TEXT("QGnd"),
						Goal->Position, -Penetration, 0.0, 0.0);
				}
			}
		}

		// QSlide: foot slide distance during active planting
		if (Settings.bEnableFloor)
		{
			for (const FGroundContactState& ContactState : GroundContactStates)
			{
				if (!ContactState.bIsPlanted) continue;
				const int32 EffIdx = ContactState.EffectorIdx;
				const FIKRigGoal* Goal = EffectorGoals[EffIdx];
				if (!Goal) continue;

				// Grounded effectors zero PelvisCorrectionDelta in their planting path,
			// so the diagnostic must match. Otherwise QSlide reports phantom slide. (.bak132.3)
			const FVector PelvisAdj = (Settings.Effectors[EffIdx].Category == EEffectorCategory::Grounded)
				? FVector::ZeroVector : PelvisCorrectionDelta;
			const FVector AdjustedPlant = ContactState.PlantLocation + PelvisAdj;
				const double SlideError = FVector::Dist(Goal->Position, AdjustedPlant);
				if (SlideError > 0.5) // > 5mm slide from plant lock
				{
					LogV(TEXT("Eff"), EffIdx, TEXT("QSlide"),
						Goal->Position, SlideError, 0.0, 0.0);
				}
			}
		}

		// QCont: contact preservation error (hand-to-prop surface)
		// Gate on CW > 0.3 — during transitions CW decays geometrically and
		// firing QCont on fading contact just adds noise, not signal.
		for (int32 EffIdx = 0; EffIdx < NumEffectors; ++EffIdx)
		{
			const double CW = ContactAccumWeight[EffIdx];
			if (CW < 0.3) continue;
			const FIKRigGoal* Goal = EffectorGoals[EffIdx];
			if (!Goal) continue;

			const FVector ContactIdeal = ContactAccumWeightedPos[EffIdx] / CW;
			const double Error = FVector::Dist(Goal->Position, ContactIdeal);
			if (Error > 0.5) // > 5mm deviation from contact ideal
			{
				LogV(TEXT("Eff"), EffIdx, TEXT("QCont"),
					Goal->Position, Error, CW, 0.0);
			}
		}
	}

	// --- Perf timing + final positions (flush deferred to after pole vector) ---
	if (bDoLog)
	{
		PerfT5 = FPlatformTime::Seconds();
		// Sys/Perf: stage durations in microseconds
		// X=Precomp+Pins, Y=DnD+Floor+Contact, Z=Apply+Pairs
		// S1=Intersection, S2=PostFilter+Plant, S3=Total (T0→T5)
		LogV(TEXT("Sys"), 0, TEXT("Perf"),
			FVector((PerfT1 - PerfT0) * 1e6, (PerfT2 - PerfT1) * 1e6, (PerfT3 - PerfT2) * 1e6),
			(PerfT4 - PerfT3) * 1e6, (PerfT5 - PerfT4) * 1e6, (PerfT5 - PerfT0) * 1e6);

		// Log final effector goal positions (after all corrections including planting)
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			if (const FIKRigGoal* Goal = EffectorGoals[EffIdx])
			{
				LogV(TEXT("Eff"), EffIdx, TEXT("Final"), Goal->Position);
			}
		}
	}
}

// ---------------------------------------------------------------------------
// Op — ResetTemporalState (shared by manual reset, auto-discontinuity, OnPlaybackReset)
// ---------------------------------------------------------------------------

void FIKRetargetProximityIKOp::ResetTemporalState()
{
	for (auto& F : EffectorFilters) { F.Reset(); }
	for (auto& F : PinFilters) { F.Reset(); }
	for (double& A : SmoothedPairAlpha) { A = 0.0; }
	for (double& C : CachedGripClearance) { C = 0.0; }
	for (double& G : GripAccum) { G = 0.0; }
	for (double& G : PrevGripCW) { G = 0.0; }
	for (FGroundContactState& S : GroundContactStates)
	{
		S.bIsPlanted = false;
		S.bFirstFrame = true;
		S.ContactType = EFootContactType::Air;
		S.PendingContactType = EFootContactType::Air;
		S.PreviousSrcSupportPos = FVector::ZeroVector;
		S.PreviousToePos = FVector::ZeroVector;
		S.SpringState = FVectorSpringState();
		S.SrcPosAtPlant = FVector::ZeroVector;
		S.PlantTangentBase = FVector::ZeroVector;
	}
	for (double& W : PrevContactWeight) { W = 0.0; }
	for (FVector& P : PrevContactIdeal) { P = FVector::ZeroVector; }
	for (FVector& V : CachedAntiPenPush) { V = FVector::ZeroVector; }
	for (double& E : CachedPinEngagement) { E = 0.0; }

	for (FVector& V : CachedClearancePush) { V = FVector::ZeroVector; }
	for (FVector& V : CachedWeaponPush) { V = FVector::ZeroVector; }
	for (FVector& V : CachedDnDCorrection) { V = FVector::ZeroVector; }
	for (FVector& V : CachedIntersectionPush) { V = FVector::ZeroVector; }
	for (int32& F : IntersectionHoldFrames) { F = 0; }
	for (double& Z : PreviousGroundedFloorZ) { Z = 0.0; }
	for (bool& B : PreviousFloorWeightActive) { B = false; }
	for (bool& B : RateLimiterWasTouching) { B = false; }
	for (double& T : GroundedAirborneTimer) { T = 10.0; } // start as "long airborne" — no stale hysteresis
	FilterWarmupFrames = 5;
	for (auto& PS : PoleChainStates) { PS.CachedPoleAngle = 0.0; }
	for (auto& PVP : AttachPinVolumePairs) { PVP.CachedSrcDir = FVector::ZeroVector; }
	for (auto& EPP : AttachPinEffectorPairs) { EPP.CachedSrcDir = FVector::ZeroVector; }
	DiagLogBuffer.Reset();
}

// ---------------------------------------------------------------------------
// Op — OnPlaybackReset
// ---------------------------------------------------------------------------

void FIKRetargetProximityIKOp::OnPlaybackReset()
{
	// Flush any accumulated log data before reset clears the buffer
	if (!DiagLogBuffer.IsEmpty())
	{
		static const TCHAR* DiagLogPath = TEXT("C:/Temp/ProximityIKLog.csv");
		FFileHelper::SaveStringToFile(DiagLogBuffer, DiagLogPath,
			FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
	}
	ResetTemporalState();
	for (FVector& V : PrevEffectorFKPositions) { V = FVector::ZeroVector; }
	bResetConsumed = false;
}

void FIKRetargetProximityIKOp::AnimGraphPreUpdateMainThread(USkeletalMeshComponent& SourceMeshComponent, USkeletalMeshComponent& TargetMeshComponent)
{
	CachedTargetComponentTransform = TargetMeshComponent.GetComponentTransform();
}

void FIKRetargetProximityIKOp::CollectRetargetedBones(TSet<int32>& OutRetargetedBones) const
{
	if (!Settings.bEnableAttachPins)
	{
		return;
	}
	for (const auto& [SrcIdx, TgtIdx] : AttachPinBoneIndices)
	{
		if (TgtIdx != INDEX_NONE)
		{
			OutRetargetedBones.Add(TgtIdx);
		}
	}
}

// ---------------------------------------------------------------------------
// Op — RunAfterParent (pole vector de-intersection)
// ---------------------------------------------------------------------------

void FIKRetargetProximityIKOp::RunAfterParent(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	if (!bIsInitialized)
	{
		return;
	}

	// Diagnostic logging lambda (mirrors Run() — appends to same DiagLogBuffer member)
	const bool bDoLog = Settings.bLogPipelineToFile;
	static const TCHAR* DiagLogPath = TEXT("C:/Temp/ProximityIKLog.csv");
	const uint32 InstId = static_cast<uint32>(reinterpret_cast<uintptr_t>(this) & 0xFFFFF);
	auto LogV = [&](const TCHAR* Type, int32 Idx, const TCHAR* Stage,
		const FVector& V, double S1 = 0, double S2 = 0, double S3 = 0)
	{
		DiagLogBuffer += FString::Printf(
			TEXT("%d,%05X,%.5f,%d,%s,%d,%s,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f\n"),
			DiagFrameCounter, InstId, InDeltaTime, FilterWarmupFrames,
			Type, Idx, Stage, V.X, V.Y, V.Z, S1, S2, S3);
	};

	// --- Pole vector de-intersection (optional) ---
	if (Settings.bEnablePoleVector && PoleChainStates.Num() > 0)
	{
	const int32 NumTrackingVolumes = Settings.TrackingVolumes.Num();

#if WITH_EDITOR
	TArray<FProximityDebugPoleInfo, TInlineAllocator<4>> PoleDebugStaging;
	PoleDebugStaging.SetNum(PoleChainStates.Num());
#endif

	for (int32 ChainIdx = 0; ChainIdx < PoleChainStates.Num(); ++ChainIdx)
	{
		const FProximityPoleChain& ChainSettings = Settings.PoleChains[ChainIdx];
		FPoleChainState& State = PoleChainStates[ChainIdx];

		if (!ChainSettings.bEnabled || State.TgtPoleBoneIdx == INDEX_NONE
			|| State.TgtChainStartIdx == INDEX_NONE || State.TgtChainEndIdx == INDEX_NONE)
		{
#if WITH_EDITOR
			PoleDebugStaging[ChainIdx].bValid = false;
#endif
			continue;
		}

		// 1. Compute chain axis
		const FVector ChainOrigin = OutTargetGlobalPose[State.TgtChainStartIdx].GetLocation();
		const FVector ChainEndPos = OutTargetGlobalPose[State.TgtChainEndIdx].GetLocation();
		const FVector ChainAxis = (ChainEndPos - ChainOrigin).GetSafeNormal();
		if (ChainAxis.IsNearlyZero())
		{
#if WITH_EDITOR
			PoleDebugStaging[ChainIdx].bValid = false;
#endif
			continue;
		}

		// 2. Compute pole sphere position
		const FTransform PoleTfm = FTransform(ChainSettings.SphereOffset) * OutTargetGlobalPose[State.TgtPoleBoneIdx];
		const FVector SphereCenter = PoleTfm.GetLocation();
		FVector PoleVec = FVector::VectorPlaneProject(SphereCenter - ChainOrigin, ChainAxis);
		const double PoleVecLen = PoleVec.Size();

		// 3. Colinearity guard: when pole bone is near the chain axis, PoleVec becomes
		// unreliable (near-zero). Blend toward the rest-pose pole direction.
		constexpr double kMinPoleVecLen = 2.0;  // below ~2cm direction is noise-dominated
		if (PoleVecLen < kMinPoleVecLen && !State.RestPoleDir.IsZero())
		{
			const double Alpha = PoleVecLen / kMinPoleVecLen;  // 0 when on axis, 1 at threshold
			const FVector FallbackPoleVec = State.RestPoleDir * kMinPoleVecLen;
			PoleVec = FMath::Lerp(FallbackPoleVec, PoleVec, Alpha);
		}

		// Reversed elbow guard with smooth blend zone: when pole direction approaches
		// the opposite side of rest pose, blend toward reflection instead of flipping instantly.
		// Prevents frame-to-frame toggling when dot product oscillates near zero.
		if (!State.RestPoleDir.IsZero() && PoleVecLen > UE_KINDA_SMALL_NUMBER)
		{
			const FVector PoleDir = PoleVec.GetSafeNormal();
			const double RestDot = FVector::DotProduct(PoleDir, State.RestPoleDir);

			constexpr double kBlendMargin = 0.15; // blend zone: dot in [0, kBlendMargin]
			if (RestDot < kBlendMargin)
			{
				const FVector ReflectedPoleVec = FVector::VectorPlaneProject(PoleVec, State.RestPoleDir)
					+ State.RestPoleDir * FMath::Abs(FVector::DotProduct(PoleVec, State.RestPoleDir));
				const double BlendAlpha = FMath::Clamp(RestDot / kBlendMargin, 0.0, 1.0);
				PoleVec = FMath::Lerp(ReflectedPoleVec, PoleVec, BlendAlpha);
			}
		}

		// PoleVec is finalized — pre-compute normalized for angle computation in step 6.
		const FVector PoleNorm = PoleVec.GetSafeNormal();

		// 4. Accumulate push delta from all tracking volumes
		FVector TotalDelta = FVector::ZeroVector;
		int32 PoleNumIntersecting = 0;

		// Per-volume intersection data for diagnostic logging
		// Struct + inline TArray declared unconditionally (no heap alloc), only populated behind log gate.
		struct FPoleVolHit { int32 VolIdx; FVector Push; double SignedDist; double Threshold; };
		TArray<FPoleVolHit, TInlineAllocator<4>> PoleVolHits;

		// Source pole sphere position (for source-aware tolerance)
		FVector SrcSphereCenter = FVector::ZeroVector;
		if (State.SrcPoleBoneIdx != INDEX_NONE)
		{
			const FTransform SrcPoleTfm = FTransform(ChainSettings.SphereOffset) * InSourceGlobalPose[State.SrcPoleBoneIdx];
			SrcSphereCenter = SrcPoleTfm.GetLocation();
		}

		for (int32 VolIdx = 0; VolIdx < NumTrackingVolumes; ++VolIdx)
		{
			if (!Settings.TrackingVolumes[VolIdx].bEnabled)
			{
				continue;
			}

			// Skip volumes on the same limb as this pole chain
			const int32 TgtVolBoneIdx = TrackingVolumeBoneIndices[VolIdx].Value;
			if (TgtVolBoneIdx != INDEX_NONE && State.ChainSubtreeBoneIndices.Contains(TgtVolBoneIdx))
			{
				continue;
			}

			// User-excluded volumes (e.g. large pelvis on short-legged characters)
			if (State.ExcludedVolumeMask.IsValidIndex(VolIdx) && State.ExcludedVolumeMask[VolIdx])
			{
				continue;
			}

			// Target tracking volume (reuse cached from Run())
			const FCachedVolumeTransform& CachedTgtVol = CachedTrackingVolumes[2 * VolIdx + 1];

			// Bounding-sphere early-out
			const double PoleCenterDistSq = FVector::DistSquared(SphereCenter, CachedTgtVol.Center);
			const double PoleBound = ChainSettings.SphereRadius + CachedTgtVol.MaxExtent;
			if (PoleCenterDistSq > PoleBound * PoleBound)
			{
				continue;
			}

			// Sphere-vs-volume intersection:
			// Direction from volume center toward sphere
			FVector Dir = SphereCenter - CachedTgtVol.Center;
			const double DirLen = Dir.Size();
			if (DirLen < UE_KINDA_SMALL_NUMBER)
			{
				Dir = FVector::UpVector;
			}
			else
			{
				Dir /= DirLen;
			}

			// Volume surface point toward sphere
			const FVector VolSurface = ComputeSupportPointCached(CachedTgtVol, Dir);
			const double SignedDist = FVector::DotProduct(SphereCenter - VolSurface, Dir) - ChainSettings.SphereRadius;

			// Early-out: sphere doesn't touch volume surface at all — skip source-aware check
			if (SignedDist >= 0.0)
			{
				continue;
			}

			// Source-aware tolerance (only computed when target sphere actually penetrates)
			// Proportional: scale source distance by body volume extent ratio.
			double AllowedThreshold = Settings.IntersectionPadding;
			double SrcSignedDist = 0.0;
			if (State.SrcPoleBoneIdx != INDEX_NONE)
			{
				const FCachedVolumeTransform& CachedSrcVol = CachedTrackingVolumes[2 * VolIdx];
				FVector SrcDir = SrcSphereCenter - CachedSrcVol.Center;
				const double SrcDirLen = SrcDir.Size();
				if (SrcDirLen > UE_KINDA_SMALL_NUMBER)
				{
					SrcDir /= SrcDirLen;
					const FVector SrcVolSurface = ComputeSupportPointCached(CachedSrcVol, SrcDir);
					SrcSignedDist = FVector::DotProduct(SrcSphereCenter - SrcVolSurface, SrcDir) - ChainSettings.SphereRadius;
					const double PoleScaleRatio = (CachedSrcVol.MaxExtent > UE_KINDA_SMALL_NUMBER)
						? (CachedTgtVol.MaxExtent / CachedSrcVol.MaxExtent) : 1.0;
					const double ScaledSrcDist = SrcSignedDist * PoleScaleRatio;
					AllowedThreshold = FMath::Min(ScaledSrcDist, 0.0) + Settings.IntersectionPadding;
				}
			}

			if (SignedDist < AllowedThreshold)
			{
				const double PenetrationDepth = AllowedThreshold - SignedDist;
				const FVector VolPush = Dir * PenetrationDepth;
				TotalDelta += VolPush;
				++PoleNumIntersecting;
				if (bDoLog)
				{
					PoleVolHits.Add({VolIdx, VolPush, SignedDist, AllowedThreshold});
				}
			}
		}

		// 5. Project delta onto plane perpendicular to chain axis
		const FVector PoleDelta = FVector::VectorPlaneProject(TotalDelta, ChainAxis);

		const bool bHasIntersection = !PoleDelta.IsNearlyZero();
		double RawAngle = 0.0;

		if (bHasIntersection)
		{
			// 6. Compute rotation angle (atan2 in the perpendicular plane)
			const FVector DesiredLoc = PoleVec + PoleDelta;
			const FVector RotDir = FVector::CrossProduct(ChainAxis, PoleNorm);
			const FVector DesiredNorm = DesiredLoc.GetSafeNormal();
			double Angle = FMath::Atan2(
				FVector::DotProduct(DesiredNorm, RotDir),
				FVector::DotProduct(DesiredNorm, PoleNorm));

			// Pole stability weight: correction proportional to elbow distance from chain axis.
			// Directly prevents atan2 amplification when PoleVecLen is small.
			const double RefRadius = (ChainSettings.PoleStabilityRadius > 0.0)
				? ChainSettings.PoleStabilityRadius : State.RestPoleVecLen;
			const double PoleW = (RefRadius > UE_KINDA_SMALL_NUMBER)
				? FMath::Clamp(PoleVecLen / RefRadius, 0.0, 1.0) : 1.0;

			Angle *= ChainSettings.Weight * PoleW;
			RawAngle = Angle;
		}

		// 6b. Asymmetric EMA — just takes the sharpest edge off activation/deactivation.
		// Very subtle: high alpha = nearly pass-through, only smooths transitions.
		double AppliedAngle;
		{
			const double PrevAngle = State.CachedPoleAngle;
			constexpr double kDeadbandRad = 0.3 * (PI / 180.0); // 0.3°

			if (bHasIntersection)
			{
				if (FMath::Abs(PrevAngle) < kDeadbandRad)
				{
					// Activation: 70% first frame — nearly instant, just avoids full pop
					AppliedAngle = RawAngle * 0.7;
				}
				else if (FMath::Sign(RawAngle) != FMath::Sign(PrevAngle))
				{
					// Direction reversal: moderate caution
					AppliedAngle = FMath::Lerp(PrevAngle, RawAngle, 0.4);
				}
				else
				{
					// Steady-state: near pass-through
					AppliedAngle = FMath::Lerp(PrevAngle, RawAngle, 0.7);
				}
			}
			else
			{
				// Deactivation: fast decay (×0.7/frame ≈ 3 frames to sub-deadband)
				AppliedAngle = PrevAngle * 0.7;
				if (FMath::Abs(AppliedAngle) < kDeadbandRad)
				{
					AppliedAngle = 0.0;
				}
			}
			State.CachedPoleAngle = AppliedAngle;
		}

		// 7. Apply rotation — rigid rotation of entire subtree around chain origin
		//    (outside bHasIntersection so deactivation decay can still rotate)
		if (!Settings.bDryRun && !FMath::IsNearlyZero(AppliedAngle))
		{
			const FQuat Rotation(ChainAxis, AppliedAngle);

			// Rotate chain start
			FTransform& BaseOfChain = OutTargetGlobalPose[State.TgtChainStartIdx];
			BaseOfChain.SetRotation(Rotation * BaseOfChain.GetRotation());

			// Rotate all children's global transforms around chain origin
			for (int32 ChildIdx : State.AllChildrenWithinChain)
			{
				FTransform& ChildTfm = OutTargetGlobalPose[ChildIdx];
				ChildTfm.SetLocation(ChainOrigin + Rotation.RotateVector(ChildTfm.GetLocation() - ChainOrigin));
				ChildTfm.SetRotation(Rotation * ChildTfm.GetRotation());
			}
		}

		// Pole diagnostic: comprehensive per-stage logging (shares main DiagLogBuffer).
		if (bDoLog)
		{
			const double AngleDeg = FMath::RadiansToDegrees(AppliedAngle);
			const double PushMag = PoleDelta.Size();
			const double ChainLen = FVector::Dist(ChainOrigin, ChainEndPos);

			// Stability weight (recompute for logging — only meaningful when intersecting)
			const double LogRefRadius = (ChainSettings.PoleStabilityRadius > 0.0)
				? ChainSettings.PoleStabilityRadius : State.RestPoleVecLen;
			const double LogPoleW = (LogRefRadius > UE_KINDA_SMALL_NUMBER)
				? FMath::Clamp(PoleVecLen / LogRefRadius, 0.0, 1.0) : 1.0;

			// Colinearity guard active flag
			constexpr double kLogMinPoleVecLen = 2.0;
			const double bColinearityActive = (PoleVecLen < kLogMinPoleVecLen && !State.RestPoleDir.IsZero()) ? 1.0 : 0.0;

			// RestDot (reversed elbow indicator)
			double LogRestDot = 1.0;
			if (!State.RestPoleDir.IsZero() && PoleVecLen > UE_KINDA_SMALL_NUMBER)
			{
				LogRestDot = FVector::DotProduct(PoleVec.GetSafeNormal(), State.RestPoleDir);
			}

			LogV(TEXT("Pole"), ChainIdx, TEXT("Src"), SrcSphereCenter);
			LogV(TEXT("Pole"), ChainIdx, TEXT("Tgt"), SphereCenter, PoleVecLen, LogRestDot, bColinearityActive);
			LogV(TEXT("Pole"), ChainIdx, TEXT("Axis"), ChainAxis, ChainLen);
			LogV(TEXT("Pole"), ChainIdx, TEXT("Rest"), State.RestPoleDir, State.RestPoleVecLen, LogRefRadius);
			LogV(TEXT("Pole"), ChainIdx, TEXT("Vec"), PoleVec, PoleVecLen, AngleDeg, PushMag);
			for (const FPoleVolHit& Hit : PoleVolHits)
			{
				LogV(TEXT("Pole"), ChainIdx, TEXT("Vol"), Hit.Push, Hit.SignedDist, Hit.Threshold, static_cast<double>(Hit.VolIdx));
			}
			LogV(TEXT("Pole"), ChainIdx, TEXT("Push"), PoleDelta, TotalDelta.Size(), static_cast<double>(PoleNumIntersecting), LogPoleW);
			{
				const FTransform PostPoleTfm = FTransform(ChainSettings.SphereOffset) * OutTargetGlobalPose[State.TgtPoleBoneIdx];
				LogV(TEXT("Pole"), ChainIdx, TEXT("App"), PostPoleTfm.GetLocation(), AngleDeg, LogPoleW, bHasIntersection ? 1.0 : 0.0);
			}
		}

#if WITH_EDITOR
		{
			auto& D = PoleDebugStaging[ChainIdx];
			D.bValid = true;
			// Re-read sphere position from the (potentially rotated) pose so debug draws at final location
			const FTransform PostPoleTfm = FTransform(ChainSettings.SphereOffset) * OutTargetGlobalPose[State.TgtPoleBoneIdx];
			D.SphereCenter = PostPoleTfm.GetLocation();
			D.PushDelta = PoleDelta;
			D.ChainAxis = ChainAxis;
			D.ChainOrigin = ChainOrigin;
			D.ChainEnd = ChainEndPos;
			D.SphereRadius = ChainSettings.SphereRadius;
			D.RotationAngle = AppliedAngle;
			D.bIntersecting = bHasIntersection;
		}
#endif
	}

#if WITH_EDITOR
	{
		FScopeLock Lock(&DebugDataMutex);
		for (int32 i = 0; i < PoleDebugStaging.Num(); ++i)
		{
			if (DebugDrawInfo.PoleChains.IsValidIndex(i))
			{
				DebugDrawInfo.PoleChains[i] = PoleDebugStaging[i];
			}
		}
	}
#endif
	} // end bEnablePoleVector

	// --- Re-pin weapon attach bone (post-IK) ---
	// The pre-pass in Run() pins relative to the FK hand position, but the IK solver
	// then moves the hand to the pair-constraint goal without updating weapon children.
	// Re-pin here using the final post-IK hand position so the weapon tracks correctly.
	if (Settings.bEnableEffectorPairs)
	{
		// Helper: re-pin a single attach bone (direct assignment, no child propagation)
		auto RePinAttachBone = [&](int32 SrcAttachIdx, int32 TgtAttachIdx, int32 SrcParentIdx, int32 TgtParentIdx)
		{
			if (SrcAttachIdx == INDEX_NONE || TgtAttachIdx == INDEX_NONE
				|| SrcParentIdx == INDEX_NONE || TgtParentIdx == INDEX_NONE)
			{
				return;
			}
			const FVector SrcLocalVector = InSourceGlobalPose[SrcAttachIdx].GetLocation()
				- InSourceGlobalPose[SrcParentIdx].GetLocation();
			const FVector NewTgtTranslation = OutTargetGlobalPose[TgtParentIdx].GetLocation()
				+ SrcLocalVector;
			const FQuat NewTgtRotation = InSourceGlobalPose[SrcAttachIdx].GetRotation();
			const FVector NewTgtScale = OutTargetGlobalPose[TgtAttachIdx].GetScale3D();
			// Direct assignment — NOT SetGlobalTransformAndUpdateChildren. On some skeletons
			// the attach bone parents the hand/finger bones; propagating here would corrupt
			// the IK-solved hand position since nothing runs after RunAfterParent.
			OutTargetGlobalPose[TgtAttachIdx] = FTransform(NewTgtRotation, NewTgtTranslation, NewTgtScale);
		};

		const FRetargetSkeleton& SourceSkeleton = InProcessor.GetSkeleton(ERetargetSourceOrTarget::Source);
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::None || Pair.WeaponMode == EWeaponMode::Glider)
			{
				continue;
			}
			const auto& C = CachedPairBones[PairIdx];

			// Primary weapon re-pin
			const bool bPinA = Pair.bPinAttachBone;
			if (bPinA)
			{
				RePinAttachBone(C.SrcAttachIdx, C.TgtAttachIdx, C.SrcParentIdx, C.TgtParentIdx);
			}

			// Secondary weapon re-pin (DualWield only)
			if (Pair.WeaponMode == EWeaponMode::DualWield && Pair.bPinAttachBoneB)
			{
				const int32 SrcParentB = (C.SrcAttachIdxB != INDEX_NONE) ? SourceSkeleton.ParentIndices[C.SrcAttachIdxB] : INDEX_NONE;
				const int32 TgtParentB = (C.TgtAttachIdxB != INDEX_NONE) ? InProcessor.GetTargetSkeleton().ParentIndices[C.TgtAttachIdxB] : INDEX_NONE;
				RePinAttachBone(C.SrcAttachIdxB, C.TgtAttachIdxB, SrcParentB, TgtParentB);
			}
		}

	// --- Glider: restore pinned position from Run() ---
	// The attach bone is a child of the hand bone. IK solving the hand displaces
	// the glider as a child. Restore the Run()-time centered pin position.
	// Intersection is disabled for Glider effectors, so hands won't be pushed off handles.
	{
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode != EWeaponMode::Glider || !Pair.bPinAttachBone)
			{
				continue;
			}
			const int32 TgtAttachIdx = CachedPairBones[PairIdx].TgtAttachIdx;
			if (TgtAttachIdx == INDEX_NONE)
			{
				continue;
			}
			FTransform& GliderTfm = OutTargetGlobalPose[TgtAttachIdx];
			GliderTfm.SetLocation(CachedPairBones[PairIdx].CachedGliderPinPos);
			GliderTfm.SetRotation(CachedPairBones[PairIdx].CachedGliderPinRot);
		}
	}

	// --- Weapon position from IK-solved hands (.bak131.4) ---
	// Run() step 6b cached scaled hand→weapon offsets. Re-pin already placed the weapon
	// at its FK position. Now recompute weapon position from where IK actually put the hands.
	// weapon = hand - offset, average both hands.
	{
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode != EWeaponMode::TwoHanded)
				continue;
			if (!CachedWeaponScale.IsValidIndex(PairIdx) || !CachedWeaponScale[PairIdx].bActive)
				continue;
			const auto& C = CachedPairBones[PairIdx];
			if (C.TgtAttachIdx == INDEX_NONE)
				continue;

			const int32 TgtIdxA = EffectorBoneIndices[Pair.EffectorA].Value;
			const int32 TgtIdxB = EffectorBoneIndices[Pair.EffectorB].Value;
			if (TgtIdxA == INDEX_NONE || TgtIdxB == INDEX_NONE)
				continue;

			// Where IK actually placed the hands
			const FVector HandA = OutTargetGlobalPose[TgtIdxA].GetLocation();
			const FVector HandB = OutTargetGlobalPose[TgtIdxB].GetLocation();

			// Each hand implies a weapon position: weapon = hand - scaledOffset
			const FVector WeaponFromA = HandA - CachedWeaponScale[PairIdx].OffsetA;
			const FVector WeaponFromB = HandB - CachedWeaponScale[PairIdx].OffsetB;
			const FVector NewWeaponPos = (WeaponFromA + WeaponFromB) * 0.5;

			OutTargetGlobalPose[C.TgtAttachIdx].SetLocation(NewWeaponPos);
		}
	}

	// --- AimAxis: rotate attach bone to match aim correction (post-IK) ---
	// The AimCorrection was computed in Run() to rotate the hand-to-hand vector.
	// Now apply the same rotation to the weapon bone so the mesh visually aims at the target.
	// TwoHanded only (DualWield weapons aim independently via animation).
	{
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			if (!AimCorrectionQuats.IsValidIndex(PairIdx))
			{
				continue;
			}
			const FQuat& AimCorr = AimCorrectionQuats[PairIdx];
			if (AimCorr.Equals(FQuat::Identity))
			{
				continue;
			}
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::None || Pair.WeaponMode == EWeaponMode::DualWield || Pair.WeaponMode == EWeaponMode::Glider)
			{
				continue;
			}
			const int32 TgtAttachIdx = CachedPairBones[PairIdx].TgtAttachIdx;
			if (TgtAttachIdx == INDEX_NONE)
			{
				continue;
			}
			FTransform TgtGlobal = OutTargetGlobalPose[TgtAttachIdx];
			TgtGlobal.SetRotation(AimCorr * TgtGlobal.GetRotation());
			TgtGlobal.NormalizeRotation();
			// Direct assignment — same rationale as re-pin.
			OutTargetGlobalPose[TgtAttachIdx] = TgtGlobal;
		}
	}

	// --- Finger landmark registration (.bak131.4, DualWield fix .bak133) ---
	// Micro-nudge weapon so fingertip landmarks match source weapon-local contact positions.
	// TwoHanded: main hand at full weight, off-hand at OffHandRegistrationScale, single weapon.
	// DualWield: each side independently nudges its own weapon at full weight.
	{
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || !Pair.bEnableFingerRegistration)
				continue;
			if (Pair.WeaponMode == EWeaponMode::None || Pair.WeaponMode == EWeaponMode::Glider)
				continue;
			if (!PairLandmarkSides.IsValidIndex(PairIdx))
				continue;
			const auto& C = CachedPairBones[PairIdx];
			if (C.TgtAttachIdx == INDEX_NONE || C.SrcAttachIdx == INDEX_NONE)
				continue;
			const FPairSideLandmarks& Sides = PairLandmarkSides[PairIdx];
			if (Sides.SideA.IsEmpty() && Sides.SideB.IsEmpty())
				continue;

			// Accumulate per-side nudge: weapon shift needed for finger contact to match source.
			// Weapon transforms are parameters so DualWield can pass each weapon independently.
			auto AccumulateSide = [&](const TArray<int32, TInlineAllocator<4>>& LmkIndices,
				const FVector& SrcWpnPos, const FQuat& SrcWpnRot,
				const FVector& TgtWpnPos, const FQuat& TgtWpnRot,
				double WpnScale,
				FVector& OutNudge, double& OutWeight)
			{
				const double SafeScale = FMath::Max(WpnScale, 0.01);
				for (const int32 LmkIdx : LmkIndices)
				{
					const FProximityLandmark& Lmk = Settings.Landmarks[LmkIdx];
					if (!Lmk.bEnabled) continue;
					const auto& BoneIdx = LandmarkBoneIndices[LmkIdx];
					if (BoneIdx.Key == INDEX_NONE || BoneIdx.Value == INDEX_NONE) continue;

					// Source finger position in weapon-local space (UVW)
					const FVector SrcFingerPos = InSourceGlobalPose[BoneIdx.Key].GetLocation();
					const FVector SrcLocal = SrcWpnRot.UnrotateVector(SrcFingerPos - SrcWpnPos);

					// Where finger SHOULD be on target weapon (weapon-local scaled -> world)
					const FVector DesiredFingerPos = TgtWpnPos
						+ TgtWpnRot.RotateVector(SrcLocal * SafeScale);

					// Where finger IS (post-IK)
					const FVector ActualFingerPos = OutTargetGlobalPose[BoneIdx.Value].GetLocation();

					// Error: move weapon this much so contact point meets finger
					const FVector Error = ActualFingerPos - DesiredFingerPos;
					const double W = Lmk.Weight;
					OutNudge += Error * W;
					OutWeight += W;
				}
			};

			// Helper: apply weighted nudge to a weapon bone
			auto ApplyNudge = [&](int32 TgtBoneIdx, const FVector& TgtWpnPos,
				const FVector& Nudge, double Weight, double RegWeight)
			{
				if (Weight < UE_KINDA_SMALL_NUMBER) return;
				const FVector Avg = Nudge / Weight;
				if (!Avg.IsNearlyZero())
				{
					OutTargetGlobalPose[TgtBoneIdx].SetLocation(
						TgtWpnPos + Avg * RegWeight);
				}
			};

			if (Pair.WeaponMode == EWeaponMode::DualWield)
			{
				// DualWield: each side independently nudges its own weapon at full weight.
				// SideA = landmarks under EffectorA's chain, SideB under EffectorB's.
				// bSideAHoldsWeaponA cached in Initialize() via IsDescendantOfTarget.
				const auto& SideForWpnA = C.bSideAHoldsWeaponA ? Sides.SideA : Sides.SideB;
				const auto& SideForWpnB = C.bSideAHoldsWeaponA ? Sides.SideB : Sides.SideA;

				const FVector SrcPosA = InSourceGlobalPose[C.SrcAttachIdx].GetLocation();
				const FQuat  SrcRotA = InSourceGlobalPose[C.SrcAttachIdx].GetRotation();
				const FVector TgtPosA = OutTargetGlobalPose[C.TgtAttachIdx].GetLocation();
				const FQuat  TgtRotA = OutTargetGlobalPose[C.TgtAttachIdx].GetRotation();

				FVector NudgeA = FVector::ZeroVector;
				double WeightA = 0.0;
				AccumulateSide(SideForWpnA, SrcPosA, SrcRotA, TgtPosA, TgtRotA,
					Pair.WeaponScale, NudgeA, WeightA);
				ApplyNudge(C.TgtAttachIdx, TgtPosA, NudgeA, WeightA,
					Pair.FingerRegistrationWeight);

				if (C.TgtAttachIdxB != INDEX_NONE && C.SrcAttachIdxB != INDEX_NONE)
				{
					const FVector SrcPosB = InSourceGlobalPose[C.SrcAttachIdxB].GetLocation();
					const FQuat  SrcRotB = InSourceGlobalPose[C.SrcAttachIdxB].GetRotation();
					const FVector TgtPosB = OutTargetGlobalPose[C.TgtAttachIdxB].GetLocation();
					const FQuat  TgtRotB = OutTargetGlobalPose[C.TgtAttachIdxB].GetRotation();

					FVector NudgeB = FVector::ZeroVector;
					double WeightB = 0.0;
					AccumulateSide(SideForWpnB, SrcPosB, SrcRotB, TgtPosB, TgtRotB,
						Pair.WeaponScaleB, NudgeB, WeightB);
					ApplyNudge(C.TgtAttachIdxB, TgtPosB, NudgeB, WeightB,
						Pair.FingerRegistrationWeight);
				}
			}
			else
			{
				// TwoHanded: both sides merge into single weapon nudge.
				// Main hand at full weight, off-hand at OffHandRegistrationScale.
				const FVector TgtWeaponPos = OutTargetGlobalPose[C.TgtAttachIdx].GetLocation();
				const FQuat SrcWeaponRot = InSourceGlobalPose[C.SrcAttachIdx].GetRotation();
				const FQuat TgtWeaponRot = OutTargetGlobalPose[C.TgtAttachIdx].GetRotation();
				const FVector SrcWeaponPos = InSourceGlobalPose[C.SrcAttachIdx].GetLocation();

				FVector MainNudge = FVector::ZeroVector, OffNudge = FVector::ZeroVector;
				double MainWeight = 0.0, OffWeight = 0.0;

				const bool bMainIsA = (C.MainEffIdx == 0);
				AccumulateSide(bMainIsA ? Sides.SideA : Sides.SideB,
					SrcWeaponPos, SrcWeaponRot, TgtWeaponPos, TgtWeaponRot,
					Pair.WeaponScale, MainNudge, MainWeight);
				AccumulateSide(bMainIsA ? Sides.SideB : Sides.SideA,
					SrcWeaponPos, SrcWeaponRot, TgtWeaponPos, TgtWeaponRot,
					Pair.WeaponScale, OffNudge, OffWeight);

				// Weighted average prevents double-correction when both hands agree.
				const double OffScale = Pair.OffHandRegistrationScale;
				FVector FinalNudge = FVector::ZeroVector;
				double TotalBlendWeight = 0.0;
				if (MainWeight > UE_KINDA_SMALL_NUMBER)
				{
					FinalNudge += (MainNudge / MainWeight);
					TotalBlendWeight += 1.0;
				}
				if (OffWeight > UE_KINDA_SMALL_NUMBER && OffScale > UE_KINDA_SMALL_NUMBER)
				{
					FinalNudge += (OffNudge / OffWeight) * OffScale;
					TotalBlendWeight += OffScale;
				}
				if (TotalBlendWeight > UE_KINDA_SMALL_NUMBER)
					FinalNudge /= TotalBlendWeight;

				if (!FinalNudge.IsNearlyZero())
				{
					OutTargetGlobalPose[C.TgtAttachIdx].SetLocation(
						TgtWeaponPos + FinalNudge * Pair.FingerRegistrationWeight);
				}
			}
		}
	}

	// --- Weapon bone scaling (post-IK): scale attach bone so weapon mesh renders at correct size ---
	{
		const FTargetSkeleton& TargetSkeleton = InProcessor.GetTargetSkeleton();

		// Helper: apply weapon scale to a single attach bone.
		// Uses SetGlobalTransformAndUpdateChildren so the entire subtree gets
		// consistent globals — prevents stale child transforms from producing
		// compensating scales that break socket inheritance in the output pipeline.
		auto ScaleAttachBone = [&](int32 TgtAttachIdx, int32 TgtParentIdx, double SafeScale, const FProximityEffectorPair& Pair)
		{
			if (TgtAttachIdx == INDEX_NONE)
			{
				return;
			}
			if (FMath::IsNearlyEqual(SafeScale, 1.0))
			{
				return;
			}
			FTransform TgtGlobal = OutTargetGlobalPose[TgtAttachIdx];
			TgtGlobal.SetScale3D(TgtGlobal.GetScale3D() * SafeScale);
			TargetSkeleton.SetGlobalTransformAndUpdateChildren(TgtAttachIdx, TgtGlobal, OutTargetGlobalPose);
		};

		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::None)
			{
				continue;
			}
			const auto& C = CachedPairBones[PairIdx];
			const double PairSafeScale = FMath::Max(Pair.WeaponScale, 0.0);

			if (Pair.WeaponMode == EWeaponMode::Glider)
			{
				// Glider: set scale directly — don't propagate to character skeleton children.
				// The attach bone may be an ancestor of the hand chain (e.g. spine socket);
				// propagating would double-scale the IK-solved hand positions.
				if (C.TgtAttachIdx != INDEX_NONE && !FMath::IsNearlyEqual(PairSafeScale, 1.0))
				{
					OutTargetGlobalPose[C.TgtAttachIdx].SetScale3D(
						OutTargetGlobalPose[C.TgtAttachIdx].GetScale3D() * PairSafeScale);
				}
			}
			else
			{
				// Weapons: propagate scale to subtree for consistent socket inheritance.
				ScaleAttachBone(C.TgtAttachIdx, C.TgtParentIdx, PairSafeScale, Pair);
			}

			// Secondary weapon scale (DualWield only)
			if (Pair.WeaponMode == EWeaponMode::DualWield)
			{
				const int32 TgtParentB = (C.TgtAttachIdxB != INDEX_NONE) ? InProcessor.GetTargetSkeleton().ParentIndices[C.TgtAttachIdxB] : INDEX_NONE;
				ScaleAttachBone(C.TgtAttachIdxB, TgtParentB, FMath::Max(Pair.WeaponScaleB, 0.0), Pair);
			}
		}
	}

	// --- GliderMeshOffset: shift just the glider bone (hands stay in place) ---
	// GliderOffset is applied pre-IK in Run() pin pre-pass — cascades through
	// volume-frame grip so IK solver naturally reaches offset hand positions.
	{
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode != EWeaponMode::Glider)
			{
				continue;
			}
			if (Pair.GliderMeshOffset.IsNearlyZero())
			{
				continue;
			}
			const int32 TgtAttachIdx = CachedPairBones[PairIdx].TgtAttachIdx;
			if (TgtAttachIdx == INDEX_NONE)
			{
				continue;
			}
			const FVector MeshWorldOffset = OutTargetGlobalPose[TgtAttachIdx].GetRotation().RotateVector(Pair.GliderMeshOffset);
			OutTargetGlobalPose[TgtAttachIdx].SetLocation(
				OutTargetGlobalPose[TgtAttachIdx].GetLocation() + MeshWorldOffset);
		}
	}
	} // bEnableEffectorPairs (RunAfterParent)

	// --- Re-stage target volume debug data from final pose (post-IK + pole rotation) ---
	// The initial staging in Run() uses pre-IK bone transforms. After IK solve and pole
	// rotation, arm/leg bones have moved — update target volumes to match.
#if WITH_EDITOR
	{
		FScopeLock Lock(&DebugDataMutex);

		auto DecomposeVolumeDebug = [](FProximityDebugVolume& Out, const FTransform& BoneTfm,
			const FRetargetVolumeShape& Shape, ERetargetVolumeShapeType ShapeType)
		{
			const FQuat VolumeRot = BoneTfm.GetRotation() * FQuat(Shape.LocalRotationOffset);
			Out.Center = BoneTfm.TransformPosition(Shape.LocalCenterOffset);
			Out.AxisX = VolumeRot.GetAxisX();
			Out.AxisY = VolumeRot.GetAxisY();
			Out.AxisZ = VolumeRot.GetAxisZ();
			Out.HalfExtents = Shape.HalfExtents + FVector(Shape.Padding);
			Out.ShapeType = ShapeType;
			Out.bValid = true;
		};

		for (int32 i = 0; i < Settings.Effectors.Num(); ++i)
		{
			const int32 TgtIdx = EffectorBoneIndices[i].Value;
			if (TgtIdx != INDEX_NONE && DebugDrawInfo.EffectorTargetVolumes.IsValidIndex(i))
			{
				DecomposeVolumeDebug(DebugDrawInfo.EffectorTargetVolumes[i], OutTargetGlobalPose[TgtIdx],
					Settings.Effectors[i].TargetVolume, Settings.Effectors[i].ShapeType);
			}
			// Resolved volume: final post-IK bone transform (position + rotation reflect actual solve result)
			if (TgtIdx != INDEX_NONE && DebugDrawInfo.EffectorResolvedVolumes.IsValidIndex(i))
			{
				DecomposeVolumeDebug(DebugDrawInfo.EffectorResolvedVolumes[i], OutTargetGlobalPose[TgtIdx],
					Settings.Effectors[i].TargetVolume, Settings.Effectors[i].ShapeType);
			}
		}
		for (int32 i = 0; i < Settings.TrackingVolumes.Num(); ++i)
		{
			const int32 TgtIdx = TrackingVolumeBoneIndices[i].Value;
			if (TgtIdx != INDEX_NONE && DebugDrawInfo.TrackingTargetVolumes.IsValidIndex(i))
			{
				DecomposeVolumeDebug(DebugDrawInfo.TrackingTargetVolumes[i], OutTargetGlobalPose[TgtIdx],
					Settings.TrackingVolumes[i].TargetVolume, Settings.TrackingVolumes[i].ShapeType);
			}
		}

		// Re-stage landmark target positions from final post-IK pose
		if (Settings.bEnableLandmarks)
		{
			for (int32 i = 0; i < Settings.Landmarks.Num(); ++i)
			{
				const int32 TgtIdx = LandmarkBoneIndices[i].Value;
				if (TgtIdx != INDEX_NONE && DebugDrawInfo.Landmarks.IsValidIndex(i))
				{
					const FProximityLandmark& Lmk = Settings.Landmarks[i];
					const FVector ResolvedOffset = Lmk.TargetLocalOffset.IsZero()
						? AutoLandmarkTargetOffsets[i] : Lmk.TargetLocalOffset;
					DebugDrawInfo.Landmarks[i].TargetWorldPos =
						OutTargetGlobalPose[TgtIdx].TransformPosition(ResolvedOffset);
				}
			}
		}
	}
#endif

	// --- Weapon volume debug staging (post-IK, so position matches final weapon pose) ---
#if WITH_EDITOR
	if (Settings.bEnableEffectorPairs)
	{
		const FTargetSkeleton& TgtSkel = InProcessor.GetTargetSkeleton();
		FScopeLock Lock(&DebugDataMutex);
		for (int32 PairIdx = 0; PairIdx < Settings.EffectorPairs.Num(); ++PairIdx)
		{
			const FProximityEffectorPair& Pair = Settings.EffectorPairs[PairIdx];
			if (!DebugDrawInfo.PairConstraints.IsValidIndex(PairIdx))
			{
				continue;
			}
			auto& D = DebugDrawInfo.PairConstraints[PairIdx];
			if (!Pair.bEnabled || Pair.WeaponMode == EWeaponMode::None || !Pair.bEnableWeaponVolume)
			{
				D.WeaponVolExtents = FVector::ZeroVector;  // ensures no stale draw
				continue;
			}
			const int32 TgtAttachIdx = CachedPairBones[PairIdx].TgtAttachIdx;
			if (TgtAttachIdx == INDEX_NONE)
			{
				D.WeaponVolExtents = FVector::ZeroVector;
				continue;
			}
			const FTransform TgtSocketTfm = CachedPairBones[PairIdx].TgtSocketOffset * OutTargetGlobalPose[TgtAttachIdx];
			const FQuat SocketRot = TgtSocketTfm.GetRotation();
			const double SafeWS = FMath::Max(Pair.WeaponScale, 0.0);
			D.WeaponVolCenter = TgtSocketTfm.GetLocation() + SocketRot.RotateVector(Pair.WeaponBoundsOrigin * SafeWS);
			const double PaddingCm = FMath::Max(Pair.WeaponVolumePadding, 0.0);
			FVector PaddedExt = Pair.WeaponBoundsExtent * SafeWS + FVector(PaddingCm);
			D.WeaponVolExtents = PaddedExt;
			D.WeaponVolAxisX = SocketRot.GetAxisX();
			D.WeaponVolAxisY = SocketRot.GetAxisY();
			D.WeaponVolAxisZ = SocketRot.GetAxisZ();
			D.WeaponVolShape = Pair.WeaponVolumeShape;
			// bWeaponVolumeActive and WeaponPushDelta are set by the intersection pass in Run();
			// if intersection check is off, they remain at default (inactive, zero push).
		}
	}
#endif

	// --- Post-IK diagnostic: actual bone positions after IK solve + all RunAfterParent corrections ---
	// Compares against "Final" log from Run() to reveal IK solver achievement gap.
	if (bDoLog)
	{
		for (int32 EffIdx = 0; EffIdx < Settings.Effectors.Num(); ++EffIdx)
		{
			const int32 SrcBoneIdx = EffectorBoneIndices[EffIdx].Key;
			const int32 TgtBoneIdx = EffectorBoneIndices[EffIdx].Value;
			if (TgtBoneIdx == INDEX_NONE) continue;

			const FVector TgtBonePos = OutTargetGlobalPose[TgtBoneIdx].GetLocation();
			const double SrcZ = (SrcBoneIdx != INDEX_NONE)
				? InSourceGlobalPose[SrcBoneIdx].GetLocation().Z : 0.0;

			// PostIK: V = actual target bone pos (post-IK solver, post-pole, post-repin)
			// S1 = source bone Z (ground truth)
			// Compare PostIK.Z vs "Final" Z to find IK solver error
			LogV(TEXT("Eff"), EffIdx, TEXT("PostIK"), TgtBonePos, SrcZ);
		}
	}

	// --- Single flush: write accumulated Run() + RunAfterParent() log to file ---
	if (bDoLog && !DiagLogBuffer.IsEmpty())
	{
		FFileHelper::SaveStringToFile(DiagLogBuffer, DiagLogPath,
			FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
		++DiagFrameCounter;
	}
}

// ---------------------------------------------------------------------------
// Debug draw
// ---------------------------------------------------------------------------

#if WITH_EDITOR
FCriticalSection FIKRetargetProximityIKOp::DebugDataMutex;

void FIKRetargetProximityIKOp::DrawOrientedVolume(
	FPrimitiveDrawInterface* InPDI,
	const FVector& InCenter,
	const FVector& InAxisX, const FVector& InAxisY, const FVector& InAxisZ,
	const FVector& InHalfExtents,
	ERetargetVolumeShapeType InShapeType,
	const FLinearColor& InColor,
	uint8 InDepthPriority,
	float InThickness)
{
	constexpr int32 NumSegments = 32;
	constexpr double AngleStep = 2.0 * PI / NumSegments;
	constexpr int32 HalfSegments = NumSegments / 2;
	constexpr double HalfAngleStep = PI / HalfSegments;

	// Draws a full elliptic ring centered at RingCenter in the plane spanned by A and B
	auto DrawEllipseRingAt = [&](const FVector& RingCenter, const FVector& InA, double InRadiusA, const FVector& InB, double InRadiusB)
	{
		FVector Prev = RingCenter + InA * InRadiusA;
		for (int32 i = 1; i <= NumSegments; ++i)
		{
			const double Angle = i * AngleStep;
			const FVector Curr = RingCenter + InA * (InRadiusA * FMath::Cos(Angle)) + InB * (InRadiusB * FMath::Sin(Angle));
			InPDI->DrawLine(Prev, Curr, InColor, InDepthPriority, InThickness);
			Prev = Curr;
		}
	};

	// Draws a half-ring (hemisphere profile) from 0 to PI in the plane of AxisAlong × AxisLateral
	// AxisAlong points outward (away from center), AxisLateral is perpendicular
	auto DrawHalfRing = [&](const FVector& ArcCenter, const FVector& AxisAlong, const FVector& AxisLateral, double Radius)
	{
		FVector Prev = ArcCenter + AxisLateral * Radius;
		for (int32 i = 1; i <= HalfSegments; ++i)
		{
			const double Angle = i * HalfAngleStep;
			const FVector Curr = ArcCenter + AxisLateral * (Radius * FMath::Cos(Angle)) + AxisAlong * (Radius * FMath::Sin(Angle));
			InPDI->DrawLine(Prev, Curr, InColor, InDepthPriority, InThickness);
			Prev = Curr;
		}
	};

	// 4 connecting lines between two cap centers at ±AxisY*Radius, ±AxisZ*Radius
	auto DrawConnectingLines = [&](const FVector& CapA, const FVector& CapB, double Radius)
	{
		const FVector Offsets[4] = {
			InAxisY * Radius,
			-InAxisY * Radius,
			InAxisZ * Radius,
			-InAxisZ * Radius,
		};
		for (const FVector& Off : Offsets)
		{
			InPDI->DrawLine(CapA + Off, CapB + Off, InColor, InDepthPriority, InThickness);
		}
	};

	// Half-ellipse arc: draws from -InA*RadiusA through +InB*RadiusB to +InA*RadiusA (the dome profile)
	auto DrawHalfEllipseRing = [&](const FVector& ArcCenter, const FVector& InA, double InRadiusA,
		const FVector& InB, double InRadiusB)
	{
		FVector Prev = ArcCenter - InA * InRadiusA; // start at -A (equator edge)
		for (int32 i = 1; i <= HalfSegments; ++i)
		{
			const double Angle = -PI * 0.5 + i * HalfAngleStep; // -PI/2 to +PI/2
			const FVector Curr = ArcCenter + InA * (InRadiusA * FMath::Sin(Angle)) + InB * (InRadiusB * FMath::Cos(Angle));
			InPDI->DrawLine(Prev, Curr, InColor, InDepthPriority, InThickness);
			Prev = Curr;
		}
	};

	if (InShapeType == ERetargetVolumeShapeType::HalfEllipsoid)
	{
		// Full equator ring (flat face outline) in XY plane
		DrawEllipseRingAt(InCenter, InAxisX, InHalfExtents.X, InAxisY, InHalfExtents.Y);
		// Dome half-arcs in XZ and YZ planes (dome faces +Z)
		DrawHalfEllipseRing(InCenter, InAxisX, InHalfExtents.X, InAxisZ, InHalfExtents.Z);
		DrawHalfEllipseRing(InCenter, InAxisY, InHalfExtents.Y, InAxisZ, InHalfExtents.Z);
	}
	else if (InShapeType == ERetargetVolumeShapeType::Ellipsoid)
	{
		DrawEllipseRingAt(InCenter, InAxisX, InHalfExtents.X, InAxisY, InHalfExtents.Y);
		DrawEllipseRingAt(InCenter, InAxisX, InHalfExtents.X, InAxisZ, InHalfExtents.Z);
		DrawEllipseRingAt(InCenter, InAxisY, InHalfExtents.Y, InAxisZ, InHalfExtents.Z);
	}
	else if (InShapeType == ERetargetVolumeShapeType::Capsule)
	{
		const double HalfLen = InHalfExtents.X;
		const double Radius = InHalfExtents.Y;
		const FVector CapA = InCenter + InAxisX * HalfLen;   // +X cap
		const FVector CapB = InCenter - InAxisX * HalfLen;   // -X cap

		// Circles at each cap
		DrawEllipseRingAt(CapA, InAxisY, Radius, InAxisZ, Radius);
		DrawEllipseRingAt(CapB, InAxisY, Radius, InAxisZ, Radius);
		// Connecting lines
		DrawConnectingLines(CapA, CapB, Radius);
		// Hemisphere arcs at +X cap (outward = +X)
		DrawHalfRing(CapA, InAxisX, InAxisY, Radius);
		DrawHalfRing(CapA, InAxisX, InAxisZ, Radius);
		// Hemisphere arcs at -X cap (outward = -X)
		DrawHalfRing(CapB, -InAxisX, InAxisY, Radius);
		DrawHalfRing(CapB, -InAxisX, InAxisZ, Radius);
	}
	else if (InShapeType == ERetargetVolumeShapeType::Sphere)
	{
		const double Radius = FMath::Max3(InHalfExtents.X, InHalfExtents.Y, InHalfExtents.Z);
		DrawEllipseRingAt(InCenter, InAxisX, Radius, InAxisY, Radius);
		DrawEllipseRingAt(InCenter, InAxisX, Radius, InAxisZ, Radius);
		DrawEllipseRingAt(InCenter, InAxisY, Radius, InAxisZ, Radius);
	}
	else if (InShapeType == ERetargetVolumeShapeType::Cylinder)
	{
		const double HalfH = InHalfExtents.X;
		const double Radius = InHalfExtents.Y;
		const FVector CapA = InCenter + InAxisX * HalfH;
		const FVector CapB = InCenter - InAxisX * HalfH;

		DrawEllipseRingAt(CapA, InAxisY, Radius, InAxisZ, Radius);
		DrawEllipseRingAt(CapB, InAxisY, Radius, InAxisZ, Radius);
		DrawConnectingLines(CapA, CapB, Radius);
	}
	else // Box (default)
	{
		DrawOrientedWireBox(InPDI, InCenter, InAxisX, InAxisY, InAxisZ,
			InHalfExtents, InColor, InDepthPriority, InThickness);
	}
}

void FIKRetargetProximityIKOp::DebugDraw(
	FPrimitiveDrawInterface* InPDI,
	const FTransform& InSourceTransform,
	const FTransform& InComponentTransform,
	const double InComponentScale,
	const FIKRetargetDebugDrawState& InEditorState) const
{
	FScopeLock Lock(&DebugDataMutex);
	if (!DebugDrawInfo.bValid)
	{
		return;
	}

	const float Thickness = static_cast<float>(Settings.DebugDrawThickness);
	const float MarkerSize = static_cast<float>(Settings.DebugDrawSize * InComponentScale);

	// Helper: draw a pre-decomposed volume, transforming from component-space to world-space
	auto DrawDebugVolume = [&](const FProximityDebugVolume& Vol, const FTransform& SpaceTransform, const FLinearColor& Color)
	{
		if (!Vol.bValid)
		{
			return;
		}
		const FVector WorldCenter = SpaceTransform.TransformPosition(Vol.Center);
		const FVector WorldAxisX = SpaceTransform.TransformVectorNoScale(Vol.AxisX);
		const FVector WorldAxisY = SpaceTransform.TransformVectorNoScale(Vol.AxisY);
		const FVector WorldAxisZ = SpaceTransform.TransformVectorNoScale(Vol.AxisZ);
		DrawOrientedVolume(InPDI, WorldCenter, WorldAxisX, WorldAxisY, WorldAxisZ,
			Vol.HalfExtents, Vol.ShapeType, Color, SDPG_Foreground, Thickness);
	};

	// Colors matching PelvisVolumeOp convention
	const FLinearColor SourceColor       = FLinearColor::Green;                       // green for source volumes
	const FLinearColor TrackingColor     = FLinearColor(0.0f, 0.8f, 0.8f);           // cyan for target tracking volumes
	const FLinearColor InactiveColor     = FLinearColor(0.5f, 0.5f, 0.5f, 0.4f);     // gray for disabled

	// Category-specific effector colors: Tactile=warm, Grounded=cool earthy, Structural=purple
	auto GetEffectorColor = [&](int32 EffIdx, bool bResolved) -> FLinearColor
	{
		if (!Settings.Effectors.IsValidIndex(EffIdx))
		{
			return InactiveColor;
		}
		switch (Settings.Effectors[EffIdx].Category)
		{
		case EEffectorCategory::Grounded:
			return bResolved ? FLinearColor(0.5f, 1.0f, 0.3f) : FLinearColor(0.0f, 0.75f, 0.55f);
		case EEffectorCategory::Structural:
			return bResolved ? FLinearColor(0.75f, 0.6f, 1.0f) : FLinearColor(0.65f, 0.3f, 0.9f);
		default: // Tactile
			return bResolved ? FLinearColor::Yellow : FLinearColor(1.0f, 0.5f, 0.0f);
		}
	};

	// --- Source effector volumes (visible when effector volumes OR resolved volumes are on) ---
	if (Settings.bDebugDrawEffectorVolumes || Settings.bDebugDrawResolvedVolumes)
	{
		for (int32 i = 0; i < DebugDrawInfo.EffectorSourceVolumes.Num(); ++i)
		{
			const bool bEnabled = Settings.Effectors.IsValidIndex(i) && Settings.Effectors[i].bEnabled;
			DrawDebugVolume(DebugDrawInfo.EffectorSourceVolumes[i], InSourceTransform,
				bEnabled ? SourceColor : InactiveColor);
		}
	}

	// --- Target effector volumes ---
	if (Settings.bDebugDrawEffectorVolumes)
	{
		for (int32 i = 0; i < DebugDrawInfo.EffectorTargetVolumes.Num(); ++i)
		{
			const bool bEnabled = Settings.Effectors.IsValidIndex(i) && Settings.Effectors[i].bEnabled;
			DrawDebugVolume(DebugDrawInfo.EffectorTargetVolumes[i], InComponentTransform,
				bEnabled ? GetEffectorColor(i, false) : InactiveColor);
		}
	}

	// --- Resolved effector volumes (target volume shape at corrected goal position) ---
	if (Settings.bDebugDrawResolvedVolumes)
	{
		for (int32 i = 0; i < DebugDrawInfo.EffectorResolvedVolumes.Num(); ++i)
		{
			const bool bEnabled = Settings.Effectors.IsValidIndex(i) && Settings.Effectors[i].bEnabled;
			DrawDebugVolume(DebugDrawInfo.EffectorResolvedVolumes[i], InComponentTransform,
				bEnabled ? GetEffectorColor(i, true) : InactiveColor);
		}
	}

	// --- Tracking volumes (source + target) ---
	if (Settings.bDebugDrawTrackingVolumes)
	{
		for (int32 i = 0; i < DebugDrawInfo.TrackingSourceVolumes.Num(); ++i)
		{
			const bool bEnabled = Settings.TrackingVolumes.IsValidIndex(i) && Settings.TrackingVolumes[i].bEnabled;
			DrawDebugVolume(DebugDrawInfo.TrackingSourceVolumes[i], InSourceTransform,
				bEnabled ? SourceColor : InactiveColor);
		}
		for (int32 i = 0; i < DebugDrawInfo.TrackingTargetVolumes.Num(); ++i)
		{
			const bool bEnabled = Settings.TrackingVolumes.IsValidIndex(i) && Settings.TrackingVolumes[i].bEnabled;
			DrawDebugVolume(DebugDrawInfo.TrackingTargetVolumes[i], InComponentTransform,
				bEnabled ? TrackingColor : InactiveColor);
		}
	}

	// --- Draw per-pair correction info ---
	const bool bDrawAny = Settings.bDebugDrawCorrections || Settings.bDebugDrawConnections;
	if (bDrawAny)
	{
		const FLinearColor ConnectionColor = FLinearColor(0.4f, 0.4f, 0.4f);   // gray

		for (const FProximityDebugPairInfo& D : DebugDrawInfo.Pairs)
		{
			if (!D.bActive)
			{
				continue;
			}

			const FVector WorldEffector = InComponentTransform.TransformPosition(D.OriginalGoalPos);
			const FVector WorldCorrected = InComponentTransform.TransformPosition(D.CorrectedGoalPos);

			// --- Correction arrows (before/after, weight-colored) ---
			if (Settings.bDebugDrawCorrections)
			{
				const float NormalizedWeight = static_cast<float>(FMath::Clamp(D.DistanceWeight, 0.0, 1.0));
				const FLinearColor CorrectionColor = FLinearColor::LerpUsingHSV(
					FLinearColor::Green, FLinearColor::Red, NormalizedWeight);

				if (!WorldEffector.Equals(WorldCorrected, 0.01))
				{
					InPDI->DrawLine(WorldEffector, WorldCorrected, CorrectionColor, SDPG_Foreground, Thickness * 2.0f);
				}

				DrawWireDiamond(InPDI, FTransform(WorldEffector).ToMatrixNoScale(), MarkerSize,
					FLinearColor::White, SDPG_Foreground, Thickness);
				DrawWireDiamond(InPDI, FTransform(WorldCorrected).ToMatrixNoScale(), MarkerSize,
					FLinearColor::Yellow, SDPG_Foreground, Thickness);
			}

			// --- Connection lines (corrected effector ↔ tracking volume) ---
			if (Settings.bDebugDrawConnections)
			{
				const FVector WorldVolume = InComponentTransform.TransformPosition(D.TgtVolumeBonePos);
				DrawDashedLine(InPDI, WorldCorrected, WorldVolume, ConnectionColor, 4.0, SDPG_Foreground);
			}

		}
	}

	// --- Effector pair constraints ---
	if (Settings.bEnableEffectorPairs && Settings.bDebugDrawEffectorPairs)
	{
		const FLinearColor PairInactiveColor = FLinearColor(0.4f, 0.4f, 0.4f, 0.5f);  // gray
		const FLinearColor PairActiveColor = FLinearColor(0.9f, 0.2f, 0.9f);           // magenta
		const FLinearColor SourcePairColor = FLinearColor(0.4f, 0.6f, 1.0f);           // light blue

		for (const FProximityDebugPairConstraintInfo& D : DebugDrawInfo.PairConstraints)
		{
			if (!D.bEnabled)
			{
				continue;
			}

			// Always draw: target A↔B connection line (color by activation)
			const FLinearColor LineColor = D.bActive
				? FLinearColor::LerpUsingHSV(PairInactiveColor, PairActiveColor, static_cast<float>(D.PairAlpha))
				: PairInactiveColor;
			const float LineThick = D.bActive ? Thickness * 3.0f : Thickness;

			const FVector WorldTgtA = InComponentTransform.TransformPosition(D.TargetPosA);
			const FVector WorldTgtB = InComponentTransform.TransformPosition(D.TargetPosB);
			InPDI->DrawLine(WorldTgtA, WorldTgtB, LineColor, SDPG_Foreground, LineThick);

			// Always draw: source A↔B line (light blue, via source transform)
			const FVector WorldSrcA = InSourceTransform.TransformPosition(D.SourcePosA);
			const FVector WorldSrcB = InSourceTransform.TransformPosition(D.SourcePosB);
			InPDI->DrawLine(WorldSrcA, WorldSrcB, SourcePairColor, SDPG_Foreground, Thickness);

			if (D.bActive && D.PairAlpha > UE_KINDA_SMALL_NUMBER)
			{
				// Desired position diamonds — where each effector would go
				const FVector WorldDesiredA = InComponentTransform.TransformPosition(D.DesiredPosA);
				const FVector WorldDesiredB = InComponentTransform.TransformPosition(D.DesiredPosB);

				// Size scaled by follow factor — bigger diamond = this effector follows more
				const float SizeA = MarkerSize * static_cast<float>(0.3 + 0.7 * D.FactorA);
				const float SizeB = MarkerSize * static_cast<float>(0.3 + 0.7 * D.FactorB);

				DrawWireDiamond(InPDI, FTransform(WorldDesiredA).ToMatrixNoScale(), SizeA,
					FLinearColor(0.8f, 0.4f, 1.0f), SDPG_Foreground, Thickness);  // purple-ish for A
				DrawWireDiamond(InPDI, FTransform(WorldDesiredB).ToMatrixNoScale(), SizeB,
					FLinearColor(1.0f, 0.4f, 0.8f), SDPG_Foreground, Thickness);  // pink-ish for B

				// Dashed lines from current to desired positions
				DrawDashedLine(InPDI, WorldTgtA, WorldDesiredA, FLinearColor(0.8f, 0.4f, 1.0f), 3.0, SDPG_Foreground);
				DrawDashedLine(InPDI, WorldTgtB, WorldDesiredB, FLinearColor(1.0f, 0.4f, 0.8f), 3.0, SDPG_Foreground);

				// Asymmetry indicator — arrow at midpoint toward follower
				const FVector Midpoint = (WorldTgtA + WorldTgtB) * 0.5;
				const double Asymmetry = D.FactorB - D.FactorA; // positive = B follows more
				if (FMath::Abs(Asymmetry) > 0.05)
				{
					const FVector Dir = (WorldTgtB - WorldTgtA).GetSafeNormal();
					const FVector ArrowEnd = Midpoint + Dir * (Asymmetry * MarkerSize * 2.0);
					InPDI->DrawLine(Midpoint, ArrowEnd, PairActiveColor, SDPG_Foreground, Thickness * 2.0f);
				}
			}

		}
	}

	// --- Weapon volumes (dedicated toggle for fitting weapon shapes) ---
	if (Settings.bEnableEffectorPairs && Settings.bDebugDrawWeaponVolumes)
	{
		for (const FProximityDebugPairConstraintInfo& D : DebugDrawInfo.PairConstraints)
		{
			if (!D.bEnabled || D.WeaponVolExtents.IsNearlyZero())
			{
				continue;
			}

			const FVector WorldVolCenter = InComponentTransform.TransformPosition(D.WeaponVolCenter);
			const FLinearColor VolColor = D.bWeaponVolumeActive
				? FLinearColor(1.0f, 0.3f, 0.1f)   // red-orange when pushing
				: FLinearColor(0.9f, 0.85f, 0.2f);  // yellow when idle (matches resolved)

			DrawOrientedVolume(InPDI, WorldVolCenter,
				InComponentTransform.TransformVectorNoScale(D.WeaponVolAxisX),
				InComponentTransform.TransformVectorNoScale(D.WeaponVolAxisY),
				InComponentTransform.TransformVectorNoScale(D.WeaponVolAxisZ),
				D.WeaponVolExtents * InComponentScale,
				D.WeaponVolShape,
				VolColor, SDPG_Foreground, Thickness);

			// Push arrow
			if (D.bWeaponVolumeActive)
			{
				const FVector WorldPush = InComponentTransform.TransformVector(D.WeaponPushDelta);
				InPDI->DrawLine(WorldVolCenter, WorldVolCenter + WorldPush,
					FLinearColor(1.0f, 0.5f, 0.0f), SDPG_Foreground, Thickness * 3.0f);
			}
		}
	}

	// --- Pole vector de-intersection ---
	if (Settings.bDebugDrawPoleVector)
	{
		const FLinearColor PoleNoIntersectColor = FLinearColor::Green;
		const FLinearColor PoleIntersectColor = FLinearColor::Red;
		const FLinearColor ChainAxisColor = FLinearColor(0.5f, 0.5f, 0.5f, 0.6f);
		const FLinearColor PushArrowColor = FLinearColor(1.0f, 0.6f, 0.0f);  // orange
		const FLinearColor ArcColor = FLinearColor(0.3f, 0.7f, 1.0f);        // light blue

		for (const FProximityDebugPoleInfo& D : DebugDrawInfo.PoleChains)
		{
			if (!D.bValid)
			{
				continue;
			}

			const FVector WorldSphere = InComponentTransform.TransformPosition(D.SphereCenter);
			const FVector WorldChainOrigin = InComponentTransform.TransformPosition(D.ChainOrigin);
			const FVector WorldChainEnd = InComponentTransform.TransformPosition(D.ChainEnd);
			const FLinearColor SphereColor = D.bIntersecting ? PoleIntersectColor : PoleNoIntersectColor;

			// Sphere wireframe at pole bone
			const FVector WorldAxis = InComponentTransform.TransformVectorNoScale(D.ChainAxis);
			const FVector WorldUp = FMath::Abs(WorldAxis | FVector::UpVector) > 0.99
				? FVector::ForwardVector
				: FVector::UpVector;
			const FVector RingX = FVector::CrossProduct(WorldAxis, WorldUp).GetSafeNormal();
			const FVector RingY = FVector::CrossProduct(WorldAxis, RingX);
			const float SphereR = static_cast<float>(D.SphereRadius);

			DrawCircle(InPDI, WorldSphere, RingX, RingY, SphereColor, SphereR, 24, SDPG_Foreground, Thickness);
			DrawCircle(InPDI, WorldSphere, WorldAxis, RingX, SphereColor, SphereR, 24, SDPG_Foreground, Thickness);
			DrawCircle(InPDI, WorldSphere, WorldAxis, RingY, SphereColor, SphereR, 24, SDPG_Foreground, Thickness);

			// Chain axis dashed line (shoulder → wrist / hip → ankle)
			DrawDashedLine(InPDI, WorldChainOrigin, WorldChainEnd, ChainAxisColor, 4.0, SDPG_Foreground);

			// Push delta arrow
			if (D.bIntersecting)
			{
				const FVector WorldPush = InComponentTransform.TransformVectorNoScale(D.PushDelta);
				InPDI->DrawLine(WorldSphere, WorldSphere + WorldPush, PushArrowColor, SDPG_Foreground, Thickness * 2.0f);

				// Rotation arc
				if (!FMath::IsNearlyZero(D.RotationAngle))
				{
					const FVector PoleVec = FVector::VectorPlaneProject(WorldSphere - WorldChainOrigin, WorldAxis);
					const FVector PoleNorm = PoleVec.GetSafeNormal();
					const FVector ArcTangent = FVector::CrossProduct(WorldAxis, PoleNorm);
					const float ArcRadius = static_cast<float>(PoleVec.Size());

					if (ArcRadius > 1.0f)
					{
						const float AngleDeg = FMath::RadiansToDegrees(static_cast<float>(D.RotationAngle));
						const float MinAngle = FMath::Min(0.0f, AngleDeg);
						const float MaxAngle = FMath::Max(0.0f, AngleDeg);
						const int32 ArcSegments = FMath::Max(4, FMath::CeilToInt32(FMath::Abs(AngleDeg) / 5.0f));

						DrawArc(InPDI, WorldChainOrigin, PoleNorm, ArcTangent,
							MinAngle, MaxAngle, ArcRadius, ArcSegments,
							ArcColor, SDPG_Foreground);
					}
				}
			}
		}
	}

	// --- Floor + planting debug draw ---
	if (Settings.bDebugDrawFloor && DebugDrawInfo.bFloorActive)
	{
		const FVector PlanePoint = InComponentTransform.TransformPosition(DebugDrawInfo.FloorPlanePoint);
		const FVector PlaneNormal = InComponentTransform.TransformVectorNoScale(DebugDrawInfo.FloorPlaneNormal).GetSafeNormal();

		// Floor plane grid: cross + normal arrow
		{
			const FLinearColor PlaneColor(0.6f, 0.65f, 0.7f, 0.6f);
			// Derive plane tangent axes
			const FVector RefAxis = FMath::Abs(FVector::DotProduct(PlaneNormal, FVector::ForwardVector)) < 0.9
				? FVector::ForwardVector : FVector::RightVector;
			const FVector PlaneRight = FVector::CrossProduct(PlaneNormal, RefAxis).GetSafeNormal();
			const FVector PlaneForward = FVector::CrossProduct(PlaneRight, PlaneNormal);
			const float HalfLen = MarkerSize * 15.0f;

			InPDI->DrawLine(PlanePoint - PlaneForward * HalfLen, PlanePoint + PlaneForward * HalfLen,
				PlaneColor, SDPG_Foreground, Thickness * 0.5f);
			InPDI->DrawLine(PlanePoint - PlaneRight * HalfLen, PlanePoint + PlaneRight * HalfLen,
				PlaneColor, SDPG_Foreground, Thickness * 0.5f);
			// Normal arrow
			const FVector ArrowTip = PlanePoint + PlaneNormal * MarkerSize * 5.0f;
			InPDI->DrawLine(PlanePoint, ArrowTip, PlaneColor, SDPG_Foreground, Thickness);
			const FVector ArrowSide = PlaneRight * MarkerSize * 1.0f;
			InPDI->DrawLine(ArrowTip, ArrowTip - PlaneNormal * MarkerSize * 1.5f + ArrowSide, PlaneColor, SDPG_Foreground, Thickness * 0.5f);
			InPDI->DrawLine(ArrowTip, ArrowTip - PlaneNormal * MarkerSize * 1.5f - ArrowSide, PlaneColor, SDPG_Foreground, Thickness * 0.5f);
		}

		// Plane ring axes (shared across all effectors)
		const FVector RingRef = FMath::Abs(FVector::DotProduct(PlaneNormal, FVector::ForwardVector)) < 0.9
			? FVector::ForwardVector : FVector::RightVector;
		const FVector RingX = FVector::CrossProduct(PlaneNormal, RingRef).GetSafeNormal();
		const FVector RingY = FVector::CrossProduct(RingX, PlaneNormal);

		// Per-effector floor indicators
		for (const FProximityDebugFloorEffectorInfo& FD : DebugDrawInfo.FloorEffectors)
		{
			const FLinearColor CatColor = GetEffectorColor(FD.EffectorIdx, false);
			const FLinearColor WeightLerpColor = FLinearColor::LerpUsingHSV(
				FLinearColor(0.5f, 0.5f, 0.5f, 0.4f), CatColor, static_cast<float>(FD.FloorWeight));

			const FVector WorldProjection = InComponentTransform.TransformPosition(FD.FloorProjection);
			const FVector WorldIdeal = InComponentTransform.TransformPosition(FD.FloorIdealPos);
			const FVector WorldCurrent = InComponentTransform.TransformPosition(FD.CurrentBonePos);

			// Correction delta: current bone → floor ideal (shows HeightDelta along normal)
			if (FD.FloorWeight > UE_KINDA_SMALL_NUMBER)
			{
				InPDI->DrawLine(WorldCurrent, WorldIdeal,
					WeightLerpColor, SDPG_Foreground, Thickness * 2.0f);
			}

			// Projection line: ideal → floor projection (dashed, weight-colored)
			DrawDashedLine(InPDI, WorldIdeal, WorldProjection, WeightLerpColor, 3.0f, SDPG_Foreground);

			// Floor ideal diamond (when weight > 0)
			if (FD.FloorWeight > UE_KINDA_SMALL_NUMBER)
			{
				DrawWireDiamond(InPDI, FTranslationMatrix(WorldIdeal), MarkerSize * 0.4f,
					WeightLerpColor, SDPG_Foreground, Thickness);
			}

			// Floor contact ring: weight-colored (bright = active correction, gray = inactive)
			DrawCircle(InPDI, WorldProjection, RingX, RingY, WeightLerpColor,
				MarkerSize * 4.0f, 16, SDPG_Foreground, Thickness * 0.5f);

			// Source floor proximity indicator (all floor effectors):
			// green when source volume is within FloorFalloffOffset (touching),
			// yellow when in falloff range, red when beyond range
			{
				const FLinearColor ProxColor = (FD.FloorWeight > 0.99)
					? FLinearColor(0.3f, 0.9f, 0.3f)       // green: fully active
					: (FD.FloorWeight > UE_KINDA_SMALL_NUMBER)
						? FLinearColor(0.9f, 0.8f, 0.2f)    // yellow: in falloff
						: FLinearColor(0.6f, 0.3f, 0.3f, 0.4f); // dim red: out of range
				DrawCircle(InPDI, WorldProjection, RingX, RingY, ProxColor,
					MarkerSize * 2.5f, 16, SDPG_Foreground, Thickness);
			}

			// Planting state (Grounded effectors only)
			if (FD.bPlantingEnabled)
			{
				const FLinearColor PlantGreen(0.2f, 1.0f, 0.3f);

				if (FD.bIsPlanted)
				{
					// Plant lock diamond at locked position
					const FVector WorldPlant = InComponentTransform.TransformPosition(FD.PlantLocation);
					DrawWireDiamond(InPDI, FTranslationMatrix(WorldPlant), MarkerSize * 1.5f,
						PlantGreen, SDPG_Foreground, Thickness * 1.5f);
					// Lock line: ideal → plant location
					InPDI->DrawLine(WorldIdeal, WorldPlant,
						FLinearColor(0.2f, 0.9f, 0.3f), SDPG_Foreground, Thickness * 2.0f);
				}

				// Source contact state: bright green = source touching + slow (planted),
				// dim green = touching but fast, red = airborne
				const FLinearColor ContactColor = FD.bIsPlanted
					? FLinearColor(0.1f, 1.0f, 0.2f)        // bright green: planted
					: FD.bSrcTouching
						? FLinearColor(0.3f, 0.7f, 0.3f, 0.6f)  // dim green: touching but moving
						: FLinearColor(0.9f, 0.3f, 0.3f, 0.4f); // red: airborne
				DrawCircle(InPDI, WorldProjection, RingX, RingY, ContactColor,
					MarkerSize * 1.5f, 12, SDPG_Foreground, Thickness * 1.5f);
			}
		}
	}

	// --- Landmark debug draw ---
	if (Settings.bEnableLandmarks && Settings.bDebugDrawLandmarks)
	{
		// Distinct hue per landmark index — evenly spaced around HSV wheel, desaturated when inactive
		auto GetLandmarkColor = [](int32 Index, bool bActive, bool bPairRefine) -> FLinearColor
		{
			// Pair-refinement landmarks: warm orange hue band (20-50 deg) to visually separate
			const float BaseHue = bPairRefine
				? FMath::Fmod(20.0f + static_cast<float>(Index) * 30.0f, 50.0f) + 10.0f   // orange range
				: FMath::Fmod(static_cast<float>(Index) * 137.508f, 360.0f);               // golden angle full spectrum
			const float Saturation = bActive ? 0.85f : 0.15f;
			const float Value = bActive ? 0.95f : 0.45f;
			return FLinearColor::MakeFromHSV8(
				static_cast<uint8>(BaseHue / 360.0f * 255.0f),
				static_cast<uint8>(Saturation * 255.0f),
				static_cast<uint8>(Value * 255.0f));
		};

		for (int32 LmkIdx = 0; LmkIdx < DebugDrawInfo.Landmarks.Num(); ++LmkIdx)
		{
			const FProximityDebugLandmarkInfo& DL = DebugDrawInfo.Landmarks[LmkIdx];
			if (!DL.bValid)
			{
				continue;
			}

			const FLinearColor TgtColor = GetLandmarkColor(LmkIdx, DL.bActive, DL.bPairRefinement);
			const FLinearColor SrcColor = GetLandmarkColor(LmkIdx, true, DL.bPairRefinement) * 0.6f;

			const FVector WorldTgt = InComponentTransform.TransformPosition(DL.TargetWorldPos);
			const FVector WorldSrc = InSourceTransform.TransformPosition(DL.SourceWorldPos);
			const float RadiusCm = static_cast<float>(DL.Radius);

			if (DL.bPairRefinement)
			{
				// Pair-refinement: diamond marker (visually distinct from normal dots)
				DrawWireDiamond(InPDI, FTranslationMatrix(WorldTgt), MarkerSize * 0.4f, TgtColor, SDPG_Foreground, Thickness * 0.5f);
				DrawWireDiamond(InPDI, FTranslationMatrix(WorldSrc), MarkerSize * 0.3f, SrcColor, SDPG_Foreground, Thickness * 0.5f);

				// Single dashed radius circle — represents "partner activation zone":
				// an opposite-side landmark entering this sphere triggers pair refinement.
				// Dashed = activation zone, not volume. One ring only (not 3) to reduce clutter.
				DrawDashedLine(InPDI, WorldTgt + FVector(RadiusCm, 0, 0), WorldTgt + FVector(0, RadiusCm, 0), TgtColor, RadiusCm * 0.15f, SDPG_Foreground);
				DrawCircle(InPDI, WorldTgt, FVector::ForwardVector, FVector::RightVector, TgtColor, RadiusCm, 16, SDPG_Foreground, Thickness * 0.3f);
				DrawCircle(InPDI, WorldSrc, FVector::ForwardVector, FVector::RightVector, SrcColor, RadiusCm, 16, SDPG_Foreground, Thickness * 0.3f);
			}
			else
			{
				// Normal landmark: dot + 3 orthogonal radius circles (sphere wireframe)
				InPDI->DrawPoint(WorldTgt, TgtColor, MarkerSize * 2.0f, SDPG_Foreground);
				InPDI->DrawPoint(WorldSrc, SrcColor, MarkerSize * 1.5f, SDPG_Foreground);

				DrawCircle(InPDI, WorldTgt, FVector::ForwardVector, FVector::RightVector, TgtColor, RadiusCm, 24, SDPG_Foreground, Thickness * 0.5f);
				DrawCircle(InPDI, WorldTgt, FVector::ForwardVector, FVector::UpVector, TgtColor, RadiusCm, 24, SDPG_Foreground, Thickness * 0.5f);
				DrawCircle(InPDI, WorldTgt, FVector::RightVector, FVector::UpVector, TgtColor, RadiusCm, 24, SDPG_Foreground, Thickness * 0.5f);

				DrawCircle(InPDI, WorldSrc, FVector::ForwardVector, FVector::RightVector, SrcColor, RadiusCm, 24, SDPG_Foreground, Thickness * 0.5f);
				DrawCircle(InPDI, WorldSrc, FVector::ForwardVector, FVector::UpVector, SrcColor, RadiusCm, 24, SDPG_Foreground, Thickness * 0.5f);
				DrawCircle(InPDI, WorldSrc, FVector::RightVector, FVector::UpVector, SrcColor, RadiusCm, 24, SDPG_Foreground, Thickness * 0.5f);
			}
		}

		// Cross-pair connection lines: show which pair-refinement landmarks are actively paired
		// Drawn on source skeleton where the proximity relationship is ground truth
		for (const FLandmarkCrossPair& CP : LandmarkCrossPairs)
		{
			if (!DebugDrawInfo.Landmarks.IsValidIndex(CP.LmkIdxA)
				|| !DebugDrawInfo.Landmarks.IsValidIndex(CP.LmkIdxB))
			{
				continue;
			}
			const FProximityDebugLandmarkInfo& DLA = DebugDrawInfo.Landmarks[CP.LmkIdxA];
			const FProximityDebugLandmarkInfo& DLB = DebugDrawInfo.Landmarks[CP.LmkIdxB];
			if (!DLA.bActive || !DLB.bActive)
			{
				continue;
			}
			const FVector SrcA = InSourceTransform.TransformPosition(DLA.SourceWorldPos);
			const FVector SrcB = InSourceTransform.TransformPosition(DLB.SourceWorldPos);
			const FLinearColor ConnColor = DLA.bActive
				? FLinearColor(1.0f, 0.6f, 0.1f, 0.8f)   // warm orange when active
				: FLinearColor(0.4f, 0.4f, 0.4f, 0.3f);
			DrawDashedLine(InPDI, SrcA, SrcB, ConnColor, 2.0f, SDPG_Foreground);
		}
	}
}
#endif

// ---------------------------------------------------------------------------
// Controller
// ---------------------------------------------------------------------------

FIKRetargetProximityIKOpSettings UIKRetargetProximityIKController::GetSettings()
{
	if (!HasOpSettings(TEXT("GetSettings")))
	{
		return {};
	}
	return *reinterpret_cast<FIKRetargetProximityIKOpSettings*>(OpSettingsToControl);
}

void UIKRetargetProximityIKController::SetSettings(FIKRetargetProximityIKOpSettings InSettings)
{
	if (!HasOpSettings(TEXT("SetSettings")))
	{
		return;
	}
	ApplySettings(TEXT("SetSettings"), FIKRetargetProximityIKOpSettings::StaticStruct(), InSettings);
}

#undef LOCTEXT_NAMESPACE
