// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaStreamWidgets.h"

#include "DetailsPanel/MediaStreamSourceCustomization.h"
#include "DetailsPanel/SMediaStreamMediaDetails.h"
#include "DetailsPanel/SMediaStreamMediaTrack.h"
#include "DetailsPanel/SMediaStreamPlaybackControls.h"
#include "Templates/SharedPointer.h"

namespace UE::MediaStreamEditor
{

IMediaStreamSchemeHandler::FCustomWidgets FMediaStreamWidgets::GenerateSourceSchemeRows(UMediaStream* InMediaStream)
{
	return FMediaStreamSourceCustomization().Customize(InMediaStream);
}

TSharedRef<SWidget> FMediaStreamWidgets::CreateTextureDetailsWidget(UMediaStream* InMediaStream)
{
	return SNew(SMediaStreamMediaDetails, InMediaStream);
}

TSharedRef<SWidget> FMediaStreamWidgets::CreateTrackWidget(const TArray<UMediaStream*>& InMediaStreams)
{
	return SNew(SMediaStreamMediaTrack, InMediaStreams);
}

TSharedRef<SWidget> FMediaStreamWidgets::CreateControlsWidget(const TArray<UMediaStream*>& InMediaStreams)
{
	return SNew(SMediaStreamPlaybackControls, InMediaStreams);
}

}; // UE::MediaStreamEditor
