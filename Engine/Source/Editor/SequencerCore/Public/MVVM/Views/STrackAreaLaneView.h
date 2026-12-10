// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/Extensions/ITrackLaneExtension.h"

#define UE_API SEQUENCERCORE_API


namespace UE::Sequencer
{

class STrackAreaView;

class STrackAreaLaneView
	: public SCompoundWidget
	, public ITrackLaneWidget
{
public:
	SLATE_BEGIN_ARGS(STrackAreaLaneView){}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, const FViewModelPtr& InViewModel, TSharedPtr<STrackAreaView> InTrackAreaView);

	/*~ ITrackLaneWidget */
	UE_API virtual TSharedRef<const SWidget> AsWidget() const;
	UE_API virtual FTrackLaneScreenAlignment GetAlignment(const ITrackLaneWidgetSpace& InScreenSpace, const FGeometry& InParentGeometry) const;

	UE_API FTimeToPixel GetRelativeTimeToPixel() const;

protected:

	FWeakViewModelPtr WeakModel;
	TWeakPtr<STrackAreaView> WeakTrackAreaView;
	TSharedPtr<FTimeToPixel> TrackAreaTimeToPixel;
};

} // namespace UE::Sequencer

#undef UE_API
