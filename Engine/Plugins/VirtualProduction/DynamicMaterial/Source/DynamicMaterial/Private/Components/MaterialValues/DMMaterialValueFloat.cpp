// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialValues/DMMaterialValueFloat.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMaterialValueFloat)

UDMMaterialValueFloat::UDMMaterialValueFloat()
	: UDMMaterialValueFloat(EDMValueType::VT_None)
{
}

UDMMaterialValueFloat::UDMMaterialValueFloat(EDMValueType InValueType)
	: UDMMaterialValue(InValueType)
	, ValueRange(FFloatInterval(0, 0))
{
}
