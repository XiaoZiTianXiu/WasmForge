// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "GeographicCoordinates.h"
#include "Ellipsoid.generated.h"

USTRUCT(BlueprintType)
struct GEOREFERENCING_API FEllipsoid
{
	GENERATED_USTRUCT_BODY()

public:
	FEllipsoid();
	FEllipsoid(double RadiusX, double RadiusY, double RadiusZ);
	FEllipsoid(const FVector& InRadii);

	FVector Radii;
	FVector RadiiSquared;
	FVector OneOverRadii;
	FVector OneOverRadiiSquared;

	double GetMaximumRadius();
	double GetMinimumRadius();

	FVector GeodeticSurfaceNormal(const FVector& ECEFLocation) const;
	FVector GeodeticSurfaceNormal(const FGeographicCoordinates& GeographicCoordinates) const;
};
