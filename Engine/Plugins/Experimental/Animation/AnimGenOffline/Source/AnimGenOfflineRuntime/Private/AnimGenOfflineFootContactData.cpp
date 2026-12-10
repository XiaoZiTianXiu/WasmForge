// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineLog.h"
#include "Algo/BinarySearch.h"
#include "Logging/StructuredLog.h"

void FAnimGenOfflineFootContactDebugData::Reset()
{
	ContactPoints.Reset();
	FootPairs.Reset();
	NumFrames = 0;
	FrameRate = FFrameRate();
	bWorldPositionsCaptured = false;
}

bool FAnimGenOfflineFootContactDebugData::IsValid() const
{
	// FFrameRate::IsValid only checks the denominator, so test the numerator explicitly.
	if (NumFrames <= 0 || ContactPoints.IsEmpty() || FrameRate.Numerator <= 0 || FrameRate.Denominator <= 0)
	{
		return false;
	}

	// A legacy or corrupt payload can carry pairs whose indices no longer address a contact point.
	for (const FAnimGenOfflineFootContactPair& FootPair : FootPairs)
	{
		if (!ContactPoints.IsValidIndex(FootPair.RearPointIndex) || !ContactPoints.IsValidIndex(FootPair.FrontPointIndex))
		{
			return false;
		}
	}

	// Without captured positions the samples carry no drawable location yet.
	return bWorldPositionsCaptured;
}

int32 FAnimGenOfflineFootContactDebugData::GetNumFrames() const
{
	return NumFrames;
}

FFrameRate FAnimGenOfflineFootContactDebugData::GetFrameRate() const
{
	return FrameRate;
}

int32 FAnimGenOfflineFootContactDebugData::GetNumContactPoints() const
{
	return ContactPoints.Num();
}

const FAnimGenOfflineFootContactPoint& FAnimGenOfflineFootContactDebugData::GetContactPoint(int32 PointIndex) const
{
	if (!ContactPoints.IsValidIndex(PointIndex))
	{
		static const FAnimGenOfflineFootContactPoint EmptyContactPoint;
		return EmptyContactPoint;
	}

	return ContactPoints[PointIndex];
}

int32 FAnimGenOfflineFootContactDebugData::GetNumFootPairs() const
{
	return FootPairs.Num();
}

const FAnimGenOfflineFootContactPair& FAnimGenOfflineFootContactDebugData::GetFootPair(int32 PairIndex) const
{
	if (!FootPairs.IsValidIndex(PairIndex))
	{
		static const FAnimGenOfflineFootContactPair EmptyFootPair;
		return EmptyFootPair;
	}

	return FootPairs[PairIndex];
}

void FAnimGenOfflineFootContactDebugData::AddFootPair(int32 RearPointIndex, int32 FrontPointIndex)
{
	if (!ContactPoints.IsValidIndex(RearPointIndex) || !ContactPoints.IsValidIndex(FrontPointIndex)
		|| RearPointIndex == FrontPointIndex)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::AddFootPair() - Invalid foot pair (rear {Rear}, front {Front}) "
			"for {NumPoints} contact points.",
			RearPointIndex, FrontPointIndex, ContactPoints.Num());
		return;
	}

	FootPairs.Add(FAnimGenOfflineFootContactPair{RearPointIndex, FrontPointIndex});
}

bool FAnimGenOfflineFootContactDebugData::IsInContact(int32 PointIndex, int32 FrameIndex) const
{
	if (!ContactPoints.IsValidIndex(PointIndex))
	{
		return false;
	}

	// The samples are sorted by frame, so a binary search on the Frame field finds a plant.
	return Algo::BinarySearchBy(ContactPoints[PointIndex].Contacts, FrameIndex,
		&FAnimGenOfflineFootContact::Frame) != INDEX_NONE;
}

bool FAnimGenOfflineFootContactDebugData::TryGetContactPosition(int32 PointIndex, int32 FrameIndex,
                                                                FVector& OutPosition) const
{
	if (!ContactPoints.IsValidIndex(PointIndex))
	{
		return false;
	}

	// The samples are sorted by frame, so a binary search on the Frame field finds a plant.
	const int32 ContactIndex = Algo::BinarySearchBy(ContactPoints[PointIndex].Contacts, FrameIndex,
		&FAnimGenOfflineFootContact::Frame);
	if (ContactIndex == INDEX_NONE)
	{
		return false;
	}

	OutPosition = ContactPoints[PointIndex].Contacts[ContactIndex].WorldPosition;
	return true;
}

