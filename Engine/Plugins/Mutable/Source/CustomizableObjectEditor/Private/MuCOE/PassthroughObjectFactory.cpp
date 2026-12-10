// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PassthroughObjectFactory.h"


namespace UE::Mutable::Private
{
	PASSTHROUGH_ID FPassthroughObjectFactory::Add(UObject& Object, bool bDuplicate)
	{
		TSoftObjectPtr<UObject> SoftObjectPtr(&Object);
		
		PASSTHROUGH_ID Id = GetPassthroughId(SoftObjectPtr);
		while (TSoftObjectPtr<UObject>* PassthroughObject = PassthroughObjects.Find(Id))
		{
			if (*PassthroughObject == &Object)
			{
				return Id;
			}
			else
			{
				++Id;
			}
		}
	
		PassthroughObjects.Add(Id, SoftObjectPtr);
		
		if (bDuplicate)
		{
			DuplicateObjects.Add(Id);
		}

		return Id;
	}


	TMap<PASSTHROUGH_ID, TSoftObjectPtr<UObject>>& FPassthroughObjectFactory::GetAll()
	{
		return PassthroughObjects;
	}


	TArray<PASSTHROUGH_ID>& FPassthroughObjectFactory::GetDuplicate()
	{
		return DuplicateObjects;
	}
}
