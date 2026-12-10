// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class FAvaRundownEditor;
class FUICommandList;
class FText;
class SWidget;

class SAvaRundownShowControl : public SCompoundWidget
{
public:	
	SLATE_BEGIN_ARGS(SAvaRundownShowControl) {}
	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs, const TSharedPtr<FAvaRundownEditor>& InRundownEditor);

	TSharedRef<SWidget> BuildShowControlToolBar(const TSharedRef<FUICommandList>& InCommandList);

protected:	
	TWeakPtr<FAvaRundownEditor> RundownEditorWeak;

	TSharedRef<SWidget> CreateActiveListWidget();
	FText GetActiveListName() const;

	TSharedRef<SWidget> CreateNextPageWidget();
	FText GetNextPageName() const;
};
