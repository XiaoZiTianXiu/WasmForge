// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"

/**
* Helper struct to contain evaluated state for either the face or the body model
*/
struct FMetaHumanRigEvaluatedState
{
	TArray<FVector3f> Vertices;
	TArray<FVector3f> VertexNormals;
};

