// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"

#include "WorldPartitionCheckMessage.generated.h"

/**
 * Kind of World Partition problem: one per streaming generation error handler callback (IStreamingGenerationErrorHandler), which Map Check reports,
 * then the problems the Repair Errors button of the Scene Outliner repairs.
 */
UENUM(BlueprintType)
enum class EWorldPartitionCheckErrorType : uint8
{
	None,
	InvalidRuntimeGrid,
	InvalidReference,
	InvalidReferenceGridPlacement,
	InvalidReferenceDataLayers,
	InvalidWorldReference,
	InvalidReferenceRuntimeGrid,
	DataLayersLoadFilterMismatch,
	InvalidReferenceDataLayerAsset,
	InvalidDataLayerAssetType,
	DataLayerHierarchyTypeMismatch,
	InvalidWorldDataLayersReference,
	DataLayerAssetConflict,
	ActorNeedsResave,
	LevelInstanceInvalidWorldAsset,
	InvalidActorFilterReference,
	InvalidHLODLayer,
	UnsupportedHLODLayer,
	RejectedActorDescViewMutator,
	/** The persistent level saves its actors in the level file instead of their own files. */
	NotUsingExternalActors,
	/** The world data layers actor was created when the world was loaded and was never saved. */
	WorldDataLayersNotSaved,
	/** An actor file of the world can't be used, for example because its class is missing or its actor guid is duplicated. */
	InvalidActorFile
};

/** Severity of a World Partition problem; Map Check performance warnings are reported as warnings. */
UENUM(BlueprintType)
enum class EWorldPartitionCheckSeverity : uint8
{
	Error,
	Warning,
	Info
};

/** A World Partition problem, as reported by Map Check or by the Scene Outliner. */
USTRUCT(BlueprintType)
struct FWorldPartitionCheckMessage
{
	GENERATED_BODY()

	/** Kind of problem, which tells which of the other fields are set. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	EWorldPartitionCheckErrorType ErrorType = EWorldPartitionCheckErrorType::None;

	/** Severity of the Map Check entry; the problems the Scene Outliner shows are errors. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	EWorldPartitionCheckSeverity Severity = EWorldPartitionCheckSeverity::Error;

	/** Same text as the Map Check entry, without the severity prefix, or as the Scene Outliner warning. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FString Message;

	/** Actor with the problem; invalid for problems that aren't about a known actor, such as data layer ones and invalid actor files. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FGuid ActorGuid;

	/** Actor with the problem, including the actor of an invalid actor file; empty for problems that aren't about an actor. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FSoftObjectPath ActorPath;

	/** Package of the actor with the problem: its external actor file, the invalid actor file itself, or the level when the actor is saved in it; None for problems that aren't about an actor. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FName ActorPackage;

	/** Actor referenced by the actor with the problem, for reference problems; invalid otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FGuid ReferencedActorGuid;

	/** Actor referenced by the actor with the problem, for reference problems; empty otherwise, or when the referenced actor doesn't exist. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FSoftObjectPath ReferencedActorPath;

	/** Object involved in the problem that isn't an actor, such as the data layer instance with the problem or the HLOD layer an actor uses; empty otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FSoftObjectPath ObjectPath;
};
