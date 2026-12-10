// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

SHADERRUNTIME_API DECLARE_LOG_CATEGORY_EXTERN(LogShaderRuntime, Log, All)

SHADERRUNTIME_API bool IsShaderRuntimeMaterializationEnabled();
SHADERRUNTIME_API bool IsShaderRuntimeGroupCompressionEnabled();
SHADERRUNTIME_API bool IsShaderRuntimeByteAlignmentEnabled();
