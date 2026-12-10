// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Containers/Array.h"

namespace UE::Dataflow
{
	namespace Utils
	{
		enum class EErrorCode
		{
			None = 0,
			InvalidChars = 1,
			InvalidFormatInSegment = 2,
			NumberInRangeTooBig = 3,
			InvalidRangeStartEnd = 4
		};

		/* e.g. "0, 2, 5-10, 12-15" */
		DATAFLOWCORE_API EErrorCode ParseIndicesStr(const FString& InFramesString, TArray<int32>& OutIndices);

		// Compute Min/Max value in an array
		DATAFLOWCORE_API void GetMinMaxInArray(const TArray<float>& InArray, float& OutMin, float& OutMax);
	}
}


