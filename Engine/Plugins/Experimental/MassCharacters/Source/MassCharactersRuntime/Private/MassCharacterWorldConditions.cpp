// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterWorldConditions.h"

#include "GameFramework/Pawn.h"
#include "WorldConditionContext.h"
#include "WorldConditionSchema.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassCharacterWorldConditions)

bool FWorldConditionMassPawnBase::Initialize(const UWorldConditionSchema& Schema)
{
	const bool bSuper = Super::Initialize(Schema);
	const bool bResolveSuccess = Schema.ResolveContextDataRef<APawn>(PawnRef);
	return bSuper && bResolveSuccess;
}

#if WITH_EDITOR
FText FMassWorldConditionIsMoving::GetDescription() const
{
	return FText::FromString(FString::Printf(TEXT("%s movement speed is greater than %.2f"), *PawnRef.GetName().ToString(), SpeedThreshold));
}
#endif // WITH_EDITOR

bool FMassWorldConditionIsMoving::Initialize(const UWorldConditionSchema& Schema)
{
	bCanCacheResult = false;
	return Super::Initialize(Schema);
}

FWorldConditionResult FMassWorldConditionIsMoving::IsTrue(const FWorldConditionContext& Context) const
{
	FWorldConditionResult Result;
	const APawn* Pawn = Context.GetContextDataPtr<APawn>(PawnRef);
	if (Pawn)
	{
		const float CurrentSpeedSquared = Pawn->GetVelocity().SquaredLength();
		Result.Value = (CurrentSpeedSquared > FMath::Square(SpeedThreshold)) ? EWorldConditionResultValue::IsTrue : EWorldConditionResultValue::IsFalse;
	}

	return Result;
}
