// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"

class UClass;
class UMassEntityConfigAsset;

/**
 * Plugin-scope side-channel that lets a runtime-injected UMassCharacterComponent find its entity
 * config asset. AddComponentRequest can't carry payload data, so UGameFeatureAction_MassCharactersSetup
 * publishes (PawnClassPath, Asset) here on activation and the component reads it from OnRegister.
 *
 * Keys are soft paths so the GFA never has to load the pawn class. Values are strong refs so the
 * asset stays loaded while pawns of that class can spawn; the GFA MUST Unregister on deactivation
 * or the strong ref blocks the game feature plugin from unloading.
 */
class FMassCharacterPawnConfigRegistry
{
public:
	/** Last-write-wins if PawnClassPath is already registered. */
	static void Register(const FSoftObjectPath& PawnClassPath, UMassEntityConfigAsset* Asset);

	static void Unregister(const FSoftObjectPath& PawnClassPath);

	/** Walks PawnInstanceClass up the inheritance chain and returns the asset registered against the
	 *  first matching ancestor.
	 *
	 *  Contract: game-thread only. The returned raw pointer aliases the storage's TStrongObjectPtr;
	 *  callers must promote it to a hard reference before any subsequent registry mutation. */
	static UMassEntityConfigAsset* FindForPawnClass(UClass* PawnInstanceClass);

	/** Defense-in-depth for paths that skip GFA deactivation (editor restart, abnormal teardown). */
	static void Clear();

private:
	static TMap<FSoftObjectPath, TStrongObjectPtr<UMassEntityConfigAsset>>& GetStorage();
};
