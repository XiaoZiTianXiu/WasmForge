// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

class FProperty;
class FText;
class UClass;
class UObject;
struct FAssetData;
struct FSoftObjectPath;

/**
 * What an API for scripts needs to treat assets the way the editor UI does: the permission lists a project such as
 * UEFN sets (assets a user may see, edit or reference), and the content browser virtual paths users see
 * (e.g. "/All/MyProject/..." in UEFN), which differ from internal package paths.
 */
namespace AssetScriptingUtils
{
	enum class EAssetAccess : uint8
	{
		Allowed,
		/** IAssetTools::IsObjectPathAllowed refuses the asset path. */
		PathNotAllowed,
		/** The asset, or the folder of a new asset, is hidden from the user (folder or class permission lists). */
		NotVisible,
		/** The asset can be seen but not edited, or the folder of a new asset is not writable (writable folder permission list). */
		ReadOnly,
	};

	/** Whether a user could see the asset, and edit it if bRequireWritable, in the content browser. */
	ASSETTOOLS_API EAssetAccess GetAssetAccess(const UObject& Asset, bool bRequireWritable);

	/**
	 * GetAssetAccess for an asset given by path, read from its asset registry entry so that it is not loaded.
	 * An asset the registry does not know is only checked against IAssetTools::IsObjectPathAllowed.
	 */
	ASSETTOOLS_API EAssetAccess GetAssetAccess(const FSoftObjectPath& ObjectPath, bool bRequireWritable);

	/** Whether a user could create an asset at ObjectPath ("/Package/Path/Name.Name"): its folder visible and writable, its path allowed. */
	ASSETTOOLS_API EAssetAccess GetNewAssetAccess(const FString& ObjectPath);

	enum class ENewAssetPath : uint8
	{
		Valid,
		/** Not a package path under a content root that can hold assets, e.g. a read-only root or invalid characters. */
		Invalid,
		/** An asset already exists at the path. */
		AlreadyExists,
		/** IAssetTools::IsObjectPathAllowed refuses the path. */
		PathNotAllowed,
		/** The folder is hidden from the user. */
		NotVisible,
		/** The folder is not writable. */
		ReadOnly,
	};

	/**
	 * Resolves the path a user gave for a new asset ("/Package/Path/Name", virtual paths accepted) to the package to create,
	 * with the checks the editor's asset creation applies (GetNewAssetAccess, plus no asset there yet).
	 * @param OutPackageName The internal package name, as far as it could be resolved.
	 * @param OutInvalidReason Why the path is Invalid.
	 */
	ASSETTOOLS_API ENewAssetPath ResolveNewAssetPath(const FString& Path, FString& OutPackageName, FText* OutInvalidReason = nullptr);

	/**
	 * Loads an object a user gave the path of (virtual paths accepted; a package path names its main asset, e.g.
	 * "/Game/X/Name" for "/Game/X/Name.Name"), if the user can see the asset it belongs to.
	 * @param OutAccess The access to the asset the object belongs to; Allowed when nothing was found.
	 * @return The object, null if there is none of Class or the user cannot see its asset.
	 */
	ASSETTOOLS_API UObject* LoadAccessibleObject(const FString& Path, UClass* Class, EAssetAccess* OutAccess = nullptr);

	template<typename ObjectType>
	ObjectType* LoadAccessibleObject(const FString& Path, EAssetAccess* OutAccess = nullptr)
	{
		return static_cast<ObjectType*>(LoadAccessibleObject(Path, ObjectType::StaticClass(), OutAccess));
	}

	/** The asset an object belongs to: the object itself, or its first outer that is an asset; null if none (e.g. a transient object). */
	ASSETTOOLS_API const UObject* GetOwningAsset(const UObject* Object);

	/**
	 * Whether ReferencingAsset may reference ReferencedAsset, by the editor's asset reference filter (e.g. UEFN refuses
	 * references to content of another project), as the editor's asset pickers apply it.
	 * @param OutFailureReason Why the reference is refused, as the filter gives it (may be empty).
	 */
	ASSETTOOLS_API bool PassesAssetReferenceFilter(const UObject* ReferencingAsset, const FAssetData& ReferencedAsset, FText* OutFailureReason = nullptr);

	/**
	 * PassesAssetReferenceFilter for every asset a property value references, at any depth of its structs and containers:
	 * object and interface references (a sub-object counting as the asset it belongs to), and soft references, checked by
	 * their asset registry entry so that they are not loaded. References into ReferencingAsset's own package pass.
	 * @param Value The value of Property, e.g. imported from a script before it is set.
	 * @param OutRefusedAsset The first asset refused.
	 */
	ASSETTOOLS_API bool PassesAssetReferenceFilter(const UObject* ReferencingAsset, const FProperty& Property, const void* Value,
		FText* OutFailureReason = nullptr, FAssetData* OutRefusedAsset = nullptr);

	/**
	 * Converts a path a user gave, which may be a content browser virtual path, to an internal path. Collapses ".." and
	 * duplicate slashes first, so that they cannot hide a mount point from the conversion or a permission list.
	 * @return False if a ".." cannot be collapsed; OutInternalPath is then the path as far as it was normalized.
	 */
	ASSETTOOLS_API bool TryConvertToInternalPath(const FString& Path, FString& OutInternalPath);

	/** The content browser virtual path of an internal package or object path, or the path itself when it has none. */
	ASSETTOOLS_API FString ConvertToVirtualPath(const FString& InternalPath);

	/** The content browser virtual path of the package an asset is in, e.g. for a message to the user. */
	ASSETTOOLS_API FString ConvertToVirtualPath(const UObject& Asset);

	/**
	 * Text (e.g. an exported property value) with the paths of its existing packages converted to virtual paths. Class and
	 * transient object paths are left as they are.
	 */
	ASSETTOOLS_API FString ConvertToVirtualPathsInText(const FString& Text);

	/** Text (e.g. a property value to import) with its virtual paths converted to internal paths, which importing understands. */
	ASSETTOOLS_API FString ConvertToInternalPathsInText(const FString& Text);
}
