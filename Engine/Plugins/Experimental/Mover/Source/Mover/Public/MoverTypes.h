// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/StringBuilder.h"
#include "Engine/HitResult.h"
#include "MoverLog.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MoverDataCollection.h"
#include "NativeGameplayTags.h"
#include "MoverTypes.generated.h"

#define UE_API MOVER_API

// Gameplay tags
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsOnGround);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsInAir);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsFalling);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsFlying);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsSwimming);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsCrouching);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_IsNavWalking);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_AnimRootMotion);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_SkipAnimRootMotion);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_SkipVerticalAnimRootMotion);
MOVER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Mover_DisableLanding);

/**
 * Identifies a single activation of an instanced Mover feature, such as an instanced movement modifier.
 *
 * Instanced features live in the sync state, which is deep-copied for prediction and rollback, so pointer
 * identity is useless for referring to an activation that has already been snapshotted. The handle is copied
 * along with the activation instead, which is what makes a cancel request issued at queue time still resolve
 * after the simulation has rewound and replayed.
 *
 * Handles are local to one client or server process: they are not replicated, and they are deliberately not
 * part of any activation's equality comparison, since a locally minted id would otherwise read as a state
 * divergence from the authority and provoke a needless correction.
 */
USTRUCT(BlueprintType)
struct FMoverInstanceHandle
{
	GENERATED_BODY()

	FMoverInstanceHandle() = default;

	/**
	 * Mints a new handle unique within this process. Ids come from a 64-bit counter, so a repeat would take centuries of
	 * continuous activations. Safe to call from any thread.
	 */
	static UE_API FMoverInstanceHandle Generate();

	bool IsValid() const { return Id != InvalidId; }
	void Invalidate() { Id = InvalidId; }

	bool operator==(const FMoverInstanceHandle& Other) const { return Id == Other.Id; }
	bool operator!=(const FMoverInstanceHandle& Other) const { return !(*this == Other); }

	FString ToString() const { return FString::Printf(TEXT("%llu"), Id); }

	friend uint32 GetTypeHash(const FMoverInstanceHandle& Handle) { return ::GetTypeHash(Handle.Id); }

private:
	/** Reserved to mean "no activation", so a default-constructed handle never matches a real one. */
	static constexpr uint64 InvalidId = 0;

	UPROPERTY()
	uint64 Id = InvalidId;
};

/** List of Mover tick phases where different parts of work are being performed */
UENUM(BlueprintType)
enum class EMoverTickPhase : uint8
{
	Invalid = 0             UMETA(Hidden),

	/** This tick is where an input for the next movement step is authored */
	ProduceInput = 1        UMETA(DisplayName = "ProduceInput"),

	/** This tick is where movement based on {input, state} is simulated, to produce a new state */
	SimulateMovement = 2    UMETA(DisplayName = "SimulateMovement"),

	/** This tick is where the newest simulation state is applied to the actor and its components */
	ApplyState = 3          UMETA(DisplayName = "ApplyState")
};

/** List of tick dependency order of execution relative to the Mover tick function. */
UENUM(BlueprintType)
enum class EMoverTickDependencyOrder : uint8
{
	Before = 0,
	After = 1,
};

/** Options for how to handle smoothing frame data from the backend. Typically this is for advancing the simulation at a lower or fixed rate versus the game thread/render rate. */
UENUM(BlueprintType)
enum class EMoverSmoothingMode : uint8
{
	/** Smoothed frames will be ignored */
	None,

	/** Use the smoothed state data to offset the visual root component only, without smoothing the root moving component or any other state data */
	VisualComponentOffset,
};

/** Options for how simulations are driven */
UENUM(BlueprintType)
enum class EMoverOperationalMode : uint8
{
	/** Default behavior with the movement simulation in control of the actor using server authority + local prediction */
	Active = 0,

	/** Movement control is ceded to another party, such as a cutscene system. Movement is replicated, but no simulation will run and no corrections will occur */
	ExternalControl,

