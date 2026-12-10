// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VideoSource.h"

namespace UE::PixelStreaming2
{
	void FVideoSource::PushFrame()
	{
	}

	void FVideoSource::ForceKeyFrame()
	{
	}

	void FVideoSource::SetMuted(bool bInIsMuted)
	{
		bIsMuted = bInIsMuted;
	}
} // namespace UE::PixelStreaming2
