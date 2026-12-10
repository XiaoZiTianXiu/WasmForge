// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SNiagaraStackEntryWidget.h"
#include "Layout/Visibility.h"

class UNiagaraStackItemGroup;
class UNiagaraStackViewModel;

class SNiagaraStackItemGroup : public SNiagaraStackEntryWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraStackItemGroup) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UNiagaraStackItemGroup& InGroup, UNiagaraStackViewModel* InStackViewModel);

private:
	TSharedRef<SWidget> ConstructAddButton();

	FText GetDeleteButtonToolTip() const;

	EVisibility GetDeleteButtonVisibility() const;

	FReply DeleteClicked();

	void OnCheckStateChanged(ECheckBoxState InCheckState);
	ECheckBoxState CheckEnabledStatus() const;
	bool GetEnabledCheckBoxEnabled() const;

private:
	UNiagaraStackItemGroup* Group;
};