	/** Movement is simulated locally, but no corrections will occur. NOT YET IMPLEMENTED. */
	LocalOnly UMETA(Hidden),

	/** Movement simulation is totally disabled, with no replication. NOT YET IMPLEMENTED. */
	Disabled UMETA(Hidden),
};



// Struct to hold params for when an impact happens. This contains all of the data for impacts including what gets passed to the FMover_OnImpact delegate
USTRUCT(BlueprintType, meta = (DisplayName = "Impact Data"))
struct FMoverOnImpactParams
{
	GENERATED_BODY()
	
	UE_API FMoverOnImpactParams();
	
	UE_API FMoverOnImpactParams(const FName& ModeName, const FHitResult& Hit, const FVector& Delta);
	
	// Name of the movement mode this actor is currently in at the time of the impact
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	FName MovementModeName;
	
	// The hit result of the impact
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	FHitResult HitResult;

	// The original move that was being performed when the impact happened
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	FVector AttemptedMoveDelta;
};

// Struct containing additional context about an event occurrence, such as what led to it
USTRUCT(BlueprintType)
struct FMoverEventContext
{
	GENERATED_BODY()

	UE_API FMoverEventContext();
	UE_API FMoverEventContext(const FMoverTimeStep& InEventTime);

	// Simulation time that this event occurred (in server simulation timespace)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	double EventTimeMs = -1.0;

	// Server frame that this event occurred
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	int32 ServerFrame = INDEX_NONE;

	// Did this event occur while resimulating a past sim frame?
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	uint8 bIsDuringResimulation : 1 = 0;

	// Did this event occur during the instant that the simulation rolled back to an earlier state? Note this is different than during resim. See also @bIsDuringResimulation
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	uint8 bIsCausedByRollback : 1 = 0;
};

// A time that can be a frame count or a floating point value.
// When time advances in fixed time steps a frame count will be provided to allow for exact time arithmetic
// A floating point time will also be provided in milliseconds
// When time advances in variable time steps, the frame count will be INDEX_NONE (-1) and only the floating point time will be valid
USTRUCT(BlueprintType)
struct FMoverTime
{
	GENERATED_BODY()

	FString ToString() const
	{
		return (FrameCount != INDEX_NONE) ? FString::Printf(TEXT("FrameCount = %d, TimeMs = %.3f"), FrameCount, TimeMs) : FString::Printf(TEXT("TimeMs = %.3f"), TimeMs);
	}

	// Returns elapsed time in seconds from this time to Other.
	// In fixed time steps (FrameCount != INDEX_NONE), uses integer frame arithmetic for exactness.
	// (but intra step time differences, smaller than FixedFrameDtSeconds, will have to use other functions)
	// In variable time steps (FrameCount == INDEX_NONE), uses floating-point ms arithmetic.
	double ElapsedSecondsTo(const FMoverTime& Other, double FixedFrameDtSeconds) const
	{
		if (FrameCount != INDEX_NONE)
			return (double)(Other.FrameCount - FrameCount) * FixedFrameDtSeconds;
		else
			return (Other.TimeMs - TimeMs) * 0.001;
	}

	// Number of fixed time steps that have occurred since time 0. Only valid when time advances in fixed time steps.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Mover)
	int32 FrameCount=INDEX_NONE;

	// Time in milliseconds. In fixed time steps this should always be equal to FrameCount * Duration of a Fixed Time Step
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Mover)
	double TimeMs=-1.0;
};


USTRUCT(BlueprintType)
struct FMoverTimeStep
{
	GENERATED_BODY()
	

	// The server simulation frame this timestep is associated with. This is the frame that's being worked on now.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Mover)
	int32 ServerFrame=INDEX_NONE;

	// Starting simulation time (in server simulation timespace)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Mover)
	double BaseSimTimeMs=-1.0;

