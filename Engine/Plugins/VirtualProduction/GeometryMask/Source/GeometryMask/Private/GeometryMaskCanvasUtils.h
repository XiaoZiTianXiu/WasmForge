// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/NotNull.h"

class UTextureRenderTarget2DArray;

namespace UE::GeometryMask
{
	/** Updates the resource for the render target */
	void UpdateRenderTarget(TNotNull<UTextureRenderTarget2DArray*> InRenderTarget);

} // UE::GeometryMask
