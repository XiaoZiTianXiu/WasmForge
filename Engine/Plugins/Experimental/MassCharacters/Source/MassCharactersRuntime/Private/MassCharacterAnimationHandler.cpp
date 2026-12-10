// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterAnimationHandler.h"

#include "GameFramework/Character.h"
#include "MassCharacterWorldConditions.h"
#include "MassSkinnedMeshRepresentationTypes.h"
#include "WorldConditionBase.h"
#include "WorldConditionContext.h"

FMassCharacterAnimationCondition::FMassCharacterAnimationCondition()
{
	Conditions.SetSchemaClass(UMassCharacterAnimationWorldConditionSchema::StaticClass());
}

UMassCharacterAnimationWorldConditionSchema::UMassCharacterAnimationWorldConditionSchema()
{
	PawnRef = AddContextDataDesc(TEXT("PawnRef"), ACharacter::StaticClass(), EWorldConditionContextDataType::Dynamic);
}

bool UMassCharacterAnimationWorldConditionSchema::IsStructAllowed(const UScriptStruct* InScriptStruct) const
{
	return Super::IsStructAllowed(InScriptStruct)
		|| InScriptStruct->IsChildOf(TBaseStructure<FWorldConditionCommonBase>::Get())
		|| InScriptStruct->IsChildOf(TBaseStructure<FWorldConditionCommonActorBase>::Get())
		|| InScriptStruct->IsChildOf(TBaseStructure<FWorldConditionMassPawnBase>::Get());
}

uint8 UMassCharacterWorldConditionAnimationHandler::GetAnimationForActor(const AActor* TargetActor)
{
	const ACharacter* TargetCharacter = Cast<ACharacter>(TargetActor);
	if (TargetCharacter != nullptr)
	{
		// Update animations
		static UMassCharacterAnimationWorldConditionSchema* SchemaCDO;
		if (!SchemaCDO)
		{
			SchemaCDO = Cast<UMassCharacterAnimationWorldConditionSchema>(UMassCharacterAnimationWorldConditionSchema::StaticClass()->GetDefaultObject());
		}

		if (SchemaCDO)
		{
			// context for world condition checking
			FWorldConditionContextData WorldConditionContextData;
			WorldConditionContextData.SetSchema(*SchemaCDO);
			WorldConditionContextData.SetContextData(SchemaCDO->PawnRef, TargetCharacter);

			FWorldConditionQueryState WorldConditionQueryState;
			for (const FMassCharacterAnimationCondition& AnimCondition : AnimationConditions)
			{
				WorldConditionQueryState.Initialize(*TargetCharacter, AnimCondition.Conditions);

				const FWorldConditionContext ConditionContext = FWorldConditionContext(WorldConditionQueryState, WorldConditionContextData);
				ensure(ConditionContext.Activate());
				bool bIsTrue = ConditionContext.IsTrue();
				ConditionContext.Deactivate();

				if (bIsTrue)
				{
					return AnimCondition.AnimationIndex;
				}
			}
		}
	}

	return 0;
}

void UMassCharacterWorldConditionAnimationHandler::GetBlendSpaceLayersForActor(const AActor* TargetActor, TArray<FMassBlendSpaceLayerData>& OutLayers)
{
	BlueprintGetBlendSpaceLayersForActor(TargetActor, OutLayers);
}

void UMassCharacterWorldConditionAnimationHandler::GetManualLayersForActor(const AActor* TargetActor, TArray<FMassManualLayerData>& OutLayers)
{
	BlueprintGetManualLayersForActor(TargetActor, OutLayers);
}

