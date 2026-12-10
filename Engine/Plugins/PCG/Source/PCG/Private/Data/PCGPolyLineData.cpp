// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGPolyLineData.h"

#include "PCGDataLog.h"
#include "Data/PCGSpatialData.h"

#include "Misc/StringBuilder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGPolyLineData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoPolyline, UPCGPolyLineData)

#if !NO_LOGGING
bool UPCGPolyLineData::GetDescriptionString(const FPCGDescriptionParams& Params, FString* OutDescription) const
{
	if (!OutDescription)
	{
		return true;
	}

	const int NumSegments = GetNumSegments();

	TStringBuilder<2048> Description;
	Description.Appendf(TEXT("%s (Type: %s)  (Vertices: %d, Segments: %d, Closed: %s, Length: %.1f)"), *GetName(), *GetClass()->GetName(), GetNumVertices(), NumSegments, IsClosed() ? TEXT("true") : TEXT("false"), GetLength());

	// Control points are the primary identity of the line, so list them before the (secondary) metadata payload.
	if (Params.bDeepDescription && NumSegments > 0)
	{
		// One row per control point (segment start).
		const int NumControlPoints = GetNumVertices();
		const int NumRows = FMath::Min<int>(NumControlPoints, static_cast<int>(FMath::Max<uint32>(1u, Params.MaxElementCount)));

		Description.Append(TEXT("\n  Control points:"));

		for (int PointIndex = 0; PointIndex < NumRows; ++PointIndex)
		{
			// The last control point of an open line is the end of the final segment, so clamp the index and use the segment length as the distance.
			const int SegmentIndex = FMath::Min(PointIndex, NumSegments - 1);
			const double Distance = (PointIndex < NumSegments) ? 0.0 : GetSegmentLength(SegmentIndex);
			const FTransform Transform = GetTransformAtDistance(SegmentIndex, Distance, /*bWorldSpace=*/true);

			FVector ArriveTangent = FVector::ZeroVector;
			FVector LeaveTangent = FVector::ZeroVector;
			GetTangentsAtSegmentStart(SegmentIndex, ArriveTangent, LeaveTangent);

			Description.Appendf(TEXT("\n    [%4d] Location: %s  Rotation: %s  Scale: %s  ArriveTangent: %s  LeaveTangent: %s"), PointIndex, *Transform.GetLocation().ToString(), *Transform.Rotator().ToString(), *Transform.GetScale3D().ToString(), *ArriveTangent.ToString(), *LeaveTangent.ToString());
		}

		if (NumControlPoints > NumRows)
		{
			Description.Appendf(TEXT("\n    ... %d more control point(s) not shown (pcg.GraphExecution.LogOutputDataMaxElements=%u)"), NumControlPoints - NumRows, Params.MaxElementCount);
		}
	}

	Description.Append(PCGDataLog::BuildMetadataDomainsDescription(*this, Params));

	*OutDescription = Description.ToString();

	return true;
}
#endif // !NO_LOGGING

FBox UPCGPolyLineData::GetBounds() const
{
	FBox Bounds(EForceInit::ForceInit);

	const int NumSegments = GetNumSegments();

	for (int SegmentIndex = 0; SegmentIndex < NumSegments; ++SegmentIndex)
	{
		Bounds += GetLocationAtDistance(SegmentIndex, 0);
		Bounds += GetLocationAtDistance(SegmentIndex, GetSegmentLength(SegmentIndex));
	}
	
	return Bounds;
}

FVector::FReal UPCGPolyLineData::GetLength() const
{
	FVector::FReal Length = 0.0;

	for (int SegmentIndex = 0; SegmentIndex < GetNumSegments(); ++SegmentIndex)
	{
		Length += GetSegmentLength(SegmentIndex);
	}

	return Length;
}

int UPCGPolyLineData::GetNumVertices() const
{
	int NumPoints = GetNumSegments();
	if (NumPoints > 0 && !IsClosed())
	{
		++NumPoints;
	}
	
	return NumPoints;
}

FTransform UPCGPolyLineData::K2_GetTransformAtDistance(int SegmentIndex, double Distance, FBox& OutBounds, bool bWorldSpace) const
{
	return GetTransformAtDistance(SegmentIndex, Distance, bWorldSpace, &OutBounds);
}

float UPCGPolyLineData::GetInputKeyAtAlpha(float Alpha) const
{
	Alpha = FMath::Clamp(Alpha, 0, 1);
	return static_cast<float>(GetNumSegments()) * Alpha;
}

void UPCGPolyLineData::GetTangentsAtSegmentStart(int SegmentIndex, FVector& OutArriveTangent, FVector& OutLeaveTangent) const
{
	OutArriveTangent = FVector::Zero();
	OutLeaveTangent = FVector::Zero();
}

float UPCGPolyLineData::GetAlphaAtDistance(int SegmentIndex, FVector::FReal Distance) const
{
	const int32 NumSegments = GetNumSegments();
	if (NumSegments < 1 || SegmentIndex < 0 || (SegmentIndex == 0 && Distance <= UE_DOUBLE_SMALL_NUMBER))
	{
		return 0.f;
	}
	else if (SegmentIndex >= NumSegments) // By definition, if the index is >= NumSegments, the alpha should be 1
	{
		return 1.f;
	}

	// Find the starting alpha of segments up to the current one.
	const double SegmentStartAlpha = static_cast<double>(SegmentIndex) / NumSegments;

	// Note: SegmentLength can be 0 for a start index, invalid index, or if control points are co-located.
	const double SegmentLength = GetSegmentLength(SegmentIndex);

	// Clamp the distance, as a distance longer than the current segment could artificially inflate the alpha.
	const double LocalDistance = FMath::Clamp(Distance, 0.0, SegmentLength);

	// Start the local alpha with the local distance past the segment length.
	const double SegmentLocalAlpha = (SegmentLength > UE_DOUBLE_SMALL_NUMBER ? (LocalDistance / SegmentLength) : 0.f) / NumSegments;

	return SegmentStartAlpha + SegmentLocalAlpha;
}
