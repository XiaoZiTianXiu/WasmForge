// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Logging/StructuredLog.h"

DECLARE_LOG_CATEGORY_EXTERN(LogPlainPropsEngine, Log, All);

namespace PlainProps::UE
{
	enum class EBindMode : uint8;

	void CustomBindEngineTypes(EBindMode Mode);
	void CustomBindAnimationTypes(EBindMode Mode);
	void CustomBindNiagaraTypes(EBindMode Mode);
	void CustomBindBlueprintTypes(EBindMode Mode);

} // namespace PlainProps::UE
