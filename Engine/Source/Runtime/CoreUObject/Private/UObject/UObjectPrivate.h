// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Logging/LogMacros.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectBase.h"

class UClass;

DECLARE_LOG_CATEGORY_EXTERN(LogUObjectBootstrap, Display, Display);

// Processes the first stage of compiled in UObjects i.e. creating them and adding them to the global array and hash
// Does not do further initialization i.e. linking classes/structs/properties
void UObjectProcessRegistrants();

#if UE_WITH_DELAY_REGISTERED_MODULES
namespace UE::CoreUObject::Private
{
	// Whether compiled-in types of unloaded modules are delayed (see SetDelayCompiledInTypesOfUnloadedModules)
	bool IsDelayingCompiledInTypes();

	// Whether a /Script or Verse native interface package belongs to a linked module while delaying compiled-in types
	bool IsCompiledInPackageOfLinkedModule(FStringView PackageName);

	// Whether Class is a native class that was only allocated, not constructed, because its module's compiled-in types
	// are delayed. Native classes that no registration constructs (intrinsic ones such as UObjectRedirector, or loaded
	// ones with a native counterpart) don't count, since their module's types aren't delayed. Game thread only; Class
	// must be registered as an object, so it has its package.
	bool IsAllocatedClassOfDelayedModule(const UClass* Class);

	// Registers the delayed compiled-in types of a /Script or Verse native interface package's module now, game thread
	// only. Returns whether they were delayed and are now fully registered: before the engine's first processing pass
	// only their inner registration runs, as for a module loading then, and this returns false.
	bool RegisterDelayedCompiledInTypes(FName PackageName);
}
#endif
