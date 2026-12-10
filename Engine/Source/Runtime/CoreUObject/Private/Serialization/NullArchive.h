// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Serialization/Archive.h"

class FNullArchive : public FArchive
{
	//override FObjectPtr to do nothing
	virtual FArchive& operator<<(struct FObjectPtr& Value) override
	{
		return *this;
	}
};