	// The delta time step for this tick
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Mover)
	float StepMs=1.0;

	// Indicates whether this time step is re-simulating based on prior inputs, such as during a correction
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category=Mover)
	uint8 bIsResimulating : 1 = 0;

	// If resimulating, is this the first frame after the rollback?
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category=Mover)
	uint8 bIsFirstResimFrame : 1 = 0;

	// Returns an FMoverTime representing the start of this time step.
	// Both FrameCount and TimeMs are always populated; ElapsedSecondsTo uses whichever is appropriate
	// based on the reference FMoverTime's FrameCount (INDEX_NONE = variable dt, otherwise fixed dt).
	FMoverTime ToStartTime() const
	{
		FMoverTime T;
		T.FrameCount = ServerFrame;
		T.TimeMs = BaseSimTimeMs;
		return T;
	}

	// Returns an FMoverTime representing the start of the next step.
	// With regard to time difference calculation, it also represents the time at the end of the current 
	// step, but with a frame count incremented by one. Otherwise the distance between ToStartTime and
	// ToNextTime in async mode would be 0, since it base time arithmetic on frame counts.
	FMoverTime ToNextTime() const
	{
		FMoverTime T;
		T.FrameCount = ServerFrame + 1;
		T.TimeMs = BaseSimTimeMs + (double)StepMs;
		return T;
	}
};



/** Info about data collection types that should always be present, and how they should propagate from one frame to the next */
USTRUCT(BlueprintType, meta = (DisplayName = "Persistent Data Settings"))
struct FMoverDataPersistence
{
	GENERATED_BODY()

	FMoverDataPersistence() {}

	FMoverDataPersistence(UScriptStruct* TypeToPersist, bool bShouldCopyBetweenFrames) 
	{
		RequiredType = TypeToPersist;
		bCopyFromPriorFrame = bShouldCopyBetweenFrames;
	}

	// The type that should propagate between frames
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover, meta=(MetaStruct="/Script/Mover.MoverDataStructBase"))
	TObjectPtr<UScriptStruct> RequiredType = nullptr;

	// If true, values will be copied from the prior frame. Otherwise, they will be default-initialized.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	bool bCopyFromPriorFrame = true;
};

// Information about a change in movement mode
struct FMovementModeChangeRecord
{
	FName ModeName;
	FName PrevModeName;
	uint32 Frame;
	double SimTimeMs;
};



// Blueprint helper functions for working with a Mover data collection
UCLASS(MinimalAPI)
class UMoverDataCollectionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	* Add a data struct to the collection, overwriting an existing one with the same type
	* @param SourceAsRawBytes		The data struct instance to add by copy, which must be a FMoverDataStructBase sub-type
	*/
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Data", meta = (CustomStructureParam = "SourceAsRawBytes", AllowAbstract = "false", DisplayName = "Add Data To Collection"))
	static UE_API void K2_AddDataToCollection(UPARAM(Ref) FMoverDataCollection& Collection, UPARAM(DisplayName="Struct To Add") const int32& SourceAsRawBytes);

	/**
	 * Retrieves data from a collection, by writing to a target instance if it contains one of the matching type.  Changes must be written back using AddDataToCollection.
	 * @param DidSucceed			Flag indicating whether data was actually written to target struct instance
	 * @param TargetAsRawBytes		The data struct instance to write to, which must be a FMoverDataStructBase sub-type
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Data", meta = (CustomStructureParam = "TargetAsRawBytes", AllowAbstract = "false", DisplayName = "Get Data From Collection"))
	static UE_API void K2_GetDataFromCollection(bool& DidSucceed, UPARAM(Ref) const FMoverDataCollection& Collection, UPARAM(DisplayName = "Out Struct") int32& TargetAsRawBytes);

	/**
	* Clears all data from a collection
	*/
	UFUNCTION(BlueprintCallable, Category = "Mover|Data", meta=(DisplayName = "Clear Data From Collection"))
	static UE_API void ClearDataFromCollection(UPARAM(Ref) FMoverDataCollection& Collection);

private:
	DECLARE_FUNCTION(execK2_AddDataToCollection);
	DECLARE_FUNCTION(execK2_GetDataFromCollection);
};

#undef UE_API
