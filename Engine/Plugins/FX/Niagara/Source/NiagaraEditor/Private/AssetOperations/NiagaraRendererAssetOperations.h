// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

class UNiagaraRendererProperties;
class UNiagaraStatelessEmitter;
struct FVersionedNiagaraEmitter;

namespace UE::Niagara::AssetOperations
{
	/** Tests the selected emitter's parent using the renderer's merge identity. */
	bool HasBaseRenderer(const FVersionedNiagaraEmitter& Emitter, const UNiagaraRendererProperties* Renderer);

	/** Requires membership and a different final index in [0, NumRenderers). Callers apply any inheritance authoring restrictions. */
	bool CanMoveRenderer(const FVersionedNiagaraEmitter& Emitter, const UNiagaraRendererProperties* Renderer, int32 NewIndex);
	bool CanMoveRenderer(const UNiagaraStatelessEmitter* Emitter, const UNiagaraRendererProperties* Renderer, int32 NewIndex);

	/**
	 * Returns true only for a reorder; rejected and unchanged requests have no edit effects. Inheritance does not restrict native moves.
	 * Uses GetEmitterData version resolution. Suppressing the transaction retains Modify and native notifications.
	 * Standard emitter notifications precede the native binding rebuild, which completes before returning.
	 */
	bool MoveRenderer(const FVersionedNiagaraEmitter& Emitter, UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bShouldTransact = true);
	bool MoveRenderer(UNiagaraStatelessEmitter* Emitter, UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bShouldTransact = true);
}
