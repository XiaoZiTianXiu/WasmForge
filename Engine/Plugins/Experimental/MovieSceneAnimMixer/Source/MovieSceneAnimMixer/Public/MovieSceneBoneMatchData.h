// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/Transform.h"
#include "Misc/FrameNumber.h"
#include "UObject/WeakObjectPtr.h"
#include "MovieSceneBoneMatchData.generated.h"

class UMovieSceneSection;

UENUM()
enum class EBoneMatchTimeMode : uint8
{
	AtCurrentTime,
	AtStartOfSelectedSection,
	AtEndOfSelectedSection,
	AtStartOfReferenceSection,
	AtEndOfReferenceSection,
	InBetween
};

// What the rotation axes of a bone match align.
UENUM()
enum class EBoneMatchRotationReference : uint8
{
	// The matched bone, the same bone the location axes align.
	MatchedBone,
	// The root motion, whichever bone the section extracts it from, so the section continues
	// the underlying pose's heading while the matched bone still sets the location.
	RootMotion,
};

USTRUCT()
struct FMovieSceneBoneMatchData
{
	GENERATED_BODY()

	// Computed match transform offset
	UPROPERTY(VisibleAnywhere, Category="Bone Matching")
	FTransform MatchTransform = FTransform::Identity;

	// Bone to match
	UPROPERTY(EditAnywhere, Category="Bone Matching")
	FName BoneName;

	// Reference section for determining match time
	UPROPERTY()
	TWeakObjectPtr<UMovieSceneSection> ReferenceSection;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	EBoneMatchTimeMode MatchTimeMode = EBoneMatchTimeMode::AtCurrentTime;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	bool bMatchLocationX = true;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	bool bMatchLocationY = true;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	bool bMatchLocationZ = false;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	bool bMatchRotationX = false;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	bool bMatchRotationY = false;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	bool bMatchRotationZ = true;

	UPROPERTY(EditAnywhere, Category="Bone Matching")
	EBoneMatchRotationReference RotationReference = EBoneMatchRotationReference::MatchedBone;

	UPROPERTY()
	bool bIsValid = false;

	// Set when section moves after a valid match
	UPROPERTY()
	bool bIsDirty = false;

	// Resolved match time (frame number) filled in by ComputeBoneMatch.
	// Used by the editor to place the key on the channel.
	UPROPERTY()
	FFrameNumber MatchTime;

	// Compares user-specified settings and validity state. Computed results
	// (MatchTransform, MatchTime) and transient state (bIsDirty) are excluded
	// since they change on every re-evaluation.
	friend bool operator==(const FMovieSceneBoneMatchData& A, const FMovieSceneBoneMatchData& B)
	{
		return A.BoneName == B.BoneName
			&& A.ReferenceSection == B.ReferenceSection
			&& A.MatchTimeMode == B.MatchTimeMode
			&& A.bIsValid == B.bIsValid
			&& A.bMatchLocationX == B.bMatchLocationX
			&& A.bMatchLocationY == B.bMatchLocationY
			&& A.bMatchLocationZ == B.bMatchLocationZ
			&& A.bMatchRotationX == B.bMatchRotationX
			&& A.bMatchRotationY == B.bMatchRotationY
			&& A.bMatchRotationZ == B.bMatchRotationZ
			&& A.RotationReference == B.RotationReference;
	}

	friend bool operator!=(const FMovieSceneBoneMatchData& A, const FMovieSceneBoneMatchData& B)
	{
		return !(A == B);
	}
};
