// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"

#include "AnimationSequenceBrowserMenuContexts.generated.h"

class SAnimationSequenceBrowser;

UCLASS(MinimalAPI, BlueprintType)
class UAnimationSequenceBrowserContextMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<SAnimationSequenceBrowser> OwningAnimSequenceBrowser;

	UPROPERTY()
	TArray<TWeakObjectPtr<UObject>> SelectedObjects;

	UFUNCTION(BlueprintCallable, Category = AnimationEditorExtensions)
	TArray<UObject*> GetSelectedObjects() const
	{
		TArray<UObject*> Result;
		Result.Reserve(SelectedObjects.Num());
		for (const TWeakObjectPtr<UObject>& Object : SelectedObjects)
		{
			Result.Add(Object.Get());
		}
		return Result;
	}
};
