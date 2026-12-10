// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetOperations/NiagaraRendererAssetOperations.h"

#include "Containers/Array.h"
#include "NiagaraEmitter.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScriptMergeManager.h"
#include "ScopedTransaction.h"
#include "Stateless/NiagaraStatelessEmitter.h"

#define LOCTEXT_NAMESPACE "NiagaraRendererAssetOperations"

namespace UE::Niagara::AssetOperations
{

namespace NiagaraRendererAssetOperationsLocal
{
	static bool IsValidRendererMove(const TArray<UNiagaraRendererProperties*>& Renderers, const UNiagaraRendererProperties* Renderer, int32 NewIndex)
	{
		if (Renderer == nullptr)
		{
			return false;
		}
		const int32 CurrentIndex = Renderers.IndexOfByKey(Renderer);
		return CurrentIndex != INDEX_NONE && CurrentIndex != NewIndex && Renderers.IsValidIndex(NewIndex);
	}
}

bool HasBaseRenderer(const FVersionedNiagaraEmitter& Emitter, const UNiagaraRendererProperties* Renderer)
{
	const FVersionedNiagaraEmitterData* EmitterData = Emitter.GetEmitterData();
	if (EmitterData == nullptr || Renderer == nullptr)
	{
		return false;
	}

	const FVersionedNiagaraEmitter Parent = EmitterData->GetParent();
	return Parent.Emitter != nullptr && FNiagaraScriptMergeManager::Get()->HasBaseRenderer(Parent, Renderer->GetMergeId());
}

bool CanMoveRenderer(const FVersionedNiagaraEmitter& Emitter, const UNiagaraRendererProperties* Renderer, int32 NewIndex)
{
	const FVersionedNiagaraEmitterData* EmitterData = Emitter.GetEmitterData();
	return EmitterData != nullptr && NiagaraRendererAssetOperationsLocal::IsValidRendererMove(EmitterData->GetRenderers(), Renderer, NewIndex);
}

bool CanMoveRenderer(const UNiagaraStatelessEmitter* Emitter, const UNiagaraRendererProperties* Renderer, int32 NewIndex)
{
	return Emitter != nullptr && NiagaraRendererAssetOperationsLocal::IsValidRendererMove(Emitter->GetRenderers(), Renderer, NewIndex);
}

bool MoveRenderer(const FVersionedNiagaraEmitter& Emitter, UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bShouldTransact)
{
	if (!CanMoveRenderer(Emitter, Renderer, NewIndex))
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("MoveRenderer", "Move renderer"), bShouldTransact);
	Emitter.Emitter->MoveRenderer(Renderer, NewIndex, Emitter.Version);
	return true;
}

bool MoveRenderer(UNiagaraStatelessEmitter* Emitter, UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bShouldTransact)
{
	if (!CanMoveRenderer(Emitter, Renderer, NewIndex))
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("MoveRenderer", "Move renderer"), bShouldTransact);
	Emitter->MoveRenderer(Renderer, NewIndex, FGuid());
	return true;
}

}

#undef LOCTEXT_NAMESPACE
