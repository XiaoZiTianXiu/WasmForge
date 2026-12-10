// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FRange
{
	uint32	Begin;
	uint32	End;

	uint32	Num() const { return End - Begin; }

	bool operator<( const FRange& Other) const { return Begin < Other.Begin; }
};