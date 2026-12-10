// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "NiagaraConvertInPlaceUtilityBase.h"
#include "NiagaraConvertInPlace_InitializeParticle.generated.h"

class UNiagaraPythonScriptModuleInput;
class UNiagaraClipboardFunctionInput;

UCLASS(MinimalAPI)
class UNiagaraConvertInPlace_InitializeParticle : public UNiagaraConvertInPlaceUtilityBase
{
	GENERATED_BODY()
public:
	virtual bool UsesLegacyConversion() override { return false; }
	virtual bool ConvertInputs(UNiagaraScript* InOldScript, UNiagaraClipboardContent* InOldClipboardContent, UNiagaraScript* InNewScript, UNiagaraClipboardContent* InNewClipboardContent, FText& OutMessage) override;

private:
	TArray<UNiagaraPythonScriptModuleInput*> GetFunctionCallInputs(const TArray<TObjectPtr<const UNiagaraClipboardFunctionInput>>& ClipboardContent);
};
