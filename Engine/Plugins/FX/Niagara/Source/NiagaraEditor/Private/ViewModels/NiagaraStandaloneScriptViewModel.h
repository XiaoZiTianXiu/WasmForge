// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewModels/NiagaraParameterEditMode.h"
#include "ViewModels/NiagaraParameterDefinitionsSubscriberViewModel.h"
#include "ViewModels/NiagaraScriptViewModel.h"

class FNiagaraMessageLogViewModel;
class UNiagaraScript;
class UNiagaraScriptVariable;


class FNiagaraStandaloneScriptViewModel : public FNiagaraScriptViewModel
{
public:
	NIAGARAEDITOR_API FNiagaraStandaloneScriptViewModel(
		FText DisplayName,
		ENiagaraParameterEditMode InParameterEditMode,
		TSharedPtr<FNiagaraMessageLogViewModel> InNiagaraMessageLogViewModel,
		const FGuid& InMessageLogGuidKey,
		bool bInIsForDataProcessingOnly
	);

	NIAGARAEDITOR_API void Initialize(FVersionedNiagaraScript& InScript, const FVersionedNiagaraScript& InSourceScript);

	TSharedPtr<IAssetReferenceFilter> MakeAssetReferenceFilter() const override;

	//~ Begin INiagaraParameterDefinitionsSubscriberViewModel Interface
protected:
	NIAGARAEDITOR_API virtual INiagaraParameterDefinitionsSubscriber* GetParameterDefinitionsSubscriber() override;
	//~ End NiagaraParameterDefinitionsSubscriberViewModel Interface

public:
	NIAGARAEDITOR_API virtual FVersionedNiagaraScript GetStandaloneScript() override;
	NIAGARAEDITOR_API const FVersionedNiagaraScript GetStandaloneScript() const;

private:
	NIAGARAEDITOR_API virtual void OnVMScriptCompiled(UNiagaraScript* InScript, const FGuid& ScriptVersion) override;

	/** Sends messages to FNiagaraMessageManager for all compile events from the last compile. */
	void SendLastCompileMessages(const FVersionedNiagaraScript& InScript);

	TSharedPtr<FNiagaraMessageLogViewModel> NiagaraMessageLogViewModel;
	FVersionedNiagaraScript SourceScript;
	const FGuid ScriptMessageLogGuidKey;
};
