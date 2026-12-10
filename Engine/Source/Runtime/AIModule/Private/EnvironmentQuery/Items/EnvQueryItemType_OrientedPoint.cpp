// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnvironmentQuery/Items/EnvQueryItemType_OrientedPoint.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EnvQueryItemType_OrientedPoint)

UEnvQueryItemType_OrientedPoint::UEnvQueryItemType_OrientedPoint(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	ValueSize = sizeof(FEnvQueryItemOrientedPointData);
}

void UEnvQueryItemType_OrientedPoint::SetValue(uint8* RawData, const FTransform& Transform)
{
	const FEnvQueryItemOrientedPointData SlotData(Transform);
	SetValue(RawData, SlotData);
}

void UEnvQueryItemType_OrientedPoint::SetValue(uint8* RawData, const FEnvQueryItemOrientedPointData& Value)
{
	return SetValueInMemory<FEnvQueryItemOrientedPointData>(RawData, Value);
}

FEnvQueryItemOrientedPointData UEnvQueryItemType_OrientedPoint::GetValue(const uint8* RawData)
{
	return GetValueFromMemory<FEnvQueryItemOrientedPointData>(RawData);
}

FVector UEnvQueryItemType_OrientedPoint::GetItemLocation(const uint8* RawData) const
{
	const FEnvQueryItemOrientedPointData LocationData = GetValue(RawData);
	return LocationData.NavLocation.Location;
}

FRotator UEnvQueryItemType_OrientedPoint::GetItemRotation(const uint8* RawData) const
{
	const FEnvQueryItemOrientedPointData LocationData = GetValue(RawData);
	return LocationData.Rotation;
}

FString UEnvQueryItemType_OrientedPoint::GetDescription(const uint8* RawData) const
{
	const FEnvQueryItemOrientedPointData LocationData = GetValue(RawData);
	return FString::Printf(TEXT("(Loc:%s, Rot:%s)"), *LocationData.NavLocation.Location.ToString(), *LocationData.Rotation.ToString());
}
