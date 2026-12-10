// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SNiagaraStackEntryWidget.h"

class UNiagaraStackErrorItem;
class UNiagaraStackErrorItemLongDescription;
class UNiagaraStackErrorItemFix;
class UNiagaraStackErrorItemDismiss;

class SNiagaraStackErrorItem: public SNiagaraStackEntryWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraStackErrorItem) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UNiagaraStackErrorItem* InErrorItem, UNiagaraStackViewModel* InStackViewModel);

private:
	UNiagaraStackErrorItem* ErrorItem;
};

class SNiagaraStackErrorItemFix : public SNiagaraStackEntryWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraStackErrorItemFix) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UNiagaraStackErrorItemFix* InErrorItem, UNiagaraStackViewModel* InStackViewModel);

private:
	void LinkNavigate();

private:
	UNiagaraStackErrorItemFix* ErrorItem;
};