// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"

#include "Misc/Optional.h"
#include "Subsystems/EngineSubsystem.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"

#include "LogSubsystem.generated.h"

/// Provides tools for reading the Unreal Engine output log and controlling
/// log category verbosity.
UCLASS()
class ULogSubsystem : public UEngineSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/**
	 * Returns log entries from a log file. Reads the current session's log file by default,
	 * but can read other log files such as crash logs.
	 * @param LogCategory If non-empty, only returns entries from this log category (e.g. "LogTemp").
	 * @param Pattern If non-empty, only returns entries whose text matches this regular
	 *   expression.
	 * @param MaxEntries Maximum number of entries to return, taken from the end of the log.
	 *   Pass 0 for no limit.
	 * @param LogFilePath Path to the log file to read. An empty string reads the current
	 *   session's log file.
	 * @param MaxCharsPerEntry Maximum length of a single entry, so that one very long line (such
	 *   as a full plugin listing) cannot dominate the result. Longer entries are cut to this
	 *   length and a short "[truncated, N more chars]" suffix is appended, so a returned entry
	 *   can be slightly longer than this value. Pass 0 for no limit.
	 * @return A list of matching log entries in chronological order.
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Read", PythonCallable), Category = "LogSubsystem")
	TArray<FString> GetLogEntries(
		const FString& LogCategory = TEXT(""), const FString& Pattern = TEXT(""), int32 MaxEntries = 1000,
		const FString& LogFilePath = TEXT(""), int32 MaxCharsPerEntry = 2000);

	/**
	 * Returns a sorted list of log categories.
	 * @param Filter If non-empty, only returns categories whose name contains this substring.
	 * @param LogFilePath Path to a log file to parse. When empty, the current session's registered
	 *   categories are used.
	 * @return A sorted list of log category names, e.g. ["LogBlueprint", "LogTemp"].
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Read", PythonCallable), Category = "LogSubsystem")
	TArray<FString> GetLogCategories(
		const FString& Filter = TEXT(""), const FString& LogFilePath = TEXT(""));

	/**
	 * Returns the current verbosity level for a log category.
	 * @param LogCategory The log category name, e.g. "LogTemp".
	 * @return The verbosity level as a string: one of "NoLogging", "Fatal", "Error",
	 *   "Warning", "Display", "Log", "Verbose", or "VeryVerbose". Raises a script error
	 *   if the category is not found.
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Read", PythonCallable), Category = "LogSubsystem")
	FString GetVerbosity(const FString& LogCategory);

	/**
	 * Sets the verbosity level for a log category.
	 * @param LogCategory The log category name, e.g. "LogTemp".
	 * @param Verbosity The verbosity level: one of "NoLogging", "Fatal", "Error",
	 *   "Warning", "Display", "Log", "Verbose", or "VeryVerbose".
	 *   Raises a script error if the category is not registered or the verbosity is above its
	 *   compile-time maximum.
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Write", PythonCallable), Category = "LogSubsystem")
	void SetVerbosity(const FString& LogCategory, const FString& Verbosity);

	//~ Begin IToolsetProvider Interface
	virtual bool UsesInstanceDispatch() const override;
	virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider Interface

	//~ Begin USubsystem Interface
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem Interface

private:
	/**
	 * Resolves the session log path without checking it exists, so it never raises.
	 * For comparing a caller's path against the session log.
	 */
	static FString GetLogFilePathRaw();
	/**
	 * Resolves the session log path and raises a script error if the file does not exist.
	 * For when the session log is about to be read.
	 */
	static FString GetLogFilePath();
	/**
	 * True when LogFilePath is a log file under an allowed directory.
	 */
	static bool IsAllowedExternalLogPath(const FString& LogFilePath);
	static TArray<FString> ReadLogLines(const FString& LogFilePath);

	TOptional<UE::Toolset::FToolsetRegistration> ToolsetRegistration;

	friend class FLogSubsystemSpec;
};
