// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "VCamEditorLibrary.generated.h"

class UVCamComponent;

UCLASS()
class UVCamEditorLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:

	/**
	 * Find all loaded VCam Components own by an actor in the world editor. Exclude actor that are pending kill, in PIE, PreviewEditor, ...
	 * @param VCamComponents Output List of found VCamComponents
	 */
    UFUNCTION(BlueprintCallable, Category = "VirtualCamera")
    static void GetAllVCamComponentsInLevel(TArray<UVCamComponent*>& VCamComponents);
};