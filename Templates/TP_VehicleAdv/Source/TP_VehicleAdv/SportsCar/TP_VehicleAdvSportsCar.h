// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TP_VehicleAdvPawn.h"
#include "TP_VehicleAdvSportsCar.generated.h"

/**
 *  Sports car wheeled vehicle implementation
 */
UCLASS(abstract)
class ATP_VehicleAdvSportsCar : public ATP_VehicleAdvPawn
{
	GENERATED_BODY()
	
public:

	ATP_VehicleAdvSportsCar();
};
