// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


class UHeightfieldMinMaxTexture;

namespace VirtualHeightfieldMesh
{
#if WITH_EDITOR
	/**
	 * Find any UVirtualHeightfieldMeshComponent that reference this UHeightfieldMinMaxTexture and mark them dirty.
	 * We need to do this after editing the UHeightfieldMinMaxTexture settings.
	 */
	void NotifyComponents(UHeightfieldMinMaxTexture const* MinMaxTexture);
#endif
}
