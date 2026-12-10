// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ShaderRuntimeCommon.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY(LogShaderRuntime);

static TAutoConsoleVariable<bool> CVarShaderRuntimeMaterializationEnabled(
	TEXT("r.ShaderRuntime.Materialization.Enabled"),
	false,
	TEXT("If true, enables de-materialization of io-store shaders for reduced shader sizes")
);

static TAutoConsoleVariable<bool> CVarShaderRuntimeGroupCompressionEnabled(
	TEXT("r.ShaderRuntime.GroupCompression.Enabled"),
	false,
	TEXT("If true, enables runtime group compression for reduced shader sizes")
);

static TAutoConsoleVariable<bool> CVarShaderRuntimeByteAlignmentEnabled(
	TEXT("r.ShaderRuntime.ByteAlignment.Enabled"),
	true,
	TEXT("If true, attempts to align shader instructions/records to bytes for improved Oodle compression, this requires Materialization.")
);

bool IsShaderRuntimeMaterializationEnabled()
{
	return CVarShaderRuntimeMaterializationEnabled->GetBool();
}

bool IsShaderRuntimeGroupCompressionEnabled()
{
	return CVarShaderRuntimeGroupCompressionEnabled->GetBool();
}

bool IsShaderRuntimeByteAlignmentEnabled()
{
	return CVarShaderRuntimeByteAlignmentEnabled->GetBool();
}
