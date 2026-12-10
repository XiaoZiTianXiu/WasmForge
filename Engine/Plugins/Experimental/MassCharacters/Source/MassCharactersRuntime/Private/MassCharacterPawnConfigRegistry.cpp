// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterPawnConfigRegistry.h"

#include "GameFramework/Actor.h"
#include "MassEntityConfigAsset.h"
#include "UObject/Class.h"

TMap<FSoftObjectPath, TStrongObjectPtr<UMassEntityConfigAsset>>& FMassCharacterPawnConfigRegistry::GetStorage()
{
	static TMap<FSoftObjectPath, TStrongObjectPtr<UMassEntityConfigAsset>> Storage;
	return Storage;
}

void FMassCharacterPawnConfigRegistry::Register(const FSoftObjectPath& PawnClassPath, UMassEntityConfigAsset* Asset)
{
	if (PawnClassPath.IsNull() || Asset == nullptr)
	{
		return;
	}
	GetStorage().Add(PawnClassPath, TStrongObjectPtr<UMassEntityConfigAsset>(Asset));
}

void FMassCharacterPawnConfigRegistry::Unregister(const FSoftObjectPath& PawnClassPath)
{
	if (PawnClassPath.IsNull())
	{
		return;
	}
	GetStorage().Remove(PawnClassPath);
}

UMassEntityConfigAsset* FMassCharacterPawnConfigRegistry::FindForPawnClass(UClass* PawnInstanceClass)
{
	const TMap<FSoftObjectPath, TStrongObjectPtr<UMassEntityConfigAsset>>& Storage = GetStorage();
	for (UClass* Class = PawnInstanceClass; Class != nullptr && Class != AActor::StaticClass(); Class = Class->GetSuperClass())
	{
		const FSoftObjectPath Path(Class);
		if (const TStrongObjectPtr<UMassEntityConfigAsset>* Found = Storage.Find(Path))
		{
			return Found->Get();
		}
	}
	return nullptr;
}

void FMassCharacterPawnConfigRegistry::Clear()
{
	GetStorage().Empty();
}
