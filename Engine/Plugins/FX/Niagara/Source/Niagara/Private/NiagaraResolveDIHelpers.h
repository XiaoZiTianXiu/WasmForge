// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/CoreMiscDefines.h"

#include "NiagaraCommon.h"
#include "NiagaraScriptRuntimeCompiledData.h"
#include "NiagaraTypes.h"

class UNiagaraDataInterface;
class UNiagaraSystem;

#if WITH_EDITORONLY_DATA

namespace FNiagaraResolveDIHelpers
{
	void ResolveDIs(UNiagaraSystem* System, TMap<FNiagaraScriptDataKey, FNiagaraScriptRuntimeCompiledData>& OutScriptRuntimeCompiledDataMap, TArray<FText>& OutErrorMessages);
}

#endif