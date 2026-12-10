// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

#include "Widgets/INiagaraDistributionAdapter.h"

class INiagaraDistributionAdapter;
class IPropertyRowGenerator;

class SNiagaraStatelessExpressionWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraStatelessExpressionWidget) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, TSharedRef<INiagaraDistributionAdapter> InDistributionAdapter);

private:
	TArray<FNiagaraVariableBase> GetAvailableBindings() const;
	void ExecuteTransaction(FText TransactionText, TFunction<void()> TransactionFunc);

private:
	TSharedPtr<INiagaraDistributionAdapter>	DistributionAdapter;
	TSharedPtr<IPropertyRowGenerator>		PropertyRowGenerator;
};
