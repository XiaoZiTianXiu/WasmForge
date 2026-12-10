// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestObject.h"
#include "MoverDataModelTypes.h"
#include "MoverTestTypes.h"
#include "MoveForwardMode.h"
#include "TurnClockwiseMode.h"
#include "Engine/World.h"

UMoverTestObject::UMoverTestObject()
{
	// Create test movement modes
	UMoveForwardMode* ForwardMode = CreateDefaultSubobject<UMoveForwardMode>(TEXT("MoveForwardMode"));
	MovementModes.Add(MoveForwardModeName, ForwardMode);

	UTurnClockwiseMode* TurnMode = CreateDefaultSubobject<UTurnClockwiseMode>(TEXT("TurnClockwiseMode"));
	MovementModes.Add(TurnClockwiseModeName, TurnMode);
}

void UMoverTestObject::BeginDestroy()
{
	Super::BeginDestroy();
}

void UMoverTestObject::ProduceInput_Implementation(int32 SimTimeMs, FMoverInputCmdContext& InputCmdResult)
{
	FTestMoveInputs& MoveInputs = InputCmdResult.InputCollection.FindOrAddMutableDataByType<FTestMoveInputs>();
	MoveInputs.WantsToMovePct = WantsToMovePct;
	MoveInputs.WantsToTurnPct = WantsToTurnPct;

	if (bWantsToJump)
	{
		FCharacterDefaultInputs& CharacterInputs = InputCmdResult.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>();
		CharacterInputs.bIsJumpPressed = true;
		CharacterInputs.bIsJumpJustPressed = true;
	}
}
