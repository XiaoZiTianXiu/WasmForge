// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "ConstraintsTabRestoreState.generated.h"

UENUM()
enum class EControlRigConstrainTab : uint8
{
	Spaces,
	Constraints,
	Snapper
};

USTRUCT()
struct FControlRigConstraintsTabRestoreState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bWasOpen = false;

	UPROPERTY() 
	EControlRigConstrainTab LastOpenInlineTab = EControlRigConstrainTab::Spaces;
};