// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/Deformable/DeformableDebugDraw.h"

namespace DeformableDebugDrawFilter
{
	bool ShouldDrawCrossAssetBinding(
		const FDeformableDebugDrawFilter& SourceFilter,
		const FDeformableDebugDrawFilter& TargetFilter,
		TConstArrayView<int32> SourceLocalIndices,
		TConstArrayView<int32> TargetLocalIndices)
	{
		const bool bSrcHas = HasFilter(SourceFilter);
		const bool bTgtHas = HasFilter(TargetFilter);
		if (!bSrcHas && !bTgtHas)
		{
			return true;
		}
		if (bSrcHas)
		{
			for (int32 Idx : SourceLocalIndices)
			{
				if (ShouldDrawParticle(SourceFilter, Idx))
				{
					return true;
				}
			}
		}
		if (bTgtHas)
		{
			for (int32 Idx : TargetLocalIndices)
			{
				if (ShouldDrawParticle(TargetFilter, Idx))
				{
					return true;
				}
			}
		}
		return false;
	}
}

#if CHAOS_DEBUG_DRAW

#include "Chaos/ChaosDebugDrawInterface.h"

namespace DeformableDebugDraw
{
	void DrawWireTriangle(const Chaos::FConstDebugDrawHandle& Handle, const FVector& P0, const FVector& P1, const FVector& P2)
	{
		const Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		Draw.DrawLine(P0, P1);
		Draw.DrawLine(P1, P2);
		Draw.DrawLine(P2, P0);
	}

	void DrawWireSphere(const Chaos::FConstDebugDrawHandle& Handle, const FVector& Center, double Radius, int32 NumSegments)
	{
		const Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		auto DrawCircle = [&Draw, &Center, Radius, NumSegments](const FVector& Axis0, const FVector& Axis1)
		{
			const double AngleStep = 2.0 * UE_PI / NumSegments;
			FVector PrevPoint = Center + Axis0 * Radius;
			for (int32 SegmentIndex = 1; SegmentIndex <= NumSegments; ++SegmentIndex)
			{
				const double Angle = SegmentIndex * AngleStep;
				const FVector CurrentPoint = Center + (Axis0 * FMath::Cos(Angle) + Axis1 * FMath::Sin(Angle)) * Radius;
				Draw.DrawLine(PrevPoint, CurrentPoint);
				PrevPoint = CurrentPoint;
			}
		};
		DrawCircle(FVector::XAxisVector, FVector::YAxisVector);
		DrawCircle(FVector::YAxisVector, FVector::ZAxisVector);
		DrawCircle(FVector::ZAxisVector, FVector::XAxisVector);
	}

	void DrawWireTaperedCylinder(const Chaos::FConstDebugDrawHandle& Handle, const FVector& Pos0, const FVector& Pos1, double Radius0, double Radius1, int32 NumSides)
	{
		const Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		const FVector Axis = (Pos1 - Pos0).GetSafeNormal();
		FVector Perp0, Perp1;
		Axis.FindBestAxisVectors(Perp0, Perp1);

		const double AngleStep = 2.0 * UE_PI / NumSides;
		for (int32 SideIndex = 0; SideIndex < NumSides; ++SideIndex)
		{
			const double Angle0 = SideIndex * AngleStep;
			const double Angle1 = (SideIndex + 1) * AngleStep;
			const FVector Dir0 = Perp0 * FMath::Cos(Angle0) + Perp1 * FMath::Sin(Angle0);
			const FVector Dir1 = Perp0 * FMath::Cos(Angle1) + Perp1 * FMath::Sin(Angle1);

			// End cap circles
			Draw.DrawLine(Pos0 + Dir0 * Radius0, Pos0 + Dir1 * Radius0);
			Draw.DrawLine(Pos1 + Dir0 * Radius1, Pos1 + Dir1 * Radius1);
			// Connecting lines
			Draw.DrawLine(Pos0 + Dir0 * Radius0, Pos1 + Dir0 * Radius1);
		}
	}

	void DrawWireArc(const Chaos::FConstDebugDrawHandle& Handle, const FVector& Center, const FVector& Axis0, const FVector& Axis1, double MinAngleDeg, double MaxAngleDeg, double Radius, int32 NumSegments)
	{
		const Chaos::IDebugDrawInterface& Draw = Handle.GetInterface();
		const double AngleStep = FMath::DegreesToRadians((MaxAngleDeg - MinAngleDeg) / NumSegments);
		double CurrentAngle = FMath::DegreesToRadians(MinAngleDeg);
		FVector PrevPoint = Center + (Axis0 * FMath::Cos(CurrentAngle) + Axis1 * FMath::Sin(CurrentAngle)) * Radius;
		for (int32 SegmentIndex = 0; SegmentIndex < NumSegments; ++SegmentIndex)
		{
			CurrentAngle += AngleStep;
			const FVector CurrentPoint = Center + (Axis0 * FMath::Cos(CurrentAngle) + Axis1 * FMath::Sin(CurrentAngle)) * Radius;
			Draw.DrawLine(PrevPoint, CurrentPoint);
			PrevPoint = CurrentPoint;
		}
	}
}

#endif // CHAOS_DEBUG_DRAW
