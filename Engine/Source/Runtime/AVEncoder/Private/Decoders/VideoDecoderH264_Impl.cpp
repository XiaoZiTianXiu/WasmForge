// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VideoDecoderH264_Impl.h"

#ifndef CODEC_HAVE_NATIVE_H264_DECODER
#define CODEC_HAVE_NATIVE_H264_DECODER 0
#endif

#if PLATFORM_WINDOWS
#undef CODEC_HAVE_NATIVE_H264_DECODER
#define CODEC_HAVE_NATIVE_H264_DECODER 1
#include "Windows/VideoDecoderH264_Windows.h"
#endif


namespace AVEncoder
{



#if CODEC_HAVE_NATIVE_H264_DECODER

#if PLATFORM_WINDOWS
PRAGMA_DISABLE_DEPRECATION_WARNINGS
void FVideoDecoderH264_Impl::Register(FVideoDecoderFactory& InFactory)
PRAGMA_ENABLE_DEPRECATION_WARNINGS
{
	FVideoDecoderH264_Windows::Register(InFactory);
}
#endif

#else

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void FVideoDecoderH264_Impl::Register(FVideoDecoderFactory& InFactory)
PRAGMA_ENABLE_DEPRECATION_WARNINGS
{
}

#endif

} // namespace AVEncoder
