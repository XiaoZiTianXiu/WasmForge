// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCollection/GeometryCollectionEngineTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GeometryCollectionEngineTypes)

PRAGMA_DISABLE_DEPRECATION_WARNINGS
FName GetCollectionAttributeName(ECollectionAttributeEnum TypeIn)
{
	switch (TypeIn)
	{
	case ECollectionAttributeEnum::Chaos_Active:
		return FGeometryDynamicCollection::ActiveAttribute;
	case ECollectionAttributeEnum::Chaos_DynamicState:
		return FGeometryDynamicCollection::DynamicStateAttribute;
	case ECollectionAttributeEnum::Chaos_CollisionGroup:
		return FGeometryDynamicCollection::CollisionGroupAttribute;
	}
	check(false);
	return FName();
}

FName GetCollectionGroupName(ECollectionGroupEnum TypeIn)
{
	switch (TypeIn)
	{
	case ECollectionGroupEnum::Chaos_Traansform:
		return FGeometryCollection::TransformGroup;
	}
	check(false);
	return FName();
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
