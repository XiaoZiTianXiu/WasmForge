// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/ModelessDetailsSections.h"

using namespace UE::ModelessTools;

FModelessDetailsSections* FModelessDetailsSections::Instance = nullptr;
TMap<FName, TMap<FName, FName>> FModelessDetailsSections::AllSectionMappings;

FModelessDetailsSections* FModelessDetailsSections::Get()
{
	if (!Instance)
	{
		Instance = new FModelessDetailsSections();
	}
	return Instance;
}

void FModelessDetailsSections::RegisterMapping(const FName& PropertySetName, const TMap<FName, FName>& CategoryToSection)
{
	if (TMap<FName, FName>* Existing = AllSectionMappings.Find(PropertySetName))
	{
		for (const TPair<FName, FName>& Pair : CategoryToSection)
		{
			Existing->Add(Pair.Key, Pair.Value);
		}
		return;
	}
	AllSectionMappings.Add(PropertySetName, CategoryToSection);
}

TMap<FName, FName> FModelessDetailsSections::GetSectionMappings(const FName& PropertySetName)
{
	if (TMap<FName, FName>* CategoryToSectionMap = AllSectionMappings.Find(PropertySetName))
	{
		return *CategoryToSectionMap;
	}
	return TMap<FName, FName>();
}
