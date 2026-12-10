// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "ShellToolset.generated.h"

namespace UE::ShellToolset
{
	class FScopedWorkingDirectory
	{
	public:
		SHELLTOOLSET_API explicit FScopedWorkingDirectory(const FString& WorkingDirectory);
		SHELLTOOLSET_API ~FScopedWorkingDirectory();
		FScopedWorkingDirectory(const FScopedWorkingDirectory&) = delete;
		FScopedWorkingDirectory& operator=(const FScopedWorkingDirectory&) = delete;

	private:
		FString ScopedWorkingDirectory;
		const FString* PreviousWorkingDirectory;
	};
}

/** Output from a process or shell command that completed without cancellation or timeout. */
USTRUCT(BlueprintType, MinimalAPI)
struct FShellExecutionResult
{
	GENERATED_BODY()

	/** Exit code, or -1 after an exit-code lookup failure. */
	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	int32 ExitCode = 0;

	/** Text written to standard output. Valid UTF-8 is preserved. Windows falls back to the OEM code page. */
	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	FString StandardOutput;

	/** Text written to standard error. Valid UTF-8 is preserved. Windows falls back to the OEM code page. */
	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	FString StandardError;

	/** This field is false in returned results because a timeout returns an error. */
	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	bool bTimedOut = false;

	/** Whether standard output exceeded its 1 MiB limit. */
	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	bool bStandardOutputTruncated = false;

	/** Whether standard error exceeded its 1 MiB limit. */
	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	bool bStandardErrorTruncated = false;
};

/** Asynchronous result for a process or shell command. */
UCLASS(BlueprintType, MinimalAPI)
class UToolCallAsyncResultShellExecution : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "ShellToolset")
	bool SetValue(const FShellExecutionResult& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(FShellExecutionResult(InValue), Value);
	}

	UPROPERTY(BlueprintReadOnly, Category = "ShellToolset")
	FShellExecutionResult Value;
};

/**
 * Runs executable files and noninteractive shell commands, then captures their output.
 */
UCLASS(BlueprintType, MinimalAPI)
class UShellToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	virtual SHELLTOOLSET_API bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;

	/**
	 * Returns the current tool working directory.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ShellToolset")
	static SHELLTOOLSET_API FString GetWorkingDirectory();

	/**
	 * Runs an executable with literal arguments.
	 *
	 * @param Executable Absolute path or executable name.
	 * @param Arguments Individual process arguments.
	 * @param WorkingDirectory Directory for the process. Relative paths use the current tool working directory. Empty uses that directory.
	 * @param TimeoutMilliseconds Positive maximum runtime in milliseconds.
	 * @return Exit state and captured output. Each output stream retains at most 1 MiB.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute"), Category = "ShellToolset")
	static SHELLTOOLSET_API UToolCallAsyncResultShellExecution* RunProcess(const FString& Executable, const TArray<FString>& Arguments, const FString& WorkingDirectory = TEXT(""), int32 TimeoutMilliseconds = 10000);

	/**
	 * Runs a command through Windows PowerShell.
	 *
	 * @param Command Shell script that can contain pipes, redirects, and shell built-ins.
	 * @param WorkingDirectory Directory for the command. Relative paths use the current tool working directory. Empty uses that directory.
	 * @param TimeoutMilliseconds Positive maximum runtime in milliseconds.
	 * @return Exit state and captured output. Each output stream retains at most 1 MiB.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute"), Category = "ShellToolset")
	static SHELLTOOLSET_API UToolCallAsyncResultShellExecution* RunShellCommand(const FString& Command, const FString& WorkingDirectory = TEXT(""), int32 TimeoutMilliseconds = 10000);
};
