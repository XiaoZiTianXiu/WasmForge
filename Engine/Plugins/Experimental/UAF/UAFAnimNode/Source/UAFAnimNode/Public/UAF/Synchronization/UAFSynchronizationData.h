// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimMetaData.h"
#include "Engine/DataAsset.h"

#include "UAFSynchronizationData.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	
// Mapping from Sync marker name to Phase
USTRUCT()
struct FUAFCanonicalPhaseMarker
{
	GENERATED_BODY()

	UPROPERTY(Category=Properties, EditAnywhere)
	FName MarkerName;

	UPROPERTY(Category=Properties, EditAnywhere)
	float Phase = 0;

	bool operator==(const FName& InMarkerName) const
	{
		return MarkerName == InMarkerName;
	}
};

USTRUCT()
struct FUAFPhaseTypeDescription
{
	GENERATED_BODY()

	// Name of this Phase Type
	UPROPERTY(Category=Properties, EditAnywhere)
	FName PhaseId;

	// Canonical values for each Sync marker included in this Phase Type
	// Each marker should have a single entry, with a phase value between 0 and 1
	UPROPERTY(Category=Properties, EditAnywhere)
	TArray<FUAFCanonicalPhaseMarker> Markers;	
};

// Asset to hold all UAF Synchronization Phase Types
UCLASS()
class UUAFSynchronizationSettings : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(Category=Properties, EditAnywhere)
	TArray<FUAFPhaseTypeDescription> PhaseTypeDescriptions;
};
	
UENUM()
enum class EUAFPhaseCoherence : uint8
{
	Coherent = 0,
	LeftIncoherent = 1, // segment arriving at this point is not defined and thus incoherent
	RightIncoherent = 2, // segment leaving this point is not defined and thus incoherent
};

// Entry in a Phase Function for a sequence
// Maps a time in the sequence to a Phase value, and includes the source Sync Marker name for debugging purposes
USTRUCT()
struct FUAFPhaseTrackPoint
{
	GENERATED_BODY()

	UPROPERTY(Category=Properties, VisibleAnywhere)
	float Time = 0;

	UPROPERTY(Category=Properties, VisibleAnywhere)
	float Phase = 0;
	
	// todo: this property will mark segments in the animation where there is no valid phase data
	// UPROPERTY(Category=Properties, VisibleAnywhere)
	// EUAFPhaseCoherence Coherence = EUAFPhaseCoherence::Coherent;

#if WITH_EDITORONLY_DATA
	UPROPERTY(Category=Properties, VisibleAnywhere)
	FName SyncMarkerName;
#endif
};
	
// struct for caching
struct FUAFPhaseTrackCache
{
	// Caching the index of the marker which our current time is just after (could add extra data like the previously looked up time/phase)
	// default 0 -> search from first marker initially
	uint32 LastMarkerIndex = 0;
};

// Phase Track is a peicewise linear function which maps Time to Phase, for a particular Phase Id
// Phase Ids can be for example "Foot Phase" and include L/R markers at phase 0.0 / 0.5
// The Phase Track for a particular sequence would then have a Phase value of N.5 at each R marker time (where N=0 for the first R marker, and +1 for each following)
USTRUCT()
struct FUAFPhaseTrack
{
	GENERATED_BODY()
		
	float FindPhaseForTime(float Time, FUAFPhaseTrackCache& Cache) const;
	float GetPhaseVelocity(float CurrentTime, float DeltaTime, FUAFPhaseTrackCache& Cache) const;
	float FindNextTimeForPhase(float &InOutPhase, bool bReverse, FUAFPhaseTrackCache& Cache) const;

	// Phase Identifier (from FPhaseTypeDescription::PhaseId)
	UPROPERTY(Category=Properties, VisibleAnywhere)
	FName PhaseId;

	// Sample points
	UPROPERTY(Category=Properties, VisibleAnywhere)
	TArray<FUAFPhaseTrackPoint> Points;
	
	UPROPERTY(Category=Properties, VisibleAnywhere)
	bool bLooping = false;
private:
	float FitInTimeline(float Time) const;
	int32 FindIndexForTime(float Time, uint32 StartIndex) const;
	int32 FindIndexForAbsolutePhase(float Phase, uint32 StartIndex, int SearchDirection = 1) const;
	int32 FindNextIndexForPhase(float Phase, uint32 StartIndex, float& OutTargetPhase) const;
	int32 FindPrevIndexForPhase(float Phase, uint32 StartIndex, float& TargetPhase) const;
};

// All Sync data for a particular AnimSequence.  One Phase track per Phase Type included in the Anim Sequence (based on which Markers it contains)
UCLASS()
class UUAFSynchronizationData : public UAnimMetaData
{
	GENERATED_BODY()

public:
	
#if WITH_EDITORONLY_DATA
	UE_API void BuildSyncData(UUAFSynchronizationSettings* Settings);
#endif

	UPROPERTY(Category=Properties, VisibleAnywhere)
	TArray<FUAFPhaseTrack> PhaseTracks;
};

}

#undef UE_API
