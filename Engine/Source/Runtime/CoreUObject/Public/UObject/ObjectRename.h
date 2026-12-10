// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "HAL/Platform.h"

class UPackage;

namespace UE::Object
{
	// Helper function to rename a package which ought to have been freed but which can't be GC'd
	// because of outstanding references.
	// Allows a new copy of that package to be loaded. 
	// Flushes any internal caches (e.g. async loading) that would be broken by simply renaming the object.
	COREUOBJECT_API void RenameLeakedPackage(UPackage* Package);
}
