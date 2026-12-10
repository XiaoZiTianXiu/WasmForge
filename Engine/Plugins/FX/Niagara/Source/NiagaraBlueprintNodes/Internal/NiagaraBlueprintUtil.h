// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraTypes.h"
#include "EdGraph/EdGraphPin.h"

class FNiagaraBlueprintUtil
{
public:
	/**
	Attempts to convert the existing Niagara type to a matching type for BP pins
	*/
	static NIAGARABLUEPRINTNODES_API FEdGraphPinType TypeDefinitionToBlueprintType(const FNiagaraTypeDefinition& TypeDef);
};
