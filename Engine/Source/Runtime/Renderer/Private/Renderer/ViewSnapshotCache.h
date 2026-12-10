// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FViewInfo;

enum class EViewSnapshotType;

namespace ViewSnapshotCache
{
	// Creates and returns a snapshot from the input view.
	extern FViewInfo* Create(const FViewInfo* View, EViewSnapshotType Type);

	// Called on the render thread after rendering to prepare snapshots for destruction.
	extern void Deallocate();

	// Called on a worker thread to destroy snapshots.
	extern void Destroy();
}