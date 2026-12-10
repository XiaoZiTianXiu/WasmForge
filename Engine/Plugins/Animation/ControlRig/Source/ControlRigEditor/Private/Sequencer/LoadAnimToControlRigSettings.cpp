// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoadAnimToControlRigSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LoadAnimToControlRigSettings)

ULoadAnimToControlRigSettings::ULoadAnimToControlRigSettings(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	Reset();
}

void ULoadAnimToControlRigSettings::PostLoad()
{
	Super::PostLoad();

	// Migrate the deprecated bReduceKeys bool onto the new ReduceType enum.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (bReduceKeys && ReduceType == EControlRigReduceKeysType::None)
	{
		ReduceType = EControlRigReduceKeysType::SmartReduce;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

void ULoadAnimToControlRigSettings::Reset()
{
	ReduceType = EControlRigReduceKeysType::None;
	SmartReduce.Reset();
	BakeInterval = FFrameNumber(2);
	bUseCustomTimeRange = false;
	bOntoSelectedControls = false;
	bResetControls = false;

}

