// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "DisplayClusterWorldOriginComponent.generated.h"


/**
 * Display cluster world origin component (for in-Editor visualization)
 */
UCLASS(ClassGroup = (DisplayCluster))
class UDisplayClusterWorldOriginComponent
	: public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	UDisplayClusterWorldOriginComponent();
};
