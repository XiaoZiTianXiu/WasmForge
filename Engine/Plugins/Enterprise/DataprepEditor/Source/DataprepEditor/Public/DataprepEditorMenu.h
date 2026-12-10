// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DataprepEditorMenu.generated.h"

UCLASS()
class DATAPREPEDITOR_API UDataprepEditorContextMenuContext : public UObject
{
	GENERATED_BODY()

public:

	UPROPERTY()
	TArray< TObjectPtr<UObject> > SelectedObjects;

	UPROPERTY()
	TObjectPtr<class UDataprepAssetInterface> DataprepAsset;
};
