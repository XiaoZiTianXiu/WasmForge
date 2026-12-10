// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetData.h"

class USceneComponent;
class FJsonObject;
class FString;
class AActor;

namespace DatasmithImportFactoryHelper
{
	TSharedPtr<FJsonObject> LoadJsonFile(const FString& JsonFilename);

	void ComputeBounds( USceneComponent* ActorComponent, FBox& Bounds );

	void SetupSceneViewport(AActor* SceneActor, TArray<FAssetData>& AssetDataList);
}
