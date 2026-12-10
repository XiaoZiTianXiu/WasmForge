// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

#define UE_API AUDIOEDITOR_API

class UClass;
class UObject;

/** Shared checks for the script-facing audio editor subsystems. Each Check* raises a script error and returns false on failure. */
namespace UE::Audio::EditorScripting
{
	UE_API void RaiseError(const TCHAR* FunctionName, const FString& Reason);

	/** Returns Path as the Content Browser shows it (a virtual path in UEFN), or Path unchanged when it has no virtual form. */
	UE_API FString ToDisplayPath(const FString& Path);

	/** Returns Object's path as the Content Browser shows it. */
	UE_API FString ToDisplayPath(const UObject* Object);

	/** Accepts an internal or virtual package path and returns the internal path, or Path unchanged when it cannot be converted. */
	UE_API FString ToInternalPath(const FString& Path);

	// False if Asset is in a folder the current user cannot see. Transient objects always pass.
	UE_API bool CanReadAsset(const UObject* Asset);

	/** Fails if Asset is in a folder the current user cannot see. Transient objects always pass. */
	UE_API bool CheckCanReadAsset(const TCHAR* FunctionName, const UObject* Asset);

	/** Fails if Asset is read-only under the current folder permissions. Transient objects always pass. */
	UE_API bool CheckCanWriteAsset(const TCHAR* FunctionName, const UObject* Asset);

	/** Fails if new assets cannot be created under the internal PackagePath. */
	UE_API bool CheckCanWriteFolder(const TCHAR* FunctionName, const FString& PackagePath);

	/** Fails if AssetName is empty, the path is invalid or not writable, or an asset already exists there. PackagePath may be internal or virtual; OutInternalPackagePath receives the internal form. */
	UE_API bool CheckCanCreateAsset(const TCHAR* FunctionName, const FString& PackagePath, const FString& AssetName, FString& OutInternalPackagePath);

	/** Fails if the project does not allow creating assets of AssetClass. */
	UE_API bool CheckCanCreateAssetClass(const TCHAR* FunctionName, const UClass* AssetClass);

	/**
	 * Writes the config section of Settings, a defaultconfig settings object, to ConfigFile the way Project Settings does:
	 * checks the file out or adds it under source control, falling back to making it writable. Raises and returns false if
	 * the file can't be written, or where the editor hides the Project Settings tab.
	 */
	UE_API bool SaveDefaultConfig(const TCHAR* FunctionName, UObject& Settings, const FString& ConfigFile);
}

#undef UE_API
