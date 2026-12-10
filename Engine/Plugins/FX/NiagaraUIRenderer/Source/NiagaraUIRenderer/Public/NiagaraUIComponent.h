// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "NiagaraComponent.h"
#include "NiagaraUITypes.h"
#include "NiagaraUIComponent.generated.h"

UCLASS(ClassGroup=FX, meta=(BlueprintSpawnableComponent, DisplayName="Niagara UI Component"))
class UNiagaraUIComponent : public UNiagaraComponent
{
	GENERATED_BODY()

public:
	UNiagaraUIComponent();

	// BEGIN: UNiagaraComponent interface
	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	// END: UNiagaraComponent interface

	// Get the last generated UI render data
	const FNiagaraUIRenderData* GetRenderData() const;

	// Widget render data stored on tick and can be read during the simulation by data interfaces
	void SetWidgetRenderData(const FNiagaraUIWidgetRenderData& InWidgetRenderData) { CachedWidgetRenderData = InWidgetRenderData; }
	const FNiagaraUIWidgetRenderData& GetWidgetRenderData() const { return CachedWidgetRenderData; }

private:
	void CreateRenderData();

private:
	TUniquePtr<FNiagaraUIRenderData> RenderData;
	FNiagaraUIWidgetRenderData CachedWidgetRenderData;
};
