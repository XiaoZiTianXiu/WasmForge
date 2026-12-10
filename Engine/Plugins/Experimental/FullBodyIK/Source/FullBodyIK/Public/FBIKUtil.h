// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Quat.h"

class URigHierarchy;
struct FRigElementKey;

namespace FBIKUtil
{
	/** Utility functions */
	FVector FULLBODYIK_API GetScaledRotationAxis(const FQuat& InQuat);
	bool FULLBODYIK_API CanCrossProduct(const FVector& Vector1, const FVector& Vector2);
	bool FULLBODYIK_API GetBoneChain(URigHierarchy* Hierarchy, const FRigElementKey& Root, const FRigElementKey& Current, TArray<FRigElementKey>& ChainIndices);
};
