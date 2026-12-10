// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LayeredMove.h"
#include "MoverTypes.h"
#include "MoverInputCmdContext.h"
#include "NetworkPredictionReplicationProxy.h"
#include "Containers/StringFwd.h"
#include "Serialization/Archive.h"
#include "UObject/ObjectMacros.h"
#include "MoveLibrary/RollbackBlackboardWrappers.h"
#include "MovementModifier.h"
#include "UObject/ObjectPtr.h"
#include "LayeredMoveGroup.h"
#include "MovementModifierLogic.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Misc/StringBuilder.h"
#include "Misc/UEOps.h"
#include "Templates/IsArrayOrRefOfTypeByPredicate.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "UObject/NameTypes.h"
#include "UObject/UnrealNames.h"
#include "StructUtils/InstancedStruct.h"
#include "GameplayTagContainer.h"
#include "String/FormatStringSan.h"
#include "UObject/StructOpsTypeTraits.h"
#include "MoverSyncState.generated.h"

class UObject;

/** State we are evolving frame to frame and keeping in sync (frequently changing). It is composed of a collection of typed structs 
 *  that can be customized per project. Mover actors are required to have FMoverDefaultSyncState as one of these structs.
 */
USTRUCT(BlueprintType)
struct FMoverSyncState
{
	GENERATED_BODY()

public:

	// The mode we ended up in from the prior frame, and which we'll start in during the next frame
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = Mover)
	FName MovementMode;

	// Additional moves influencing our proposed motion
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = Mover)
	FLayeredMoveGroup LayeredMoves;

	// Additional moves influencing our proposed motion
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = Mover)
	FLayeredMoveInstanceGroup LayeredMoveInstances;

	// Additional modifiers influencing our simulation
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = Mover)
	FMovementModifierGroup MovementModifiers;

	// Active instanced modifiers influencing our simulation. Queued activations are held by the simulation, not here.
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = Mover)
	FMovementModifierInstanceGroup InstancedMovementModifiers;

	UPROPERTY(BlueprintReadWrite, Category = Mover)
	FMoverDataCollection SyncStateCollection;

	FMoverSyncState()
	{
		MovementMode = NAME_None;
	}

	bool HasSameContents(const FMoverSyncState& Other) const
	{
		return MovementMode == Other.MovementMode &&
			LayeredMoves.HasSameContents(Other.LayeredMoves) &&
			LayeredMoveInstances.HasSameContents(Other.LayeredMoveInstances) &&
			MovementModifiers.HasSameContents(Other.MovementModifiers) &&
			InstancedMovementModifiers.HasSameContents(Other.InstancedMovementModifiers) &&
			SyncStateCollection.HasSameContents(Other.SyncStateCollection);
	}

	UScriptStruct* GetStruct() const { return StaticStruct(); }


	void NetSerialize(const FNetSerializeParams& P)
	{
		P.Ar << MovementMode;
		LayeredMoves.NetSerialize(P.Ar);
		LayeredMoveInstances.NetSerialize(P.Ar);
		MovementModifiers.NetSerialize(P.Ar);
		InstancedMovementModifiers.NetSerialize(P.Ar);

		bool bIgnoredResult(false);
		SyncStateCollection.NetSerialize(P.Ar, P.Map, bIgnoredResult);
	}

	// UScriptStruct-level NetSerialize (TStructOpsTypeTraits::WithNetSerializer), so property replication systems
	// serialize the non-reflected group and collection contents instead of walking UPROPERTYs.
	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
	{
		NetSerialize(FNetSerializeParams(Ar, Map));
		bOutSuccess = !Ar.IsError();
		return true;
	}

	void ToString(FAnsiStringBuilderBase& Out) const
	{
		Out.Appendf("MovementMode: %s\n", TCHAR_TO_ANSI(*MovementMode.ToString()));
		Out.Appendf("Layered Moves: %s\n", TCHAR_TO_ANSI(*LayeredMoves.ToSimpleString()));
		Out.Appendf("Layered Moves: %s\n", TCHAR_TO_ANSI(*LayeredMoveInstances.ToSimpleString()));
		Out.Appendf("Movement Modifiers: %s\n", TCHAR_TO_ANSI(*MovementModifiers.ToSimpleString()));
		Out.Appendf("Instanced Movement Modifiers: %s\n", TCHAR_TO_ANSI(*InstancedMovementModifiers.ToSimpleString()));
		SyncStateCollection.ToString(Out);
	}

	bool ShouldReconcile(const FMoverSyncState& AuthorityState) const
	{
		return (MovementMode != AuthorityState.MovementMode) || 
			   SyncStateCollection.ShouldReconcile(AuthorityState.SyncStateCollection) ||
			   MovementModifiers.ShouldReconcile(AuthorityState.MovementModifiers) ||
			   InstancedMovementModifiers.ShouldReconcile(AuthorityState.InstancedMovementModifiers);
	}

	void Interpolate(const FMoverSyncState* From, const FMoverSyncState* To, float Pct)
	{
		MovementMode = To->MovementMode;
		LayeredMoves = To->LayeredMoves;
		LayeredMoveInstances = To->LayeredMoveInstances;
		MovementModifiers = To->MovementModifiers;
		InstancedMovementModifiers = To->InstancedMovementModifiers;

		SyncStateCollection.Interpolate(From->SyncStateCollection, To->SyncStateCollection, Pct);
	}

	// Resets the sync state to its default configuration and removes any
	// active or queued layered modes and modifiers
	void Reset()
	{
		MovementMode = NAME_None;
		SyncStateCollection.Empty();
		LayeredMoves.Reset();
		LayeredMoveInstances.Reset();
		MovementModifiers.Reset();
		InstancedMovementModifiers.Reset();
	}
};

