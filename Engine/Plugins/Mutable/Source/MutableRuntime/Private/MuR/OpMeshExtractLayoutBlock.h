// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Containers/ArrayView.h"
#include "Misc/NotNull.h"

namespace UE::Mutable::Private
{
    class FMesh;

	/** Extract all vertices that have a layout block from the passed list on the given channel in place. */
    void MeshExtractLayoutBlock(TNotNull<FMesh*> Result, uint32 LayoutIndex, TArrayView<uint64> BlockIds);

	/** Extract all vertices that have a valid layout block on the given channel in place. */
	void MeshExtractLayoutBlock(TNotNull<FMesh*> Result, uint32 LayoutIndex);
}
