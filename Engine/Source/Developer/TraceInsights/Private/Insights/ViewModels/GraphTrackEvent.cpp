// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Insights/ViewModels/GraphTrackEvent.h"

#include "Insights/ViewModels/GraphTrack.h"

#define LOCTEXT_NAMESPACE "GraphTrack"

////////////////////////////////////////////////////////////////////////////////////////////////////

INSIGHTS_IMPLEMENT_RTTI(FGraphTrackEvent)

////////////////////////////////////////////////////////////////////////////////////////////////////

const TSharedRef<const FBaseTimingTrack> FGraphTrackEvent::GetTrack() const
{
	return StaticCastSharedRef<const FBaseTimingTrack, const FGraphTrack>(Track);
}

////////////////////////////////////////////////////////////////////////////////////////////////////

#undef LOCTEXT_NAMESPACE