template<>
struct TStructOpsTypeTraits<FMoverSyncState> : public TStructOpsTypeTraitsBase2<FMoverSyncState>
{
	enum
	{
		WithNetSerializer = true,
	};
};

// Auxiliary state that is input into the simulation (changes rarely)
USTRUCT(BlueprintType)
struct FMoverAuxStateContext
{
	GENERATED_BODY()

public:
	UScriptStruct* GetStruct() const { return StaticStruct(); }

	bool ShouldReconcile(const FMoverAuxStateContext& AuthorityState) const
	{ 
		return AuxStateCollection.ShouldReconcile(AuthorityState.AuxStateCollection); 
	}

	void NetSerialize(const FNetSerializeParams& P)
	{
		bool bIgnoredResult(false);
		AuxStateCollection.NetSerialize(P.Ar, P.Map, bIgnoredResult);
	}

	// UScriptStruct-level NetSerialize (TStructOpsTypeTraits::WithNetSerializer), so property replication systems
	// serialize the collection contents instead of walking UPROPERTYs.
	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
	{
		NetSerialize(FNetSerializeParams(Ar, Map));
		bOutSuccess = !Ar.IsError();
		return true;
	}

	void ToString(FAnsiStringBuilderBase& Out) const
	{
		AuxStateCollection.ToString(Out);
	}

	void Interpolate(const FMoverAuxStateContext* From, const FMoverAuxStateContext* To, float Pct)
	{
		AuxStateCollection.Interpolate(From->AuxStateCollection, To->AuxStateCollection, Pct);
	}

	UPROPERTY(BlueprintReadWrite, Category = Mover)
	FMoverDataCollection AuxStateCollection;
};

template<>
struct TStructOpsTypeTraits<FMoverAuxStateContext> : public TStructOpsTypeTraitsBase2<FMoverAuxStateContext>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * Contains all state data for the start of a simulation tick
 */
USTRUCT(BlueprintType)
struct FMoverTickStartData
{
	GENERATED_BODY()

	FMoverTickStartData() {}
	FMoverTickStartData(
			const FMoverInputCmdContext& InInputCmd,
			const FMoverSyncState& InSyncState,
			const FMoverAuxStateContext& InAuxState)
		:  InputCmd(InInputCmd), SyncState(InSyncState), AuxState(InAuxState)
	{
	}

	UPROPERTY(BlueprintReadOnly, Category=Mover)
	FMoverInputCmdContext InputCmd;
	UPROPERTY(BlueprintReadOnly, Category=Mover)
	FMoverSyncState SyncState;
	UPROPERTY(BlueprintReadOnly, Category=Mover)
	FMoverAuxStateContext AuxState;
};

/**
 * FMoverSimContext: contains information about the systems supporting the active simulation. This is commonly
 * passed in to in-simulation functions and events.
 * All objects are guaranteed to exist for the lifetime of any function called with FMoverSimContext as an argument.
 * Do not cache references to them, as their lifetime is not guaranteed outside of the simulation.
 */
USTRUCT(BlueprintType)
struct FMoverSimContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = Mover)
	TObjectPtr<UMoverSimulation> Simulation = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = Mover)
	mutable FRollbackBlackboardSimWrapper Blackboard;

	/** 
	 * Owner of the simulation. True type is dependent on the situation (Actor, MoverComp, SG entity, etc.)
	 * May be null when its lifetime can't be guaranteed
	 */
	UPROPERTY(BlueprintReadOnly, Category=Mover) 
	TObjectPtr<UObject> SimulationOwner = nullptr;
};

/** Parameters for layered move generation. Only valid for the duration of the callback. Do not store. */
struct FLayeredMoveGenerateMoveParams
{
	// Information about the systems supporting the active simulation
	FMoverSimContext SimContext;

	// Simulation state at the start of the substep the move is contributing to
	const FMoverTickStartData& StartState;

	// Time and frame information for the substep the move is contributing to
	FMoverTimeStep TimeStep;

	// Blackboard (old style, soon to be removed)
	UMoverBlackboard* SimBlackboard = nullptr;
};
