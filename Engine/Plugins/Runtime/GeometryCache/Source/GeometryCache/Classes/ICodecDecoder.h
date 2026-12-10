// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FBufferReader;
struct FGeometryCacheMeshData;

/**
* Interface to the internal mesh compressor's decoder in order to hide implementation
*/
class ICodecDecoder
{
public:
	virtual ~ICodecDecoder() = default;

	/**
	* Read a frame's bit stream and decode the frame
	*
	* @param Reader - Reader holding the frame's bit stream
	* @param OutMeshData - Decoded mesh
	*/
	virtual bool DecodeFrameData(FBufferReader& Reader, FGeometryCacheMeshData& OutMeshData) = 0;
};
