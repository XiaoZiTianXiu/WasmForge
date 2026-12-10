// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EpicRtcAudioSink.h"

namespace UE::PixelStreaming2
{
	TSharedPtr<FEpicRtcAudioSink> FEpicRtcAudioSink::Create(TRefCountPtr<EpicRtcAudioTrackInterface> InTrack)
	{
		return TSharedPtr<FEpicRtcAudioSink>(new FEpicRtcAudioSink(InTrack));
	}

	FEpicRtcAudioSink::FEpicRtcAudioSink(TRefCountPtr<EpicRtcAudioTrackInterface> InTrack)
		: TEpicRtcTrack(InTrack)
	{
	}
} // namespace UE::PixelStreaming2