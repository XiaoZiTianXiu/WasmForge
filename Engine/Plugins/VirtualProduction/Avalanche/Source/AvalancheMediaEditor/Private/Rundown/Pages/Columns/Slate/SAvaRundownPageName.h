// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rundown/AvaRundownEditorDefines.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "Widgets/SCompoundWidget.h"

class FText;
class IAvaRundownPageView;
class SAvaRundownPageViewRow;
class SInlineEditableTextBlock;
enum class EAvaRundownPageActionState : uint8;

class SAvaRundownPageName : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaRundownPageName){}
	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs, const FAvaRundownPageViewPtr& InPageView, const TSharedPtr<SAvaRundownPageViewRow>& InRow);
	virtual ~SAvaRundownPageName() override;

	void OnRenameAction(EAvaRundownPageActionState InRenameAction);
	
	void OnTextCommitted(const FText& InText, ETextCommit::Type InCommitInfo);
	bool OnVerifyTextChanged(const FText& InText, FText& OutErrorMessage);

	void OnEnterEditingMode();
	void OnExitEditingMode();

	void RenamePage(const FText& InText, const FAvaRundownPageViewPtr& InPageView);

	bool IsReadOnly() const;
	
protected:
	TWeakPtr<IAvaRundownPageView> PageViewWeak;
	
	TWeakPtr<SAvaRundownPageViewRow> PageViewRowWeak;
	
	TSharedPtr<SInlineEditableTextBlock> InlineTextBlock;

	bool bInEditingMode = false;
	bool bIsReadOnly = true;
};
