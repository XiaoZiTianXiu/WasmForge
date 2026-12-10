// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraSystem.h"
#include "NiagaraSystemEmitterState.h"

namespace FNiagaraSystemStateDataResolver
{
	TOptional<FNiagaraSystemStateData> TryResolve(const UNiagaraSystem& System);
}
