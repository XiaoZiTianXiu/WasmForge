// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Framework/SlateDelegates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SBorder;

/* Displays contents of filters. */
class SLevelSnapshotsFilterCheckBox : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SLevelSnapshotsFilterCheckBox)
	{}
		SLATE_DEFAULT_SLOT( FArguments, Content )
		SLATE_EVENT(FOnClicked, OnFilterCtrlClicked)
		SLATE_EVENT(FOnClicked, OnFilterAltClicked)
		SLATE_EVENT(FOnClicked, OnFilterMiddleButtonClicked)
		SLATE_EVENT(FOnClicked, OnFilterRightButtonClicked)
		SLATE_EVENT(FOnClicked, OnFilterClickedOnce)
		SLATE_ATTRIBUTE( FMargin, Padding )
		SLATE_ATTRIBUTE( FSlateColor, ForegroundColor )
		SLATE_ARGUMENT( EHorizontalAlignment, HAlign )
	SLATE_END_ARGS();

	void Construct(const FArguments& Args);
	
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp( const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent ) override;

private:
	
	FOnClicked OnFilterCtrlClicked;
	FOnClicked OnFilterAltClicked;
	FOnClicked OnFilterMiddleButtonClicked;
	FOnClicked OnFilterRightButtonClicked;
	FOnClicked OnFilterClickedOnce;

	TSharedPtr<SBorder> ContentContainer;
};
