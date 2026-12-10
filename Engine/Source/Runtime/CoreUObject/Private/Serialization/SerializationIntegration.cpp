// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/UObjectHash.h"
#include "UObject/LinkerLoad.h"
#include "UObject/LinkerSave.h"

/**
 * INTERNAL USE ONLY -- Do not use any of these functions in external code.
 * The internal use case is the experimental new serialization stack.
 */
namespace UE::Private::Serialization
{

UE_INTERNAL COREUOBJECT_API UObject* ResolveResource(FLinkerLoad& LinkerLoad, FPackageIndex ResourceIndex)
{
	return LinkerLoad.ResolveResource(ResourceIndex);
}

UE_INTERNAL COREUOBJECT_API bool IsUnsaveable(const FLinkerSave& LinkerSave, UObject* Object)
{
	return LinkerSave.IsUnsaveable(Object);
}

UE_INTERNAL COREUOBJECT_API void HashObject(UObjectBase* Object)
{
	::HashObject(Object);
}

UE_INTERNAL COREUOBJECT_API void UnhashObject(UObjectBase* Object)
{
	::UnhashObject(Object);
}

} // namespace UE::Private::Serialization
