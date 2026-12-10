// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CityHash.h"

template<typename T>
uint64 AppendCityHash(const T& Value, uint64 Seed)
{
	return CityHash64WithSeed((const char*)&Value, sizeof(Value), Seed);
}
