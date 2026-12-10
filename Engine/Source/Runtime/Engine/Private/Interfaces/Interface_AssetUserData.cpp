// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Interfaces/Interface_AssetUserData.h"

#include "Templates/SubclassOf.h"
#include "Engine/AssetUserData.h"

#if WITH_EDITOR
#include "UObject/UObjectIterator.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(Interface_AssetUserData)

void IInterface_AssetUserData::AddAssetUserData(UAssetUserData* InUserData)
{
}

UAssetUserData* IInterface_AssetUserData::GetAssetUserDataOfClass(TSubclassOf<UAssetUserData> InUserDataClass)
{
	return nullptr;
}

bool IInterface_AssetUserData::HasAssetUserDataOfClass(TSubclassOf<UAssetUserData> InUserDataClass)
{
	return GetAssetUserDataOfClass(InUserDataClass) != nullptr;
}

bool IInterface_AssetUserData::AddAssetUserDataOfClass(TSubclassOf<UAssetUserData> InUserDataClass)
{
	const UClass* DataClass = InUserDataClass.Get();
	if (DataClass != nullptr)
	{
		AddAssetUserData(NewObject<UAssetUserData>(Cast<UObject>(this), DataClass));
	}
	return GetAssetUserDataOfClass(InUserDataClass) != nullptr;
}

const TArray<UAssetUserData*>* IInterface_AssetUserData::GetAssetUserDataArray() const
{
	return nullptr;
}

void IInterface_AssetUserData::RemoveUserDataOfClass(TSubclassOf<UAssetUserData> InUserDataClass)
{
}

#if WITH_EDITOR
void IInterface_AssetUserData::AddDefaultAssetUserData()
{
	UObject* Outer = Cast<UObject>(this);
	if (!Outer)
	{
		return;
	}

	TArray<UClass*> DerivedClasses;
	GetDerivedClasses(UAssetUserData::StaticClass(), DerivedClasses);

	for (UClass* DerivedClass : DerivedClasses)
	{
		if (DerivedClass->HasAnyClassFlags(CLASS_Abstract))
		{
			continue;
		}

		const UAssetUserData* CDO = DerivedClass->GetDefaultObject<UAssetUserData>();
		if (CDO && CDO->IsDefaultDataForAsset(Outer) && !HasAssetUserDataOfClass(DerivedClass))
		{
			AddAssetUserDataOfClass(DerivedClass);
		}
	}
}
#endif // WITH_EDITOR
