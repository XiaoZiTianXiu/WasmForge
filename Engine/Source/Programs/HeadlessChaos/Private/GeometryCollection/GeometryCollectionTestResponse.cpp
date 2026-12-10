// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCollection/GeometryCollectionTestResponse.h"

namespace GeometryCollectionTest
{

	void ExampleResponse::ExpectTrue(bool Condition, FString Reason) 
	{
		ErrorFlag |= !Condition;
		if (!Condition)
		{
			Reasons.Add(Reason);
		}
	}
}