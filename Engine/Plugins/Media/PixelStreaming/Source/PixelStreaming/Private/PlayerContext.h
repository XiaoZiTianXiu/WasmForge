// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingPlayerConfig.h"
#include "PixelStreamingPeerConnection.h"
#include "PixelStreamingDataChannel.h"

namespace UE::PixelStreaming
{
	struct FPlayerContext
	{
		FPixelStreamingPlayerConfig Config;
		TSharedPtr<FPixelStreamingPeerConnection> PeerConnection;
		TSharedPtr<FPixelStreamingDataChannel> DataChannel;
	};
}