// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EulerTransform.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EulerTransform)

// Identity transform
const FEulerTransform FEulerTransform::Identity(FVector(0.0f), FRotator(0.0f, 0.0f, 0.0f), FVector(1.0f));
