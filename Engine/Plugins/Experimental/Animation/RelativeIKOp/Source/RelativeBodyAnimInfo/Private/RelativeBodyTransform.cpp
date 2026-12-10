// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RelativeBodyTransform.h"

void ComputeBodyTransform(
	FRelativeBodyTransform& OutTransform,
	const FTransform& LocalOffsetTfm,
	const FTransform& BoneWorldTfm,
	double SourceScale)
{
	const FQuat BodyRot = LocalOffsetTfm.GetRotation();
	const FVector BodyTrans = LocalOffsetTfm.GetTranslation() * SourceScale;
	const FVector BodyScale = LocalOffsetTfm.GetScale3D() * SourceScale;

	OutTransform.BoneToBody = FTransform(BodyRot.Inverse());
	OutTransform.BodyScale = BodyScale;
	OutTransform.BodyToGlobal = FTransform(BodyRot, BodyTrans) * BoneWorldTfm;
}

FVector ApplyBodyTransform(const FRelativeBodyTransform& Transform, const FVector& LocalPos)
{
	const FTransform& BodyLocalTfm = Transform.BoneToBody;
	const FVector& LocalScale = Transform.BodyScale;
	const FTransform& GlobalTfm = Transform.BodyToGlobal;

	return GlobalTfm.TransformPosition(BodyLocalTfm.TransformPositionNoScale(LocalPos) * LocalScale);
}

FVector ApplyBodyTransformNormal(const FRelativeBodyTransform& Transform, const FVector& LocalNormal)
{
	const FTransform& BodyLocalTfm = Transform.BoneToBody;
	const FVector LocalScale = Transform.BodyScale.Reciprocal();
	const FTransform& GlobalTfm = Transform.BodyToGlobal;

	// Assumes the global transform's scale is uniform; non-uniform global scale skews the
	// normal direction since we apply BodyScale inversely as a vector multiply.
	return GlobalTfm.TransformVectorNoScale(BodyLocalTfm.TransformVectorNoScale(LocalNormal) * LocalScale).GetSafeNormal();
}

FVector InverseBodyTransform(const FRelativeBodyTransform& Transform, const FVector& WorldPos)
{
	const FTransform& BodyLocalTfm = Transform.BoneToBody;
	const FVector& LocalScale = Transform.BodyScale;
	const FTransform& GlobalTfm = Transform.BodyToGlobal;

	return BodyLocalTfm.InverseTransformPositionNoScale(GlobalTfm.InverseTransformPosition(WorldPos) / LocalScale);
}
