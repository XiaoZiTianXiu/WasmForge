// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraRenderer.h"

class FDeferredDecalProxy;
class USceneComponent;

class FNiagaraRendererDecals : public FNiagaraRenderer
{
public:
	NIAGARA_API explicit FNiagaraRendererDecals(ERHIFeatureLevel::Type FeatureLevel, const UNiagaraRendererProperties *InProps, const FNiagaraEmitterInstance* Emitter);
	NIAGARA_API ~FNiagaraRendererDecals();

	NIAGARA_API void ReleaseAllDecals() const;

	//FNiagaraRenderer interface
	NIAGARA_API virtual void DestroyRenderState_Concurrent() override;
	NIAGARA_API virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View, const FNiagaraSceneProxy *SceneProxy)const override;
	NIAGARA_API virtual FNiagaraDynamicDataBase *GenerateDynamicData(const FNiagaraSceneProxy* Proxy, const UNiagaraRendererProperties* InProperties, const FNiagaraEmitterInstance* Emitter) const override;
	//FNiagaraRenderer interface END

	mutable TWeakObjectPtr<USceneComponent>		WeakOwnerComponent;
	mutable TWeakObjectPtr<UMaterialInterface>	WeakMaterial;
	mutable TArray<FDeferredDecalProxy*>		ActiveDecalProxies;
};
