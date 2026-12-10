// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"

#include "AssetEditorToolkitMenuContext.generated.h"

class FAssetEditorToolkit;

UCLASS(MinimalAPI)
class UAssetEditorToolkitMenuContext : public UObject
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintCallable, Category = "Tool Menus")
	UNREALED_API TArray<UObject*> GetEditingObjects() const;

	TWeakPtr<FAssetEditorToolkit> Toolkit;
};
