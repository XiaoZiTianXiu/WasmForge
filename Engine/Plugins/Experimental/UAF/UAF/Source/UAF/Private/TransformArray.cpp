// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TransformArray.h"

namespace UE::UAF
{

const FTransform TransformAdditiveIdentity = FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);

} // namespace UE::UAF
