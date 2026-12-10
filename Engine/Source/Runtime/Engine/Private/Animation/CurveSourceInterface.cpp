// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/CurveSourceInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CurveSourceInterface)

const FName ICurveSourceInterface::DefaultBinding("Default");

UCurveSourceInterface::UCurveSourceInterface(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

