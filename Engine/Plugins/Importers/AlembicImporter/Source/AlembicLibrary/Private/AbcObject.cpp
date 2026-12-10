// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AbcObject.h"

IAbcObject::IAbcObject(const Alembic::Abc::IObject& InObject, const FAbcFile* InFile, IAbcObject* InParent) : Parent(InParent), File(InFile), Object(InObject), bConstant(false), MinTime(TNumericLimits<float>::Max())
, MaxTime(TNumericLimits<float>::Min()), StartFrameIndex(0), NumSamples(0)
{
	Name = FString(Object.getName().c_str());

	for (int32 Index = 0; Index < MaxNumberOfResidentSamples; ++Index)
	{
		FrameTimes[Index] = 0.f;
		ResidentSampleIndices[Index] = INDEX_NONE;
		InUseSamples[Index] = false;
	}
}

float IAbcObject::GetTimeForFrameIndex(const int32 FrameIndex) const
{
	for (int32 Index = 0; Index < MaxNumberOfResidentSamples; ++Index)
	{
		if (ResidentSampleIndices[Index] == FrameIndex)
		{
			return FrameTimes[Index];
		}
	}

	return 0.0f;
}
