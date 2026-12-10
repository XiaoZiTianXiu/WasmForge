// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewModels/NiagaraScriptViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"

class FNiagaraSystemViewModel;
class FNiagaraScriptViewModel;
class UNiagaraSystem;

/** View model which manages the System script. */
class FNiagaraSystemScriptViewModel : public FNiagaraScriptViewModel
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnSystemCompiled)

public:
	explicit FNiagaraSystemScriptViewModel(bool bInIsForDataProcessingOnly);

	void Initialize(TSharedRef<FNiagaraSystemViewModel> InSystemViewModel);

	virtual ~FNiagaraSystemScriptViewModel() override;

	TSharedPtr<IAssetReferenceFilter> MakeAssetReferenceFilter() const override;

	FOnSystemCompiled& OnSystemCompiled();

	void CompileSystem(bool bForce);
	
	virtual ENiagaraScriptCompileStatus GetLatestCompileStatus(FGuid VersionGuid = FGuid()) override;

private:

	void OnSystemVMCompiled(UNiagaraSystem* InSystem);

	FORCEINLINE UNiagaraSystem* GetSystem() const
	{
		if (const TSharedPtr<FNiagaraSystemViewModel> SystemViewModel = SystemViewModelWeak.Pin())
		{
			return &SystemViewModel->GetSystem();
		}

		return nullptr;
	}

private:
	/** The System who's script is getting viewed and edited by this view model. */
	TWeakPtr<FNiagaraSystemViewModel> SystemViewModelWeak;

	FOnSystemCompiled OnSystemCompiledDelegate;
};
