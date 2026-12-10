// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::Mutable::Private
{
	class FSkeletalMesh;

	/** Merge AddedMesh into Base. The result keeps the overlay material of Base. With bBakeAddedOverlayMaterial, the overlay
	  * material of AddedMesh is written into its slots that have none, so that its sections keep rendering it. */
	void SkeletalMeshMerge(FSkeletalMesh& Base, FSkeletalMesh& AddedMesh, bool bBakeAddedOverlayMaterial);
}
