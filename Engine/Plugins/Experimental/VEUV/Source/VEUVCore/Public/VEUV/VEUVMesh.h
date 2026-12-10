// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace VEUV
{
	struct FMesh
	{
		/** All vertices, assumed all used */
		TArray<FVector3f> Vertices;
		
		/** All triangles */
		TArray<FInt32Vector3> Faces;
	};
}
