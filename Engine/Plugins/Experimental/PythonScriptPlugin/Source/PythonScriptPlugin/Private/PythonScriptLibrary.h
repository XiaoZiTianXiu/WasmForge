// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PythonScriptTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PythonScriptLibrary.generated.h"

UCLASS()
class UPythonScriptLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Check to see whether Python support is available in the current environment.
	 * @note This may return false until IsPythonConfigured is true.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Execution")
	static bool IsPythonAvailable();

	/**
	 * Check to see whether Python has been configured.
	 * @note Python may be configured but not yet be initialized (@see IsPythonInitialized).
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Execution")
	static bool IsPythonConfigured();

	/**
	 * Check to see whether Python has been initialized and is ready to use.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Execution")
	static bool IsPythonInitialized();

	/**
	 * Force Python to be enabled and initialized, regardless of the settings that control its default enabled state.
	 * @return True if Python was requested to be enabled. Use IsPythonInitialized to verify that it actually initialized.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Execution")
	static bool ForceEnablePythonAtRuntime();

	/**
	 * Execute the given Python command.
	 * @param PythonCommand The command to run. This may be literal Python code, or a file (with optional arguments) that you want to run.
	 * @return true if the command ran successfully, false if there were errors (the output log will show the errors).
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Execution")
	static bool ExecutePythonCommand(UPARAM(meta=(MultiLine=True)) const FString& PythonCommand);

	/**
	 * Execute the given Python command.
	 * @param PythonCommand The command to run. This may be literal Python code, or a file (with optional arguments) that you want to run.
	 * @param ExecutionMode Controls the mode used to execute the command.
	 * @param FileExecutionScope Controls the scope used when executing Python files.
	 * @param CommandResult The result of running the command. On success, for EvaluateStatement mode this will be the actual result of running the command, and will be None in all other cases. On failure, this will be the error information (typically a Python exception trace).
	 * @param LogOutput The log output captured while running the command.
	 * @return true if the command ran successfully, false if there were errors (the output log will show the errors).
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Execution", meta=(DisplayName="Execute Python Command (Advanced)", AdvancedDisplay="ExecutionMode,FileExecutionScope"))
	static bool ExecutePythonCommandEx(UPARAM(meta=(MultiLine=True)) const FString& PythonCommand, FString& CommandResult, TArray<FPythonLogOutputEntry>& LogOutput, const EPythonCommandExecutionMode ExecutionMode = EPythonCommandExecutionMode::ExecuteFile, const EPythonFileExecutionScope FileExecutionScope = EPythonFileExecutionScope::Private);

	/**
	 * Execute a Python script with argument marshaling.
	 * @param PythonScript This literal Python code to run.
	 * @param PythonInputs The variadic input argument names (internal; set by UK2Node_ExecutePythonScript).
	 * @param PythonOutputs The variadic output argument names (internal; set by UK2Node_ExecutePythonScript).
	 * @return true if the command ran successfully, false if there were errors (the output log will show the errors).
	 */
    UFUNCTION(BlueprintCallable, CustomThunk, Category = "Python|Execution", meta=(Variadic, BlueprintInternalUseOnly="true"), DisplayName = "Execute Python Script")
    static bool ExecutePythonScript(UPARAM(meta=(MultiLine=True)) const FString& PythonScript, const TArray<FString>& PythonInputs, const TArray<FString>& PythonOutputs);
	DECLARE_FUNCTION(execExecutePythonScript);

	/**
	 * Add the given path to sys.path.
	 * @note This API is designed to add paths outside of the standard UE paths (eg, a plugin that downloads Python scripts to a scratch location), and each path can only have a single owner.
	 *       If the path being added already exists in sys.path then this function will return false, and the requested path is NOT tracked to your owner, and MAY be removed at any point in the future.
	 *
	 * @param Path				The path to add to sys.path; this must be an absolute path that exists on disk!
	 * @param Owner				An optional name to identify what owns this path (eg, the plugin or system name).
	 * @param MountPointRoot	An optional and valid FPackageName root mount point (eg, "/MyPlugin/AdditionalPython") to allow types generated from this additional path to have stable names
	 *							(eg, "/MyPlugin/AdditionalPython/MyPythonClass_PY.MyPythonClass"), rather than unstable names (eg, "/Engine/PythonTypes.MyPythonClass_0x12345678")
	 *
	 * MountPointRoot controls naming only; it does not create a content mount or a managed Python Content Module.
	 * This API does not run startup scripts or automatically unload imported modules. The caller normally owns type cleanup.
	 * During normal editor operation, if Owner matches a plugin name and MountPointRoot is under that plugin's
	 * /<Plugin>/Python subtree, dismounting the original content mount purges those generated types and clears instance
	 * references unless an overlapping active producer still owns the root. This cleanup is skipped during shutdown
	 * or engine exit. Roots outside that subtree remain caller-owned.
	 *
	 * @return True if the path was added; false if invalid or already on sys.path.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Paths")
	static bool AddAdditionalPath(const FString& Path, const FName Owner = NAME_None, const FString& MountPointRoot = FString());

	/**
	 * Remove an additional path from sys.path without unloading modules or types. Paths managed by a content mount raise a Python RuntimeError without changing state.
	 *
	 * @param Path	The path to remove from sys.path, as was previously passed to AddAdditionalPath.
	 * @param Owner An optional name to identify what owns this path, as was previously passed to AddAdditionalPath.
	 *
	 * @return True if the path was removed; false if unregistered or removal was rejected.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Paths")
	static bool RemoveAdditionalPath(const FString& Path, const FName Owner = NAME_None);

	/**
	 * Remove all additional paths for the owner without unloading modules or types. If a content mount manages any path, reject the whole request with a Python RuntimeError.
	 *
	 * @param Owner	The name of what owns the paths to remove.
	 *
	 * @return True if the owner existed and its paths were removed; false if unregistered or removal was rejected.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Paths")
	static bool RemoveAdditionalPaths(const FName Owner);

	/**
	 * Get any additional paths that have been registered to any owner.
	 *
	 * @param OutPaths Array to append the additional paths to.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Paths")
	static void GetAllAdditionalPaths(TArray<FString>& OutPaths);

	/**
	 * Get the additional paths that have been registered to the given owner.
	 *
	 * @param Owner		The name of what owns the paths to get.
	 * @param OutPaths	Array to append the additional paths to.
	 *
	 * @return True if the owner existed, or false if the owner wasn't registered.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Paths")
	static bool GetAdditionalPaths(const FName Owner, TArray<FString>& OutPaths);

	/**
	 * Give a filename under an additional path (eg, "D:/AdditionalPath/Foo/Bar.py"), attempt to convert it to the equivalent mount point path (eg, "/MyPlugin/AdditionalPython/Foo/Bar").
	 * @note This only works for additional paths that specified a MountPointRoot during AddAdditionalPath, and works in the same way as FPackageName::TryConvertFilenameToLongPackageName.
	 *
	 * @param Filename		The filename to attempt to convert to mount path form; this must be an absolute filename!
	 * @param OutMountPoint	The buffer to append the mount point name to.
	 *
	 * @return True if the conversion was possible, or false otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Python|Paths")
	static bool TryConvertFilenameToAdditionalPathMountPoint(const FString& Filename, FString& OutMountPoint);
};
