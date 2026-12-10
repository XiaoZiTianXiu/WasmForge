// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "ViewModels/Stack/NiagaraStackEmitterSettingsGroup.h"

class SNiagaraDeterminismToggle: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraDeterminismToggle) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, TSharedPtr<FNiagaraEmitterHandleViewModel> InEmitterHandleViewModel);

private:
	void ToggleDeterminism() const;
	FReply ToggleDeterminismInUI() const;

	FText GetDeterminismButtonText() const;
	const FSlateBrush* GetDeterminismImage() const;
	FText GetDeterminismToggleTooltip() const;

private:
	TWeakPtr<FNiagaraEmitterHandleViewModel> EmitterHandleViewModel;
	FText PropertyDescription;

	static FSlateBrush* DeterminismBrush;
	static FSlateBrush* NonDeterminismBrush;
};
