// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Stateless/NiagaraStatelessCommon.h"

class UNiagaraStatelessEmitterTemplate;

namespace FNiagaraStatelessEmitterTranslator
{
	void TranslateToCompute(FString& HlslOutput, UNiagaraStatelessEmitterTemplate* EmitterTemplate);
}
