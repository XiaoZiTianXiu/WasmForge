// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "NiagaraActions.h"
#include "SNiagaraVersionWidget.h"



class SNiagaraEmitterVersionWidget : public SNiagaraVersionWidget
{
public:
	NIAGARAEDITOR_API void Construct(const FArguments& InArgs, UNiagaraEmitter* InEmitter, UNiagaraVersionMetaData* InMetadata, const FString& BasePackageName);

protected:
	NIAGARAEDITOR_API virtual FText GetInfoHeaderText() const override;
	NIAGARAEDITOR_API virtual void ExecuteSaveAsAssetAction(FNiagaraAssetVersion AssetVersion) override;

private:
	UNiagaraEmitter* Emitter = nullptr;
	FString BasePackageName;
};