bool FAnimGenOfflineFootContactDebugData::InitFromDenseFlags(int32 InNumFrames,
                                                             FFrameRate InFrameRate,
                                                             const TArray<FString>& PointNames,
                                                             const TArray<bool>& Flags)
{
	Reset();

	const int32 NumPoints = PointNames.Num();
	if (InNumFrames <= 0 || NumPoints <= 0 || InFrameRate.Numerator <= 0 || InFrameRate.Denominator <= 0)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::InitFromDenseFlags() - Invalid frame count ({NumFrames}), "
			"contact point count ({NumPoints}) or frame rate.",
			InNumFrames, NumPoints);
		return false;
	}

	if (Flags.Num() != InNumFrames * NumPoints)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::InitFromDenseFlags() - Flag count {FlagNum} does not match "
			"NumFrames * NumPoints ({Expected}).",
			Flags.Num(), InNumFrames * NumPoints);
		return false;
	}

	NumFrames = InNumFrames;
	FrameRate = InFrameRate;
	ContactPoints.SetNum(NumPoints);
	for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
	{
		FAnimGenOfflineFootContactPoint& ContactPoint = ContactPoints[PointIndex];
		ContactPoint.Name = FName(PointNames[PointIndex]);

		// Pre-size with the exact contact count so the fill loop below never reallocates.
		int32 NumContacts = 0;
		for (int32 FrameIndex = 0; FrameIndex < InNumFrames; ++FrameIndex)
		{
			NumContacts += Flags[FrameIndex * NumPoints + PointIndex] ? 1 : 0;
		}
		ContactPoint.Contacts.Reserve(NumContacts);

		// The flags are frame-major, so walking the frames in order appends sorted samples. Positions
		// are left at zero until SetWorldPositions captures them.
		for (int32 FrameIndex = 0; FrameIndex < InNumFrames; ++FrameIndex)
		{
			if (Flags[FrameIndex * NumPoints + PointIndex])
			{
				ContactPoint.Contacts.Add(FAnimGenOfflineFootContact{FrameIndex, FVector::ZeroVector});
			}
		}
	}

	return true;
}

bool FAnimGenOfflineFootContactDebugData::InitEmptyPoints(int32 InNumFrames,
                                                          FFrameRate InFrameRate,
                                                          const TArray<FString>& PointNames)
{
	Reset();

	const int32 NumPoints = PointNames.Num();
	if (InNumFrames <= 0 || NumPoints <= 0 || InFrameRate.Numerator <= 0 || InFrameRate.Denominator <= 0)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::InitEmptyPoints() - Invalid frame count ({NumFrames}), "
			"contact point count ({NumPoints}) or frame rate.",
			InNumFrames, NumPoints);
		return false;
	}

	NumFrames = InNumFrames;
	FrameRate = InFrameRate;
	ContactPoints.SetNum(NumPoints);
	for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
	{
		ContactPoints[PointIndex].Name = FName(PointNames[PointIndex]);
	}

	return true;
}

namespace
{
	// At array edges, use only available samples in the window.
	// Ties count as contact. Windows smaller than two leave the input unchanged.
	void MajorityFilterContacts(const TArray<bool>& Contacts, int32 WindowSize, TArray<bool>& OutFiltered)
	{
		const int32 NumFrames = Contacts.Num();
		if (WindowSize < 2 || NumFrames == 0)
		{
			OutFiltered = Contacts;
			return;
		}

		OutFiltered.SetNumUninitialized(NumFrames);

		const int32 HalfBefore = (WindowSize - 1) / 2;
		const int32 HalfAfter = WindowSize - 1 - HalfBefore;
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const int32 Start = FMath::Max(0, FrameIndex - HalfBefore);
			const int32 Stop = FMath::Min(NumFrames, FrameIndex + HalfAfter + 1);

			int32 NumSet = 0;
			for (int32 WindowIndex = Start; WindowIndex < Stop; ++WindowIndex)
			{
				NumSet += Contacts[WindowIndex] ? 1 : 0;
			}

			OutFiltered[FrameIndex] = NumSet * 2 >= (Stop - Start);
		}
	}
}

