// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/ViewModels/VirtualTrackArea.h"

#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/TrackAreaViewModel.h"
#include "MVVM/Views/SOutlinerView.h"
#include "Misc/FrameRate.h"

namespace UE::Sequencer { class FViewModel; }

namespace UE
{
namespace Sequencer
{

FVirtualTrackArea::FVirtualTrackArea(const FTrackAreaViewModel& InTrackArea, SOutlinerView& InTreeView, const FGeometry& InTrackAreaGeometry)
	: FTimeToPixel(InTrackAreaGeometry, InTrackArea.GetViewRange(), InTrackArea.GetTickResolution())
	, WeakTreeView(StaticCastSharedRef<SOutlinerView>(InTreeView.AsShared()))
	, TrackAreaGeometry(InTrackAreaGeometry)
{
}

float FVirtualTrackArea::PixelToVerticalOffset(float InPixel) const
{
	const TSharedPtr<SOutlinerView> TreeView = WeakTreeView.Pin();
	if (!TreeView.IsValid())
	{
		return InPixel;
	}

	return TreeView->PhysicalToVirtual(InPixel);
}

float FVirtualTrackArea::VerticalOffsetToPixel(float InOffset) const
{
	const TSharedPtr<SOutlinerView> TreeView = WeakTreeView.Pin();
	if (!TreeView.IsValid())
	{
		return InOffset;
	}

	return TreeView->VirtualToPhysical(InOffset);
}

FVector2D FVirtualTrackArea::PhysicalToVirtual(FVector2D InPosition) const
{
	InPosition.Y = PixelToVerticalOffset(InPosition.Y);
	InPosition.X = PixelToSeconds(InPosition.X);

	return InPosition;
}

FVector2D FVirtualTrackArea::VirtualToPhysical(FVector2D InPosition) const
{
	InPosition.Y = VerticalOffsetToPixel(InPosition.Y);
	InPosition.X = SecondsToPixel(InPosition.X);

	return InPosition;
}

FVector2D FVirtualTrackArea::GetPhysicalSize() const
{
	return TrackAreaGeometry.Size;
}

TSharedPtr<UE::Sequencer::FViewModel> FVirtualTrackArea::HitTestNode(float InPhysicalPosition) const
{
	const TSharedPtr<SOutlinerView> TreeView = WeakTreeView.Pin();
	if (!TreeView.IsValid())
	{
		return nullptr;
	}

	return TreeView->HitTestNode(InPhysicalPosition);
}

bool FVirtualTrackArea::IsTreeViewValid() const
{
	return WeakTreeView.IsValid();
}

} // namespace Sequencer
} // namespace UE
