// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/CoreReflectedTypeAccessors.h"

class UClass;
class UScriptStruct;

/*-----------------------------------------------------------------------------
C++ templated Static(Class/Struct) retrieval function prototypes.
-----------------------------------------------------------------------------*/

template<typename ClassType> inline UClass* StaticClass()
{
	return ClassType::StaticClass();
}

template<typename StructType> inline UScriptStruct* StaticStruct()
{
	return StructType::StaticStruct();
}
