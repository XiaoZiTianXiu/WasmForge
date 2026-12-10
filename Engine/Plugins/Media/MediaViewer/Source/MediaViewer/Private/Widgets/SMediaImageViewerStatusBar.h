// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

#include "MediaViewerDelegates.h"

class FText;
class FUICommandList;

namespace UE::MediaViewer
{
	class FMediaImageViewer;
}

namespace UE::MediaViewer::Private
{

class SMediaImageViewerStatusBar : public SCompoundWidget
{
	SLATE_DECLARE_WIDGET(SMediaImageViewerStatusBar, SCompoundWidget)

	SLATE_BEGIN_ARGS(SMediaImageViewerStatusBar)
		{}
	SLATE_END_ARGS()

public:
	SMediaImageViewerStatusBar();

	virtual ~SMediaImageViewerStatusBar() override = default;

	void Construct(const FArguments& InArgs, EMediaImageViewerPosition InPosition, const TSharedRef<FMediaViewerDelegates>& InDelegates);

protected:
	EMediaImageViewerPosition Position;
	TSharedPtr<FMediaViewerDelegates> Delegates;

	TSharedRef<SWidget> BuildStatusBar();

	FText GetResolutionLabel() const;

	FText GetColorPickerLabel() const;

	FLinearColor GetColorBlockColor() const;
};

} // UE::MediaViewer::Private
