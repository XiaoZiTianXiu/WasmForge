// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#endif

#import <AVFoundation/AVFoundation.h>


namespace AvfMedia
{
	/**
	 * Convert the given codec type to a human readable string.
	 *
	 * @param CodecType The codec type to convert.
	 * @return The codec type's strings representation.
	 */
	FString CodecTypeToString(CMVideoCodecType CodecType);

	/**
	 * Convert the given media type to a human readable string.
	 *
	 * @param MediaType The media type to convert.
	 * @return The media type's strings representation.
	 */
	FString MediaTypeToString(NSString* MediaType);

#if !PLATFORM_MAC
	/**
	 * Convert the given file name to an iOS compatible file path.
	 *
	 * @param Filename The file name to convert.
	 * @param bForWrite
	 * @return The iOS path.
	 */
	FString ConvertToIOSPath(const FString& Filename, bool bForWrite);
#endif
}
