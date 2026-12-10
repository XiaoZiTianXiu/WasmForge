// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UNiagaraRendererProperties;
class FNiagaraEmitterInstance;

namespace NiagaraDynamicMaterialParameterUtils
{
	/**
	 * Collects unique base UMaterial* objects from an array of renderer properties.
	 * Materials are resolved via UMaterialInterface::GetBaseMaterial and deduplicated.
	 */
	TArray<UMaterial*> GetMaterialsFromRenderers(TArrayView<UNiagaraRendererProperties* const> Renderers, const FNiagaraEmitterInstance* EmitterInstance);

	/**
	 * Searches the given materials for a UMaterialExpressionDynamicParameter node
	 * whose ParameterIndex matches InParameterIndex, and returns the default value
	 * for InParameterChannel (0=R, 1=G, 2=B, 3=A) from the node's DefaultValue.
	 */
	TOptional<float> GetDynamicParameterDefaultValue(TArrayView<UMaterial* const> Materials, int32 InParameterIndex, int32 InParameterChannel);
}
