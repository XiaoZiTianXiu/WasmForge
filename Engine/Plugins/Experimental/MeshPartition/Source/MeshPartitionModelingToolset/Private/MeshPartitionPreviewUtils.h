// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Box.h"
#include "Math/IntVector.h"

class UPreviewGeometry;

namespace UE::MeshPartition
{
	void CreatePreviewGridLines(const FBox& Box, FIntVector Dims, const FString& LineGroupName, UPreviewGeometry* PreviewGeometry);
}
