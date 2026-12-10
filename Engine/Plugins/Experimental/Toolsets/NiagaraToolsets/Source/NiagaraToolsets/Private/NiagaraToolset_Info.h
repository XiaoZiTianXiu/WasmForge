// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraToolset.h"
#include "StructUtils/InstancedStruct.h"
#include "NiagaraExternalSystemEditorUtilities.h"

#include "NiagaraToolset_Assets.h"

#include "NiagaraToolset_Info.generated.h"

//////////////////////////////////////////////////////////////////////////

/**
 * Niagara Toolset for general Niagara information and guidance.
 *
 * Provides:
 * - Enum value lookups
 * - General usage information
 *
 * Call these functions when you need context about Niagara types.
 */
UCLASS(Blueprintable)
class UNiagaraToolset_Info : public UNiagaraToolset
{
	GENERATED_BODY()

public:

	/**
	 * Returns information about a UEnum and all its values.
	 * ALWAYS call this when working with a UEnum type to see valid values.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "")
	static FString UEnum_Info(UEnum* Enum);
};
