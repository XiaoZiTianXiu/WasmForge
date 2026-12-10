// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "CEEffectorLibrary.generated.h"

class UCEEffectorEffectBase;
class UCEEffectorExtensionBase;
class UCEEffectorTypeBase;
class UCEEffectorModeBase;

/** Blueprint operations for effector */
UCLASS(MinimalAPI, DisplayName="Motion Design Effector Library")
class UCEEffectorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Retrieves all mode classes available for an effector
	 * @param OutModeClasses [Out] Available mode classes
	 */
	UFUNCTION(BlueprintCallable, Category="Motion Design|Effector|Utility")
	static CLONEREFFECTOR_API void GetEffectorModeClasses(TSet<TSubclassOf<UCEEffectorModeBase>>& OutModeClasses);

	/**
	 * Retrieves all type classes available for an effector
	 * @param OutTypeClasses [Out] Available type classes
	 */
	UFUNCTION(BlueprintCallable, Category="Motion Design|Effector|Utility")
	static CLONEREFFECTOR_API void GetEffectorTypeClasses(TSet<TSubclassOf<UCEEffectorTypeBase>>& OutTypeClasses);

	/**
	 * Retrieves all type classes available for an effector
	 * @param OutTypeNames [Out] Available type names
	 */
	UFUNCTION(BlueprintCallable, Category="Motion Design|Effector|Utility")
	static CLONEREFFECTOR_API void GetEffectorTypeNames(TSet<FName>& OutTypeNames);

	/**
	 * Retrieves all effect classes available for an effector
	 * @param OutEffectClasses [Out] Available effect classes
	 */
	UFUNCTION(BlueprintCallable, Category="Motion Design|Effector|Utility")
	static CLONEREFFECTOR_API void GetEffectorEffectClasses(TSet<TSubclassOf<UCEEffectorEffectBase>>& OutEffectClasses);
};