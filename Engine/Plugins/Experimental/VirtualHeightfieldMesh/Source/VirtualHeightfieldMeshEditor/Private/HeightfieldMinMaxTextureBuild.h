// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


class UVirtualHeightfieldMeshComponent;

namespace VirtualHeightfieldMesh
{
	/** Returns true if the component has a MinMax height texture. */
	bool HasMinMaxHeightTexture(UVirtualHeightfieldMeshComponent* InComponent);

	/** Build the MinMax height texture. */
	bool BuildMinMaxHeightTexture(UVirtualHeightfieldMeshComponent* InComponent);
};
