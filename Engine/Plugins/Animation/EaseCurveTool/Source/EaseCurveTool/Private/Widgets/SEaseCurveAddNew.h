// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveTangents.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SEditableTextBox;

namespace UE::EaseCurveTool
{

class FEaseCurveTool;

class SEaseCurveAddNew : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_RetVal_OneParam(bool, FOnGetNewPresetTangents, FEaseCurveTangents& /*InTangents*/)

	SLATE_BEGIN_ARGS(SEaseCurveAddNew) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FEaseCurveTool>& InTool);

protected:
	bool IsButtonEnabled() const;

	FReply OnCreateNewPresetClick();
	FReply OnCancelNewPresetClick();
	
	FReply OnNewPresetKeyDownHandler(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent);
	void OnNewPresetTextCommitted(const FText& InNewText, ETextCommit::Type InCommitType);

	TWeakPtr<FEaseCurveTool> WeakTool;

	TSharedPtr<SButton> NewPresetButton;
	TSharedPtr<SEditableTextBox> NewPresetNameTextBox;

	bool bIsCreatingNewPreset = false;
};

} // namespace UE::EaseCurveTool
