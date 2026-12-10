// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Texture copies and uploads: the helpers WebGPUCopies.cpp defines.

#pragma once

#include "WebGPUContext.h"

namespace UE::WebGPU
{
	/** Executor: uploads one subresource of tightly packed rows */
	void UploadSubresource(FWebGPUTexture* Texture, uint32 MipIndex, uint32 Layer, FIntVector Offset, FIntVector Size, const uint8* Data, uint32 RowPitch, uint32 RowsPerImage);
}
