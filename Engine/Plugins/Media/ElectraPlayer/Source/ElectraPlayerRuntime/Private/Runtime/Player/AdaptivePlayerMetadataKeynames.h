// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlayerCore.h"

namespace Electra
{
	const FName MediaInfoStartTimecodeValue(TEXT("StartTimecodeValue"));				// String
	const FName MediaInfoStartTimecodeFrameRate(TEXT("StartTimecodeFrameRate"));		// String
	const FName MediaInfoVideoDecoderProvider(TEXT("VideoDecoderProvider"));			// String
	const FName MediaInfoAudioDecoderProvider(TEXT("AudioDecoderProvider"));			// String

	/** Bitrate of video currently being displayed. */
	const FLazyName MediaInfoVideoBitrateCurrent(TEXT("VideoBitrateCurrent"));			// int64, bits per second
	/** Bitrate of video currently being buffered ahead of time. */
	const FLazyName MediaInfoVideoBitrateBuffering(TEXT("VideoBitrateBuffering"));		// int64, bits per second

	/** Bitrate of audio currently being heard. */
	const FLazyName MediaInfoAudioBitrateCurrent(TEXT("AudioBitrateCurrent"));			// int64, bits per second
	/** Bitrate of audio currently being buffered ahead of time. */
	const FLazyName MediaInfoAudioBitrateBuffering(TEXT("AudioBitrateBuffering"));		// int64, bits per second

} // namespace Electra


