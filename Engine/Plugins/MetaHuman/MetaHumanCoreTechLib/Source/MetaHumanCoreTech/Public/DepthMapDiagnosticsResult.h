// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DepthMapDiagnosticsResult.generated.h"

USTRUCT()
struct FDepthMapDiagnosticsResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Diagnostics")
	int32 NumFacePixels = 0;

	UPROPERTY(VisibleAnywhere, Category = "Diagnostics")
	int32 NumFaceValidDepthMapPixels = 0;

	UPROPERTY(VisibleAnywhere, Category = "Diagnostics")
	float FaceWidthInPixels = 0.0f; 

};