bool FAnimGenOfflineFootContactDebugData::DetectContactsFromVelocity(int32 PointIndex,
                                                                     const TArray<FVector>& DenseWorldPositions,
                                                                     float VelocitySpeedThreshold,
                                                                     float HeightThreshold,
                                                                     int32 UpAxisIndex,
                                                                     int32 MedianFilterSize)
{
	if (!ContactPoints.IsValidIndex(PointIndex))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::DetectContactsFromVelocity() - Contact point index {PointIndex} "
			"out of range [0, {NumPoints}).",
			PointIndex, ContactPoints.Num());
		return false;
	}

	if (DenseWorldPositions.Num() != NumFrames)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::DetectContactsFromVelocity() - Position count {PosNum} does not "
			"match the frame count {NumFrames}.",
			DenseWorldPositions.Num(), NumFrames);
		return false;
	}

	if (UpAxisIndex < 0 || UpAxisIndex >= 3)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::DetectContactsFromVelocity() - Up axis index {UpAxisIndex} out of "
			"range [0, 3).",
			UpAxisIndex);
		return false;
	}

	// Frames per second for the central-difference velocity. Positions are spaced one frame apart.
	const double FramesPerSecond = FrameRate.AsDecimal();

	TArray<bool> ContactFlags;
	TArray<bool> FilteredFlags;
	ContactFlags.SetNumUninitialized(NumFrames);
	const double VelocitySpeedThresholdSquared = static_cast<double>(VelocitySpeedThreshold) * VelocitySpeedThreshold;
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		// Central difference inside, one-sided at the ends, matching numpy's np.gradient. With a
		// single frame the velocity is undefined, so treat it as stationary.
		FVector Velocity = FVector::ZeroVector;
		if (NumFrames >= 2)
		{
			if (FrameIndex == 0)
			{
				Velocity = (DenseWorldPositions[1] - DenseWorldPositions[0]) * FramesPerSecond;
			}
			else if (FrameIndex == NumFrames - 1)
			{
				Velocity = (DenseWorldPositions[FrameIndex] - DenseWorldPositions[FrameIndex - 1]) * FramesPerSecond;
			}
			else
			{
				Velocity = (DenseWorldPositions[FrameIndex + 1] - DenseWorldPositions[FrameIndex - 1]) * 0.5 * FramesPerSecond;
			}
		}

		const bool bSlowEnough = Velocity.SizeSquared() < VelocitySpeedThresholdSquared;
		const bool bLowEnough = DenseWorldPositions[FrameIndex][UpAxisIndex] < HeightThreshold;
		ContactFlags[FrameIndex] = bSlowEnough && bLowEnough;
	}

	MajorityFilterContacts(ContactFlags, MedianFilterSize, FilteredFlags);

	// Walking frames in order yields samples sorted by frame, as IsInContact expects.
	FAnimGenOfflineFootContactPoint& ContactPoint = ContactPoints[PointIndex];
	ContactPoint.Contacts.Reset();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		if (FilteredFlags[FrameIndex])
		{
			ContactPoint.Contacts.Add(FAnimGenOfflineFootContact{FrameIndex, DenseWorldPositions[FrameIndex]});
		}
	}

	bWorldPositionsCaptured = true;
	return true;
}

bool FAnimGenOfflineFootContactDebugData::SetWorldPositions(int32 PointIndex, const TArray<FVector>& DenseWorldPositions)
{
	if (!ContactPoints.IsValidIndex(PointIndex))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::SetWorldPositions() - Contact point index {PointIndex} out of "
			"range [0, {NumPoints}).",
			PointIndex, ContactPoints.Num());
		return false;
	}

	if (DenseWorldPositions.Num() != NumFrames)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::SetWorldPositions() - Position count {PosNum} does not match the "
			"frame count {NumFrames}.",
			DenseWorldPositions.Num(), NumFrames);
		return false;
	}

	// Gather only the planted frames' positions out of the dense per-frame input.
	for (FAnimGenOfflineFootContact& Contact : ContactPoints[PointIndex].Contacts)
	{
		Contact.WorldPosition = DenseWorldPositions[Contact.Frame];
		Contact.WorldForward = FVector::ZeroVector;
	}

	bWorldPositionsCaptured = true;
	return true;
}

