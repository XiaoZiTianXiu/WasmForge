// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Gesture/MarkingMenuGestureRecognizer.h"

#include "Layout/MarkingMenuGeometry.h"

void FMarkingMenuGestureRecognizer::Begin(const FVector2f& InOrigin, double InTime, const FMarkingMenuGestureSettings& InSettings, bool bInStartVisual)
{
	Settings = InSettings;
	Mode = bInStartVisual ? EMarkingMenuGestureMode::Visual : EMarkingMenuGestureMode::Pending;
	StartTime = InTime;
	Origin = InOrigin;
	Anchor = InOrigin;
	AnchorTime = InTime;
	Offset = FVector2f::ZeroVector;
	bHasLeftDeadZone = false;
}

void FMarkingMenuGestureRecognizer::Update(const FVector2f& InPosition, double InTime)
{
	Offset = InPosition - Origin;
	const float OffsetDistance = Offset.Size();
	if (OffsetDistance > Settings.DeadZone)
	{
		bHasLeftDeadZone = true;
	}

	if (Mode == EMarkingMenuGestureMode::Pending
		&& OffsetDistance >= Settings.SelectionRadius
		&& InTime - StartTime < Settings.PopupDelaySeconds)
	{
		Mode = EMarkingMenuGestureMode::Marking;
	}

	if ((InPosition - Anchor).Size() > Settings.DeadZone)
	{
		Anchor = InPosition;
		AnchorTime = InTime;
	}

	Tick(InTime);
}

void FMarkingMenuGestureRecognizer::Tick(double InTime)
{
	if (Mode == EMarkingMenuGestureMode::Pending)
	{
		if (InTime - StartTime >= Settings.PopupDelaySeconds)
		{
			Mode = EMarkingMenuGestureMode::Visual;
		}
	}
	else if (Mode == EMarkingMenuGestureMode::Marking)
	{
		if (InTime - AnchorTime >= Settings.PopupDelaySeconds)
		{
			Mode = EMarkingMenuGestureMode::Visual;
		}
	}
}

EMarkingMenuGestureMode FMarkingMenuGestureRecognizer::GetMode() const
{
	return Mode;
}

bool FMarkingMenuGestureRecognizer::HasLeftDeadZone() const
{
	return bHasLeftDeadZone;
}

TOptional<EMarkingMenuSlot> FMarkingMenuGestureRecognizer::GetHighlightedSlot() const
{
	return UE::MarkingMenus::GetSlotForOffset(Offset, Settings.SelectionRadius);
}

FVector2f FMarkingMenuGestureRecognizer::GetOffset() const
{
	return Offset;
}

double FMarkingMenuGestureRecognizer::GetPauseStartTime() const
{
	return AnchorTime;
}

