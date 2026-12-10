// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SkinnedAssetCompiler.h"

class USkeletalMesh;
class USkeletalMeshComponent;

#if WITH_EDITOR
using FSkeletalMeshCompilingManager UE_DEPRECATED(5.1, "Use FSkinnedAssetCompilingManager instead.") = FSkinnedAssetCompilingManager;
#endif // #if WITH_EDITOR