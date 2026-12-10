// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/PassthroughObject.h"


namespace UE::Mutable::Private
{
	PASSTHROUGH_ID GetPassthroughId(const TSoftObjectPtr<UObject>& SoftObjectPtr)
	{
		PASSTHROUGH_ID Id = GetTypeHash(SoftObjectPtr.ToSoftObjectPath().ToString().ToLower());

		if (Id == PASSTHROUGH_ID_INVALID)
		{
			++Id;
		}

		return Id;
	}
}
