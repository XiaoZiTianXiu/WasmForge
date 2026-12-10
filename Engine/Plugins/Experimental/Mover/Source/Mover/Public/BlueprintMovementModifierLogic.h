// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "BlueprintMovementModifierLogic.generated.h"

#define UE_API MOVER_API

/**
 * Base class for instanced movement modifier logic written entirely in Blueprint. It implements IMoveProposer, so a Blueprint proposes
 * a move by implementing Generate Move (one that doesn't proposes nothing), and it configures tags and move priority in the class
 * defaults. The events themselves, their step handles for reading and writing the substep's state, and Get / Set Active Modifier Data
 * come from UMovementModifierLogic, which also lets Blueprintable native logic be extended in Blueprint.
 *
 * Choose the data type in the class defaults (InstancedDataStructType). It must be a native FMovementModifierInstancedData subtype,
 * since Blueprint structs can't derive from it.
 */
UCLASS(MinimalAPI, Abstract, Blueprintable, BlueprintType)
class UBlueprintMovementModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	/** Blueprint logic is never async-safe, whichever events it implements. See UMovementModifierLogic for the simulations that check. */
	virtual bool SupportsAsync() const override final { return false; }
	UE_API virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override final;

	// IMoveProposer. Natively proposes nothing; a Blueprint's Generate Move is dispatched in its place.
	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override { return false; }
	virtual uint8 GetMovePriority() const override final { return MovePriority; }

protected:
	/** Tags every activation of this logic carries, reported through the sync state's collected gameplay tags. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = Mover)
	FGameplayTagContainer GameplayTags;

	/** Priority of this logic's proposed moves, for resolving conflicting overrides: the highest wins, then the earliest to start. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = Mover)
	uint8 MovePriority = 0;
};

#undef UE_API
