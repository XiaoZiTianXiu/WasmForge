// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "UObject/StrongObjectPtr.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Object.h"

namespace UEStrongObjectPtr_Private
{
	void ReleaseUObject(const UObject* InObject)
	{
		if (!GExitPurge)
		{
			InObject->ReleaseRef();
		}
	}
}
