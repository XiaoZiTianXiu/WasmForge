// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraCommon.h"
#include "Widgets/SItemSelector.h"
#include "Widgets/SCompoundWidget.h"

class UNiagaraScratchPadViewModel;
class FNiagaraScratchPadScriptViewModel;
class FNiagaraScratchPadCommandContext;

typedef SItemSelector<ENiagaraScriptUsage, TSharedRef<FNiagaraScratchPadScriptViewModel>> SNiagaraScriptViewModelSelector;

class SNiagaraScratchPadScriptManager : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SNiagaraScratchPadScriptManager) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UNiagaraScratchPadViewModel* InViewModel);

private:
	void ObjectSelectionChanged();

	TSharedRef<SWidget> ConstructScriptSelector();

	TSharedRef<SWidget> ConstructParameterPanel();

	TSharedRef<SWidget> ConstructScriptEditor();

	TSharedRef<SWidget> ConstructSelectionEditor();

	EVisibility GetObjectSelectionSubHeaderTextVisibility() const;

	FText GetObjectSelectionSubHeaderText() const;

	EVisibility GetObjectSelectionNoSelectionTextVisibility() const;
	static FName ScriptSelectorName;
	static FName ScriptParameterPanelName;
	static FName ScriptEditorName;
	static FName SelectionEditorName;
	static FName WideLayoutName;
	static FName NarrowLayoutName;
private:
	FText ObjectSelectionSubHeaderText;

	TWeakObjectPtr<UNiagaraScratchPadViewModel> ViewModel;

	TSharedPtr<FNiagaraScratchPadCommandContext> CommandContext;

};