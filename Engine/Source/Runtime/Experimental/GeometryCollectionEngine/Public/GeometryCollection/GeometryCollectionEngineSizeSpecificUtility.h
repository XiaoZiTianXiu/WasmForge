// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GeometryCollection/GeometryCollectionObject.h"

namespace GeometryCollection
{
	namespace SizeSpecific
	{
		//
		// Return if true/false if this size specific object uses the specified collision type. 
		//
		bool GEOMETRYCOLLECTIONENGINE_API UsesImplicitCollisionType(const TArray<FGeometryCollectionSizeSpecificData>& SizeSpecificData, EImplicitTypeEnum ImplicitType);

		//
		// Set the collision types for a size specific data, also will only set the types matching ImplicitTypeFrom if specified.
		//
		void GEOMETRYCOLLECTIONENGINE_API SetImplicitCollisionType(TArray<FGeometryCollectionSizeSpecificData>& SizeSpecificData, EImplicitTypeEnum ImplicitTypeTo, EImplicitTypeEnum ImplicitTypeFrom = EImplicitTypeEnum::Chaos_Implicit_None);

	}
}