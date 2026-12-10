// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPixelStreaming2Streamer.h"

namespace UE::PixelStreaming2
{
	class FDummyStreamerFactory : public IPixelStreaming2StreamerFactory
	{
	public:
		virtual FString								 GetStreamType() override;
		virtual TSharedPtr<IPixelStreaming2Streamer> CreateNewStreamer(const FString& StreamerId) override;
	};
} // namespace UE::PixelStreaming2