// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/IClassReinstancer.h"

namespace UE::Private
{
	COREUOBJECT_API FReinstanceClassesPrepassFPtr GCreateClassReinstancerFPtr = nullptr;
}

TUniquePtr<UE::Private::IClassReinstancer> UE::Private::CreateClassReinstancer(TArray<UClass*>& InOutClasses)
{
	if (GCreateClassReinstancerFPtr)
	{
		return (*GCreateClassReinstancerFPtr)(InOutClasses);
	}
	return {};
}