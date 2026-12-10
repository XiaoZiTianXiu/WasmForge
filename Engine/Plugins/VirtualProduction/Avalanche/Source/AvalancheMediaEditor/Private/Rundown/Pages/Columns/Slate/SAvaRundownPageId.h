// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rundown/AvaRundownEditorDefines.h"
#include "Rundown/Pages/PageViews/IAvaRundownPageView.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "Widgets/SCompoundWidget.h"

class SInlineEditableTextBlock;
class FText;

class SAvaRundownPageId : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaRundownPageId){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FAvaRundownPageViewPtr& InPageView);

	virtual ~SAvaRundownPageId() override;

	void OnRenumberAction(EAvaRundownPageActionState InRenumberAction);
	
	void OnTextCommitted(const FText& InText, ETextCommit::Type InCommitInfo);
	
	bool OnVerifyTextChanged(const FText& InText, FText& OutErrorMessage);

	void OnEnterEditingMode();
	
	void OnExitEditingMode();

	void RenumberPageId(const FText& InText, const FAvaRundownPageViewPtr& InPageView);
	
protected:
	TWeakPtr<IAvaRundownPageView> PageViewWeak;
	
	TSharedPtr<SInlineEditableTextBlock> InlineTextBlock;

	bool bInEditingMode = false;
};
