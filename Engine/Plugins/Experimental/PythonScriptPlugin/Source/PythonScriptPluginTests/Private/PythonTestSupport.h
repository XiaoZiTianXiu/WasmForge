// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PythonTestSupport.generated.h"

/**
 * C++ support for Python tests, for what script has no API to do itself.
 *
 * Tests shouldn't call this directly: the unreal_test_fixtures mixin in the _unittest_runner package wraps it, and
 * restores what it installed when the test finishes, so a failing test can't leak a filter into later tests.
 */
UCLASS()
class UPythonTestSupport : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Installs a global Class Viewer filter that rejects InClass, and no other class. */
	UFUNCTION(BlueprintCallable, Category = "PythonTestSupport")
	static void RejectClass(UClass* InClass);

	/** Installs an asset reference policy that refuses any reference to InAsset, and allows every other reference. Replaces a previous call. */
	UFUNCTION(BlueprintCallable, Category = "PythonTestSupport")
	static void RejectAsset(UObject* InAsset);

		/** As RejectAsset, for an asset given by object path, which need not be loaded. */
		UFUNCTION(BlueprintCallable, Category = "PythonTestSupport")
		static void RejectAssetPath(const FString& InAssetPath);

	/** Removes the filters installed by this library, restoring whatever was installed before. Does nothing if none were. */
	UFUNCTION(BlueprintCallable, Category = "PythonTestSupport")
	static void RestoreFilters();
};