void FAnimGenOfflineFootContactDebugData::ResetWorldDirections()
{
	for (FAnimGenOfflineFootContactPoint& ContactPoint : ContactPoints)
	{
		for (FAnimGenOfflineFootContact& Contact : ContactPoint.Contacts)
		{
			Contact.WorldForward = FVector::ZeroVector;
		}
	}
}

bool FAnimGenOfflineFootContactDebugData::SetWorldDirections(int32 PointIndex, const TArray<FVector>& DenseWorldDirections)
{
	if (!ContactPoints.IsValidIndex(PointIndex) || DenseWorldDirections.Num() != NumFrames)
	{
		return false;
	}
	for (FAnimGenOfflineFootContact& Contact : ContactPoints[PointIndex].Contacts)
	{
		if (!DenseWorldDirections.IsValidIndex(Contact.Frame))
		{
			Contact.WorldForward = FVector::ZeroVector;
			continue;
		}
		const FVector& Direction = DenseWorldDirections[Contact.Frame];
		Contact.WorldForward = Direction.ContainsNaN() ? FVector::ZeroVector : Direction.GetSafeNormal();
	}
	return true;
}

bool FAnimGenOfflineFootContactDebugData::CaptureWorldPositionsFromMatrices(int32 InNumFrames,
                                                                            int32 NumBones,
                                                                            const TArray<FName>& BoneNames,
                                                                            const TArray<FMatrix>& WorldMatrices)
{
	const int32 NumContactPoints = ContactPoints.Num();
	if (NumContactPoints == 0)
	{
		return true;
	}

	// The contact flags and the generated animation must describe the same frame range.
	if (NumFrames != InNumFrames)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"FAnimGenOfflineFootContactDebugData::CaptureWorldPositionsFromMatrices() - Contact frame count "
			"{ContactFrames} does not match the animation frame count {AnimFrames}, skipping foot-contact visualization.",
			NumFrames, InNumFrames);
		Reset();
		return false;
	}

	if (BoneNames.Num() != NumBones)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::CaptureWorldPositionsFromMatrices() - Bone name count {NameNum} "
			"does not match the bone count {NumBones}.",
			BoneNames.Num(), NumBones);
		Reset();
		return false;
	}

	if (WorldMatrices.Num() != InNumFrames * NumBones)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"FAnimGenOfflineFootContactDebugData::CaptureWorldPositionsFromMatrices() - Matrix count {MatrixNum} "
			"does not match NumFrames * NumBones ({Expected}).",
			WorldMatrices.Num(), InNumFrames * NumBones);
		Reset();
		return false;
	}

	TArray<FVector> Positions;
	Positions.SetNumUninitialized(InNumFrames);
	for (int32 PointIndex = 0; PointIndex < NumContactPoints; ++PointIndex)
	{
		const FName BoneName = ContactPoints[PointIndex].Name;
		const int32 BoneIndex = BoneNames.IndexOfByKey(BoneName);
		if (BoneIndex == INDEX_NONE)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"FAnimGenOfflineFootContactDebugData::CaptureWorldPositionsFromMatrices() - Contact point bone "
				"{BoneName} not found in the generated bones, skipping foot-contact visualization.",
				BoneName);
			Reset();
			return false;
		}

		// Dense per-frame positions. SetWorldPositions gathers the planted frames out of these.
		for (int32 FrameIndex = 0; FrameIndex < InNumFrames; ++FrameIndex)
		{
			Positions[FrameIndex] = WorldMatrices[FrameIndex * NumBones + BoneIndex].GetOrigin();
		}
		SetWorldPositions(PointIndex, Positions);
	}

	return true;
}

void FAnimGenOfflineFootContactDebugData::TransformPositions(const FTransform& Transform)
{
	for (FAnimGenOfflineFootContactPoint& ContactPoint : ContactPoints)
	{
		for (FAnimGenOfflineFootContact& Contact : ContactPoint.Contacts)
		{
			Contact.WorldPosition = Transform.TransformPosition(Contact.WorldPosition);
			Contact.WorldForward = Transform.TransformVector(Contact.WorldForward).GetSafeNormal();
		}
	}
}
