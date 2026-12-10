// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"

class SNiagaraSimTargetToggle: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraSimTargetToggle) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, TSharedPtr<FNiagaraEmitterHandleViewModel> InEmitterHandleViewModel);

private:
	void ToggleSimTarget() const;
	FReply ToggleSimTargetInUI() const;

	const FSlateBrush* GetSimTargetImage() const;
	FText GetSimTargetToggleTooltip() const;

	FNiagaraEmitterHandle* GetEmitterHandle() const;

private:
	TWeakPtr<FNiagaraEmitterHandleViewModel> WeakEmitterHandleViewModel;
};
