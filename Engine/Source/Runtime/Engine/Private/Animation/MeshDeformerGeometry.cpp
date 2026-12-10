// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/MeshDeformerGeometry.h"

FMeshDeformerGeometry::FMeshDeformerGeometry()
{
}

void FMeshDeformerGeometry::Reset()
{
	PositionUpdatedFrame = TangentUpdatedFrame = ColorUpdatedFrame = 0;
	Position = PrevPosition = Tangent = Color = nullptr;
	PositionSRV = PrevPositionSRV = TangentSRV = ColorSRV = nullptr;
}
