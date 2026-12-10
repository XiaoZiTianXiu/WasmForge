// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderResource.h"

namespace VirtualTexture
{
	/** Reinitialize all virtual texture producers. */
	void Recreate();

	/** Reinitialize all virtual texture that match the passed in format. */
	void Recreate(TConstArrayView < TEnumAsByte<EPixelFormat> > InFormat);
}
