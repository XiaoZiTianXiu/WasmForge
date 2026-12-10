// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class UNiagaraStackItemFooter;

class SNiagaraStackItemFooter: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraStackItemFooter) { }
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UNiagaraStackItemFooter& InItemFooter);

private:
	EVisibility GetExpandButtonVisibility() const;

	EVisibility GetOverrideIconVisibility() const;

	const struct FSlateBrush* GetButtonBrush() const;

	FText GetToolTipText() const;

	FReply ExpandButtonClicked();

private:
	UNiagaraStackItemFooter* ItemFooter;
	FText ExpandedToolTipText;
	FText CollapsedToolTipText;
};