// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraCommon.h"

class UNiagaraEmitter;
class UNiagaraSystem;
struct FVersionedNiagaraEmitterData;

namespace FNiagaraComponentSettings
{
	extern void UpdateSettings();
	extern void RequestUpdateSettings(IConsoleVariable*);
	extern NIAGARA_API bool IsSystemAllowedToRun(const UNiagaraSystem* System);
	extern NIAGARA_API bool IsEmitterAllowedToRun(const FVersionedNiagaraEmitterData& EmitterData, const UNiagaraEmitter& NiagaraEmitter, const FGuid& EmitterHandleId);
};
