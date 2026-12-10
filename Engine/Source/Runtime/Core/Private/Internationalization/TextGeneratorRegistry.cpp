// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/TextGeneratorRegistry.h"

#include "Misc/AssertionMacros.h"
#include "Misc/ScopeLock.h"
#include "Templates/UnrealTemplate.h"

FTextGeneratorRegistry& FTextGeneratorRegistry::Get()
{
	static FTextGeneratorRegistry Instance;
	return Instance;
}

FText::FCreateTextGeneratorDelegate FTextGeneratorRegistry::FindRegisteredTextGenerator( FName TypeID ) const
{
	FScopeLock ScopeLock(&TextGeneratorFactoryMapLock);
	const FText::FCreateTextGeneratorDelegate* Result = TextGeneratorFactoryMap.Find(TypeID);
	return Result ? *Result : FText::FCreateTextGeneratorDelegate();
}

void FTextGeneratorRegistry::RegisterTextGenerator( FName TypeID, FText::FCreateTextGeneratorDelegate FactoryFunction )
{
	FScopeLock ScopeLock(&TextGeneratorFactoryMapLock);
	check(FactoryFunction.IsBound());
	ensureAlways(!TextGeneratorFactoryMap.Contains(TypeID));
	TextGeneratorFactoryMap.Add(TypeID, MoveTemp(FactoryFunction));
}

void FTextGeneratorRegistry::UnregisterTextGenerator( FName TypeID )
{
	FScopeLock ScopeLock(&TextGeneratorFactoryMapLock);
	TextGeneratorFactoryMap.Remove(TypeID);
}
