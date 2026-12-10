// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"

class FName;

namespace UE::Mutable::Private
{
class FMesh;

/**  */
extern void MeshTransformWithBoneInline(FMesh* Mesh, const FMatrix44f& Transform, FName BoneName, const float Threshold, const bool bTransformBonePose);

}
