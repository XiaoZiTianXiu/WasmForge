// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ShaderFingerprint.h"

/**
 * Generic string / fingerprint utilities shared by ShaderFormat backends.
 */
namespace UE::ShaderCompilerCommon
{
	SHADERCOMPILERCOMMON_API bool StartsWithAny(FStringView S, TArrayView<FStringView> Prefixes);
	SHADERCOMPILERCOMMON_API bool EndsWithAny(FStringView S, TArrayView<FStringView> Suffixes);
	SHADERCOMPILERCOMMON_API FStringView SkipUntilNextLine(FStringView Source);

	SHADERCOMPILERCOMMON_API FStringView ExtractWordAtOffset(FStringView Str, int32 Offset);

	SHADERCOMPILERCOMMON_API uint64 XxHash64String(FStringView Input);

	SHADERCOMPILERCOMMON_API FShaderFingerprint::EShaderType ShaderTypeFromString(FStringView S);
}

