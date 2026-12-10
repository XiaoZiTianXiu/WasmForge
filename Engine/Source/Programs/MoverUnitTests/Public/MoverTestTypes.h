// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoverTypes.h"
#include "MoverTestTypes.generated.h"

/** Shared mode name constants */
extern const FName MoveForwardModeName;
extern const FName TurnClockwiseModeName;

/**
 * Minimal input struct for Mover test objects.
 */
USTRUCT(BlueprintType)
struct FTestMoveInputs : public FMoverDataStructBase
{
	GENERATED_BODY()

	/** Movement intent, in the range [-1, 1]. Positive = forward, negative = backward. */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = MoverTest, meta = (ClampMin = "-1.0", ClampMax = "1.0", ForceUnits = "x"))
	float WantsToMovePct = 0.0f;

	/** Turn intent, in the range [-1, 1]. Positive = clockwise (right), negative = counter-clockwise (left). */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = MoverTest, meta = (ClampMin = "-1.0", ClampMax = "1.0", ForceUnits = "x"))
	float WantsToTurnPct = 0.0f;

	FTestMoveInputs() = default;
	virtual ~FTestMoveInputs() = default;

	bool operator==(const FTestMoveInputs& Other) const
	{
		return FMath::IsNearlyEqual(WantsToMovePct, Other.WantsToMovePct) &&
		   FMath::IsNearlyEqual(WantsToTurnPct, Other.WantsToTurnPct);
	}

	bool operator!=(const FTestMoveInputs& Other) const { return !operator==(Other); }

	// ── FMoverDataStructBase overrides ──────────────────────
	virtual FMoverDataStructBase* Clone() const override;
	virtual bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess) override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual void ToString(FAnsiStringBuilderBase& Out) const override;
	virtual bool ShouldReconcile(const FMoverDataStructBase& AuthorityState) const override;
	virtual void Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct) override;
	virtual void Merge(const FMoverDataStructBase& From) override;
	virtual void Decay(float DecayAmount) override;
};

template<>
struct TStructOpsTypeTraits<FTestMoveInputs> : public TStructOpsTypeTraitsBase2<FTestMoveInputs>
{
	enum
	{
		WithNetSerializer = true,
		WithCopy = true
	};
};
