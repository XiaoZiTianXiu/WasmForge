// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - Removed FromRotationBetweenNormalized and FromRotationBetweenVectors in favor of FQuat4f::FindBetweenNormals and
//   FQuat4f::FindBetweenVectors, which are equivalent except that their antiparallel fallback axis is actually orthogonal.
// - Removed the unused three argument FromRotationBetweenNormalized overload that took an explicit fallback axis.
// - LookRotation now reports a degenerate basis instead of silently returning identity.
// - Documented the uniform positive scale invariant that Delta relies on.
// - Dropped the redundant static on the namespace scope Epsilon constant.

#pragma once

#include "CoreMinimal.h"

// Convention-preserving math helpers for the ported NVIDIA motion-correction code, where UE's built-in
// routines do not match Kimodo's conventions. Everything else uses UE math.
namespace UE::Kimodo::KimodoMath
{
	// Matches the epsilon the original Kimodo math used in its degenerate basis thresholds.
	constexpr float Epsilon = 1.0e-06f;

	// Rotation with basis XAxis = Up x Forward, ZAxis = Forward, YAxis = ZAxis x XAxis (forward to Z, up to
	// Y), matching Kimodo's look rotation. Returns false when Forward and Up are parallel, leaving OutRotation untouched.
	inline bool LookRotation(FQuat4f& OutRotation, const FVector3f& Forward, const FVector3f& Up)
	{
		const FVector3f UpCrossForward = FVector3f::CrossProduct(Up, Forward);
		if (UpCrossForward.SizeSquared() <= Epsilon * Epsilon)
		{
			return false;
		}

		const FVector3f XAxis = UpCrossForward.GetSafeNormal();
		const FVector3f ZAxis = Forward.GetSafeNormal();
		const FVector3f YAxis = FVector3f::CrossProduct(ZAxis, XAxis).GetSafeNormal();

		const FMatrix44f Basis(XAxis, YAxis, ZAxis, FVector3f::ZeroVector);
		OutRotation = Basis.ToQuat();
		return true;
	}

	// Delta concatenated onto From to reach To (delta * From == To, in FTransform3f order). Scale is uniform
	// and positive here since every transform starts from Identity with only translation and rotation set.
	inline FTransform3f Delta(const FTransform3f& From, const FTransform3f& To)
	{
		const FQuat4f FromInverseRotation = From.GetRotation().Inverse();
		const float InverseScale = 1.0f / From.GetScale3D().X;

		// Original is "To.rot * FromInverseRotation". FQuat4f operands are reversed.
		const FQuat4f DeltaRotation = FromInverseRotation * To.GetRotation();

		const FVector3f DeltaTranslation = To.GetTranslation() - From.GetTranslation();
		const FVector3f Translation = FromInverseRotation.RotateVector(DeltaTranslation) * InverseScale;
		const float DeltaScale = To.GetScale3D().X * InverseScale;

		return FTransform3f(DeltaRotation, Translation, FVector3f(DeltaScale));
	}

	// Normalized LERP with shortest-path hemisphere handling (accurate only for short arcs), matching Kimodo's
	// NLerp. Every caller currently passes an alpha of 1, so the alpha is effectively reserved.
	inline FQuat4f NLerp(const FQuat4f& From, const FQuat4f& To, float Alpha)
	{
		FQuat4f AdjustedFrom = From;
		const float Dot = From.X * To.X + From.Y * To.Y + From.Z * To.Z + From.W * To.W;
		if (Dot < 0.0f)
		{
			AdjustedFrom = FQuat4f(-From.X, -From.Y, -From.Z, -From.W);
		}

		FQuat4f Result(
			FMath::Lerp(AdjustedFrom.X, To.X, Alpha),
			FMath::Lerp(AdjustedFrom.Y, To.Y, Alpha),
			FMath::Lerp(AdjustedFrom.Z, To.Z, Alpha),
			FMath::Lerp(AdjustedFrom.W, To.W, Alpha)
		);
		Result.Normalize();
		return Result;
	}
} // namespace UE::Kimodo::KimodoMath
