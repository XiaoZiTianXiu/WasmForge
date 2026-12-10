// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FWorldSnapshotData;

namespace UE::LevelSnapshots
{
	/** Compresses the data when saving */
	void Compress(FArchive& Ar, FWorldSnapshotData& Data);

	/** Decompresses the data when loading */
	void Decompress(FArchive& Ar, FWorldSnapshotData& Data);
}
