// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Toolkits/SystemToolkitModes/NiagaraSystemToolkitModeBase.h"

class FNiagaraSystemToolkit;

class FNiagaraSystemToolkitMode_Default : public FNiagaraSystemToolkitModeBase
{
public:
	FNiagaraSystemToolkitMode_Default(TWeakPtr<FNiagaraSystemToolkit> InSystemToolkit);

	/** FApplicationMode interface */
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;
	
	void ExtendToolbar();
	
	virtual void PostActivateMode() override;
};
