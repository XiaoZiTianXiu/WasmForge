// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlayerCore.h"

namespace Electra
{

namespace MPEGAudio
{
const FName OptionKeyMPEGAudioLoadConnectTimeout(TEXT("mpegaudio_connection_timeout"));
const FName OptionKeyMPEGAudioLoadNoDataTimeout(TEXT("mpegaudio_nodata_timeout"));
const FName OptionKeyMPEGAudioLoadTimeout(TEXT("mpegaudio_load_timeout"));
const FName OptionKeyMPEGAudioMaxPreloadBufferDuration(TEXT("mpegaudio_max_preload_buffer_duration"));
}

} // namespace Electra
