// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FMemoryWriter;
struct FGeometryCacheCodecEncodeArguments;

/**
* Interface to the internal mesh compressor's encoder in order to hide implementation
*/
class ICodecEncoder
{
public:
	virtual ~ICodecEncoder() = default;

	/**
	* Encode a frame and write the bitstream
	*
	* @param Writer - Writer for the output bit stream
	* @param Args - Encoding arguments
	*/
	virtual bool EncodeFrameData(FMemoryWriter& Writer, const FGeometryCacheCodecEncodeArguments &Args) = 0;
};
