// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"


class FGeometryCollection;

class FGeometryCollectionCreationParameters
{
public:
	GEOMETRYCOLLECTIONENGINE_API FGeometryCollectionCreationParameters(FGeometryCollection& GeometryCollection, bool ReCalculateNormalsIn = false, bool ReCalculateTangetsIn = false);
	GEOMETRYCOLLECTIONENGINE_API ~FGeometryCollectionCreationParameters();

private:
	bool ReCalculateNormals;
	bool ReCalculateTangents;
	FGeometryCollection& GeometryCollection;

};
