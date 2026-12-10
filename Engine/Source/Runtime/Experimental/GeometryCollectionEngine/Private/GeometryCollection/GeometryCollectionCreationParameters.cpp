// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "GeometryCollection/GeometryCollectionCreationParameters.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionEngineUtility.h"

FGeometryCollectionCreationParameters::FGeometryCollectionCreationParameters(FGeometryCollection& GeometryCollectioIn, bool ReCalculateNormalsIn /*= false*/, bool ReCalculateTangetsIn /*= false*/)
	: ReCalculateNormals(ReCalculateNormalsIn)
	, ReCalculateTangents(ReCalculateTangetsIn),
	GeometryCollection(GeometryCollectioIn)
{
}

FGeometryCollectionCreationParameters::~FGeometryCollectionCreationParameters()
{
	if (ReCalculateNormals)
	{
		GeometryCollectionEngineUtility::ComputeNormals(&GeometryCollection);
	}

	if (ReCalculateTangents)
	{
		GeometryCollectionEngineUtility::ComputeTangents(&GeometryCollection);
	}
}

