// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaMediaMessageUtils.h"

uint32 UE::AvaMediaMessageUtils::GetSafeMessageSizeLimit()
{
	// Testing with various message sizes over LAN has shown that the UDP
	// segmenter is struggling with larger messages. 
	// This value is taken from MultiUser ShouldEmbedPackageDataAsByteArray().
	// Coincidentally, it is the same as UDP_MESSAGING_RECEIVE_BUFFER_SIZE.
	static constexpr uint32 SafeDataSizeLimitForUdpSegmenter = 2 * 1024 * 1024;	
	return SafeDataSizeLimitForUdpSegmenter;
}