// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCollection/GeometryCollectionEngineSizeSpecificUtility.h"

namespace GeometryCollection
{
	namespace SizeSpecific
	{
		bool UsesImplicitCollisionType(const TArray<FGeometryCollectionSizeSpecificData>& SizeSpecificData, EImplicitTypeEnum ImplicitType)
		{
			for (int32 Idx = SizeSpecificData.Num() - 1; Idx >= 0; --Idx)
			{
				for (int Cdx = 0; Cdx < SizeSpecificData[Idx].CollisionShapes.Num(); Cdx++)
				{
					if (SizeSpecificData[Idx].CollisionShapes[Cdx].ImplicitType == ImplicitType)
					{
						return true;
					}
				}
			}
			return false;
		}

		void SetImplicitCollisionType(TArray<FGeometryCollectionSizeSpecificData>& SizeSpecificData, EImplicitTypeEnum ImplicitTypeTo, EImplicitTypeEnum ImplicitTypeFrom)
		{
			for (int32 Idx = SizeSpecificData.Num() - 1; Idx >= 0; --Idx)
			{
				for (int Cdx = 0; Cdx < SizeSpecificData[Idx].CollisionShapes.Num(); Cdx++)
				{
					if (SizeSpecificData[Idx].CollisionShapes[Cdx].ImplicitType == ImplicitTypeFrom ||
						ImplicitTypeFrom == EImplicitTypeEnum::Chaos_Implicit_None)
					{
						SizeSpecificData[Idx].CollisionShapes[Cdx].ImplicitType = ImplicitTypeTo;
					}
				}
			}
		}

	}
}