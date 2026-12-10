// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_UAFControlRigGetScaledDeltaTime.h"

#include "UAFScaledDeltaTimeDataSource.h"
#include "Units/RigUnitContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFControlRigGetScaledDeltaTime)

FRigUnit_UAFControlRigGetScaledDeltaTime_Execute()
{
	const UUAFScaledDeltaTimeDataSource* DataSource =
		ExecuteContext.UnitContext.RequestDataSource<UUAFScaledDeltaTimeDataSource>(UUAFScaledDeltaTimeDataSource::Key);
	if (DataSource == nullptr)
	{
		ScaledDeltaTime = 0.0f;
		bValid = false;
		return;
	}

	ScaledDeltaTime = DataSource->GetScaledDeltaTime();
	bValid = true;
}
