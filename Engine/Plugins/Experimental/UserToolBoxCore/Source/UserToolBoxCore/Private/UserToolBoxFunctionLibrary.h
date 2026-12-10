// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UserToolBoxFunctionLibrary.generated.h"

/**
 * 
 */
UCLASS()
class UUserToolBoxFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	static const FSlateBrush	DefaultBrush;
	
	UFUNCTION(BlueprintCallable, Category=" User Toolbox Library")
	static const FSlateBrush& GetBrushById(FString Name);

	UFUNCTION(BlueprintCallable, Category=" User Toolbox Library")
	static TArray<FName> GetAllSlateStyle();

	UFUNCTION(BlueprintCallable, Category=" User Toolbox Library")
	static const FSlateBrush& GetBrushByStyleAndId(FName StyleName, FName Id);

	
};
