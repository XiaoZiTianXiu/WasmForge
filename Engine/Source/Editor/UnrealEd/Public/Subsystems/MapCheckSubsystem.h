// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"

#include "MapCheckSubsystem.generated.h"

/** Delegate broadcast once per Map Check pass for world-level checks. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMapCheck, UWorld*, World);

/** Delegate broadcast for each actor during Map Check. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMapCheckActor, AActor*, Actor);

/**
 * UMapCheckSubsystem
 * Subsystem for extending Map Check functionality from scripts (Python, Blueprint, C++).
 *
 * Bind to OnMapCheck for world-level checks, or OnMapCheckActor for per-actor checks.
 * Use the static logging helpers to report errors/warnings to the Map Check results window.
 */
UCLASS(MinimalAPI)
class UMapCheckSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Broadcast once per Map Check pass for world-level checks. */
	UPROPERTY(BlueprintAssignable, Category = "Map Check")
	FOnMapCheck OnMapCheck;

	/** Broadcast for each actor during Map Check. */
	UPROPERTY(BlueprintAssignable, Category = "Map Check")
	FOnMapCheckActor OnMapCheckActor;

	/** Log an error to the Map Check results for a specific actor. */
	UFUNCTION(BlueprintCallable, Category = "Map Check")
	static UNREALED_API void LogMapCheckError(AActor* Actor, const FString& Message);

	/** Log a warning to the Map Check results for a specific actor. */
	UFUNCTION(BlueprintCallable, Category = "Map Check")
	static UNREALED_API void LogMapCheckWarning(AActor* Actor, const FString& Message);

	/** Log an info message to the Map Check results. */
	UFUNCTION(BlueprintCallable, Category = "Map Check")
	static UNREALED_API void LogMapCheckInfo(AActor* Actor, const FString& Message);
};
