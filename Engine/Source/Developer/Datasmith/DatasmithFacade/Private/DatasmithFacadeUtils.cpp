// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithFacadeUtils.h"
#include "DatasmithUtils.h"

FDatasmithFacadeUniqueNameProvider::FDatasmithFacadeUniqueNameProvider()
	:InternalNameProvider(MakeUnique<FDatasmithUniqueNameProvider>())
{}


const TCHAR* FDatasmithFacadeUniqueNameProvider::GenerateUniqueName(const TCHAR* BaseName)
{
	CachedGeneratedName = InternalNameProvider->GenerateUniqueName(BaseName);
	return *CachedGeneratedName;
}

void FDatasmithFacadeUniqueNameProvider::Reserve( int32 NumberOfName )
{
	InternalNameProvider->Reserve(NumberOfName);
}

void FDatasmithFacadeUniqueNameProvider::AddExistingName(const TCHAR* Name)
{
	InternalNameProvider->AddExistingName(Name);
}

void FDatasmithFacadeUniqueNameProvider::RemoveExistingName(const TCHAR* Name)
{
	InternalNameProvider->RemoveExistingName(Name);
}
