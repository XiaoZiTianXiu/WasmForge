// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SubclassOf.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "EditorSubsystem.h"
#include "UObject/PropertyText.h"

#include "EditorSubsystemBlueprintLibrary.generated.h"

struct FPreviewPlatformMenuItem;

DECLARE_DYNAMIC_DELEGATE_OneParam(FOnPreviewPlatformWaitFinished, FName, PreviewPlatformName);

UCLASS(MinimalAPI)
class UEditorSubsystemBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/** Get a Local Player Subsystem from the Local Player associated with the provided context */
	UFUNCTION(BlueprintPure, Category = "Editor Subsystems", meta = (BlueprintInternalUseOnly = "true"))
	static UNREALED_API UEditorSubsystem* GetEditorSubsystem(TSubclassOf<UEditorSubsystem> Class);

	/**
	 * The names the preview platform functions take: one per entry of the Preview Platform menu. Static: fully-qualified
	 * GetOptions references (async node param) require FUNC_Static (PropertyEditorUtils).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Editor")
	static TArray<FName> GetPreviewPlatformOptions();

	/** GetOptions for a property that holds one of those names: each shown as its Preview Platform menu entry names it. */
	UFUNCTION()
	static TArray<FPropertyTextFName> GetPreviewPlatformOptionsWithFriendlyNames();

	/** The name a Preview Platform menu entry shows: its friendly name, or its shader platform's name when that platform isn't compiled in. */
	static UNREALED_API FText GetPreviewPlatformFriendlyName(const FPreviewPlatformMenuItem& Item);

	/**
	 * Toggle the Preview Platform. No-op with a warning while a SetPreviewPlatformAndWaitForCompletion is in flight.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor")
	static UNREALED_API void TogglePreviewPlatform();

	/**
	 * Sets the Preview Platform. No-op with a warning while a SetPreviewPlatformAndWaitForCompletion is in flight.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor")
	static UNREALED_API void SetPreviewPlatform(UPARAM(meta = (GetOptions = "GetPreviewPlatformOptions")) FName PreviewShaderPlatformName);

	/**
	 * Gets the Preview Platform Name
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor")
	static UNREALED_API FName GetPreviewPlatformName();

	/**
	 * Disable the Preview Platform. No-op with a warning while a SetPreviewPlatformAndWaitForCompletion is in flight.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor")
	static UNREALED_API void DisablePreviewPlatform();

	/**
	 * Script version of the Set Preview Platform And Wait For Completion node, which Python cannot use. Sets the Preview Platform,
	 * then calls OnCompleted once the shader and asset compilation queues for the change have drained, or OnFailed with the
	 * requested name when it cannot be applied (OnFailed can run before this returns).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Editor")
	static UNREALED_API void SetPreviewPlatformAndWaitForCompletion(FName PreviewShaderPlatformName, const FOnPreviewPlatformWaitFinished& OnCompleted, const FOnPreviewPlatformWaitFinished& OnFailed, float NoWorkConfirmationSeconds = 0.5f);
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPreviewPlatformChanged, FName, PreviewPlatformName);

/**
 * Sets the preview platform and completes once the editor's shader and asset compilation queues have drained after the switch.
 */
UCLASS(MinimalAPI)
class USetPreviewPlatformAndWaitForCompletionAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	/**
	 * Sets the Preview Platform and completes once the shader and asset compilation queues for the change have drained.
	 * NoWorkConfirmationSeconds is how long the queues must stay empty before Completed fires; raise it if completions sneak through while work is still trickling in.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor", meta = (BlueprintInternalUseOnly = "true"))
	static UNREALED_API USetPreviewPlatformAndWaitForCompletionAction* SetPreviewPlatformAndWaitForCompletion(UPARAM(meta = (GetOptions = "/Script/UnrealEd.EditorSubsystemBlueprintLibrary.GetPreviewPlatformOptions")) FName PreviewShaderPlatformName, float NoWorkConfirmationSeconds = 0.5f);

	virtual void Activate() override;
	virtual void SetReadyToDestroy() override;

	/** Fired once the change has fully completed, with the platform name active at that moment (None when the request resolved to the editor's default platform). */
	UPROPERTY(BlueprintAssignable)
	FOnPreviewPlatformChanged Completed;

	/** Fired with the requested name when it cannot be applied: unknown entry, unregistered shader platform, another wait in flight, or no editor. */
	UPROPERTY(BlueprintAssignable)
	FOnPreviewPlatformChanged Failed;

private:
	void HandlePreviewPlatformChangeComplete();

	FName RequestedPlatformName;
	float NoWorkConfirmationSeconds = 0.5f;
	float SecondsWithoutWork = 0.f;
};
