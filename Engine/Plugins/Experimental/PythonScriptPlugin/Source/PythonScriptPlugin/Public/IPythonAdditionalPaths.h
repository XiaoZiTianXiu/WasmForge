// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"

/**
 * Interface for managing additional paths added to the Python sys.path via IPythonScriptPlugin (@see IPythonScriptPlugin::GetAdditionalPathsInterface).
 */
class IPythonAdditionalPaths
{
public:
	virtual ~IPythonAdditionalPaths() = default;

	/**
	 * Add the given path to sys.path.
	 * @note This API is designed to add paths outside of the standard UE paths (eg, a plugin that downloads Python scripts to a scratch location), and each path can only have a single owner.
	 *       If the path being added already exists in sys.path then this function will return false, and the requested path is NOT tracked to your owner, and MAY be removed at any point in the future.
	 * 
	 * @param Path				The path to add to sys.path; this must be an absolute path that exists on disk!
	 * @param Owner				An optional name to identify what owns this path (eg, the plugin or system name).
	 *							If omitted, the caller must release the registration with RemoveAdditionalPath.
	 * @param MountPointRoot	An optional and valid FPackageName root mount point (eg, "/MyPlugin/Python/AdditionalStuff") to allow types generated from this additional path to have stable names
	 *							(eg, "/MyPlugin/Python/AdditionalStuff/MyPythonClass_PY.MyPythonClass"), rather than unstable names (eg, "/Engine/PythonTypes.MyPythonClass_0x12345678")
	 * 
	 * Registering an additional path does not create a content mount or run startup scripts.
	 *
	 * When Owner identifies a plugin and MountPointRoot is within that plugin's /<Plugin>/Python
	 * subtree, generated types are automatically purged when the plugin's content mount is dismounted.
	 * This cleanup is skipped during shutdown or engine exit, and while another registration or
	 * content mount still uses an overlapping root. Managed Python content modules perform their own cleanup.
	 *
	 * Removing an additional-path registration alone does not unload imported modules or purge generated types.
	 * If a managed Python content module shares this path, unloading that module still performs its
	 * normal cleanup, but preserves the sys.path entry until the additional-path registration is removed.
	 *
	 * @return True if the path was added; false if invalid or already on sys.path.
	 */
	virtual bool AddAdditionalPath(const FString& Path, const FName Owner = NAME_None, const FString& MountPointRoot = FString()) = 0;

	/**
	 * Release the additional-path registration without unloading modules or generated types.
	 * A path also managed by a content mount stays in sys.path until that mount releases it.
	 *
	 * @param Path	The path to remove from sys.path, as was previously passed to AddAdditionalPath.
	 * @param Owner An optional name to identify what owns this path, as was previously passed to AddAdditionalPath.
	 *
	 * @return True if the registration was removed, or false if it was not registered.
	 */
	virtual bool RemoveAdditionalPath(const FString& Path, const FName Owner = NAME_None) = 0;

	/**
	 * Release all additional paths associated with the given owner. Content-managed search paths remain in sys.path.
	 * 
	 * @param Owner	The name of what owns the paths to remove.
	 * 
	 * @return True if the owner existed and its registrations were removed, or false if unregistered.
	 */
	virtual bool RemoveAdditionalPaths(const FName Owner) = 0;

	/**
	 * Get any additional paths that have been registered to any owner.
	 * 
	 * @param OutPaths Array to append the additional paths to.
	 */
	virtual void GetAdditionalPaths(TArray<FString>& OutPaths) const = 0;

	/**
	 * Get the additional paths that have been registered to the given owner.
	 * 
	 * @param Owner		The name of what owns the paths to get.
	 * @param OutPaths	Array to append the additional paths to.
	 * 
	 * @return True if the owner existed, or false if the owner wasn't registered.
	 */
	virtual bool GetAdditionalPaths(const FName Owner, TArray<FString>& OutPaths) const = 0;

	/**
	 * Give a filename under an additional path (eg, "D:/AdditionalPath/Foo/Bar.py"), attempt to convert it to the equivalent mount point path (eg, "/MyPlugin/Python/AdditionalStuff/Foo/Bar").
	 * @note This only works for additional paths that specified a MountPointRoot during AddAdditionalPath, and works in the same way as FPackageName::TryConvertFilenameToLongPackageName.
	 * 
	 * @param Filename		The filename to attempt to convert to mount path form; this must be an absolute filename!
	 * @param OutMountPoint	The buffer to append the mount point name to.
	 * 
	 * @return True if the conversion was possible, or false otherwise.
	 */
	virtual bool TryConvertFilenameToAdditionalPathMountPoint(FStringView Filename, FString& OutMountPoint) const = 0;
	virtual bool TryConvertFilenameToAdditionalPathMountPoint(FStringView Filename, FStringBuilderBase& OutMountPoint) const = 0;
};
