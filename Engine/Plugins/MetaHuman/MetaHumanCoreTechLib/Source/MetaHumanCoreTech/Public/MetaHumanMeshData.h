// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "MetaHumanMeshData.generated.h"


USTRUCT()
struct FMetaHumanMeshData
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<float> FaceMeshVertData;

	UPROPERTY()
	TArray<float> TeethMeshVertData;

	UPROPERTY()
	TArray<float> LeftEyeMeshVertData;

	UPROPERTY()
	TArray<float> RightEyeMeshVertData;
};
