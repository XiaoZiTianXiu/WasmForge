// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class FNiagaraSystemViewModel;

/** A widget for editing the System script. */
class SNiagaraSystemScript : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraSystemScript) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, TSharedRef<FNiagaraSystemViewModel> InSystemViewModel);

private:
	/** The System view model that owns the System script being edited. */
	TSharedPtr<FNiagaraSystemViewModel> SystemViewModel;
};
