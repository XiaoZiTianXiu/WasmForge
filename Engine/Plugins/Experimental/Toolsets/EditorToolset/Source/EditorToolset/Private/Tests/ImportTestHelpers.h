// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"

class FAutomationTestBase;

namespace UE::EditorToolset::Testing
{
	/** Writes Content to a new uniquely named file under the project's Intermediate directory and returns its path. */
	FString WriteTempFile(const FString& Prefix, const FString& Extension, const FString& Content);

	/** Creates an Actor Blueprint at Folder/AssetName, an asset of a class no import tool produces. */
	UObject* CreateBlockingBlueprint(const FString& Folder, const FString& AssetName);

	/** Creates a folder at Folder/AssetName, so an import there collides with it. */
	bool CreateBlockingFolder(const FString& Folder, const FString& AssetName);

	/**
	 * Sets or clears the read-only flag on Asset's saved package file, so its next save fails.
	 * Returns false if the package has no file on disk.
	 */
	bool SetPackageFileReadOnly(const UObject* Asset, bool bReadOnly);

	/** Declares the errors SavePackage logs when it cannot overwrite a read-only package file. */
	void AddExpectedSaveFailureErrors(FAutomationTestBase& Test);
}

#endif // WITH_DEV_AUTOMATION_TESTS
