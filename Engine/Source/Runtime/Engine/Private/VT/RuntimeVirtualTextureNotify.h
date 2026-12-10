// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class URuntimeVirtualTexture;

namespace RuntimeVirtualTexture
{
#if WITH_EDITOR
	/**
	 * Find any URuntimeVirtualTextureComponent that reference this virtual texture and mark them dirty.
	 * We need to do this after editing the URuntimeVirtualTexture settings.
	 */
	void NotifyComponents(URuntimeVirtualTexture const* VirtualTexture);

	/**
	 * Find any primitive components that render to this virtual texture and mark them dirty.
	 * We need to do this after editing the URuntimeVirtualTexture settings.
	 */
	void NotifyPrimitives(URuntimeVirtualTexture const* VirtualTexture);
#endif
}