// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationEvent.h"
#include "AutomationState.h"
#include "IAutomationReport.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"

#include "AutomatedTestResults.generated.h"

/**
 * Information about a device that ran tests.
 */
USTRUCT()
struct FAutomationDeviceInfo
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FString DeviceName;

	UPROPERTY()
	FGuid Instance;

	UPROPERTY()
	FString InstanceName;

	UPROPERTY()
	FString Platform;

	UPROPERTY()
	FString OSVersion;

	UPROPERTY()
	FString Model;

	UPROPERTY()
	FString GPU;

	UPROPERTY()
	FString CPUModel;

	UPROPERTY()
	uint32 RAMInGB = 0;

	UPROPERTY()
	FString RenderMode;

	UPROPERTY()
	FString RHI;

	UPROPERTY()
	FString AppInstanceLog;
};

/**
 * Result of a single automated test, serializable to JSON via FJsonObjectConverter.
 */
USTRUCT(MinimalAPI)
struct FAutomatedTestResult
{
	GENERATED_BODY()

public:
	TSharedPtr<IAutomationReport> Test;

	UPROPERTY()
	FString TestDisplayName;

	UPROPERTY()
	FString FullTestPath;

	UPROPERTY()
	TArray<FString> Tags;

	UPROPERTY()
	EAutomationState State;

	UPROPERTY()
	TArray<FString> DeviceInstance;

	UPROPERTY()
	float Duration;

	UPROPERTY()
	FDateTime DateTime;

	FAutomatedTestResult()
		: State(EAutomationState::NotRun)
		, Duration(0)
		, DateTime(0)
		, Warnings(0)
		, Errors(0)
	{
	}

	void SetEvents(const TArray<FAutomationExecutionEntry>& InEntries, int32 InWarnings, int32 InErrors)
	{
		Entries = InEntries;
		Warnings = InWarnings;
		Errors = InErrors;
	}

	void AddEvent(EAutomationEventType EventType, const FString& InMessage)
	{
		Entries.Add(FAutomationExecutionEntry(FAutomationEvent(EventType, InMessage)));

		switch (EventType)
		{
		case EAutomationEventType::Warning:
			Warnings++;
			break;
		case EAutomationEventType::Error:
			Errors++;
			break;
		default:
			break;
		}
	}

	void SetArtifacts(const TArray<FAutomationArtifact>& InArtifacts)
	{
		Artifacts = InArtifacts;
	}

	int32 GetWarningTotal() const { return Warnings; }
	int32 GetErrorTotal() const { return Errors; }

	const TArray<FAutomationExecutionEntry>& GetEntries() const { return Entries; }
	TArray<FAutomationArtifact>& GetArtifacts() { return Artifacts; }

private:
	UPROPERTY()
	TArray<FAutomationExecutionEntry> Entries;

	UPROPERTY()
	int32 Warnings;

	UPROPERTY()
	int32 Errors;

	UPROPERTY()
	TArray<FAutomationArtifact> Artifacts;
};

/**
 * Aggregate results for a full test pass, serializable to JSON via FJsonObjectConverter.
 * This is the schema written to index.json by the AutomationController.
 */
USTRUCT(MinimalAPI)
struct FAutomatedTestPassResults
{
	GENERATED_BODY()

public:
	FAutomatedTestPassResults()
		: ReportCreatedOn(0)
		, Succeeded(0)
		, SucceededWithWarnings(0)
		, Failed(0)
		, NotRun(0)
		, InProcess(0)
		, TotalDuration(0)
		, ComparisonExported(false)
		, IsRequired(false)
	{
	}

	UPROPERTY()
	TArray<FAutomationDeviceInfo> Devices;

	UPROPERTY()
	FDateTime ReportCreatedOn;

	UPROPERTY()
	int32 Succeeded;

	UPROPERTY()
	int32 SucceededWithWarnings;

	UPROPERTY()
	int32 Failed;

	UPROPERTY()
	int32 NotRun;

	UPROPERTY()
	int32 InProcess;

	UPROPERTY()
	float TotalDuration;

	UPROPERTY()
	bool ComparisonExported;

	UPROPERTY()
	FString ComparisonExportDirectory;

	UPROPERTY()
	TArray<FAutomatedTestResult> Tests;

	TMap<FString, uint32> TestsMapIndex;

	bool IsRequired;

	int32 GetTotalTests() const
	{
		return Succeeded + SucceededWithWarnings + Failed + NotRun + InProcess;
	}

	AUTOMATIONCONTROLLER_API void AddTestResult(const IAutomationReportPtr& TestReport);
	AUTOMATIONCONTROLLER_API FAutomatedTestResult& GetTestResult(const IAutomationReportPtr& TestReport);
	AUTOMATIONCONTROLLER_API void ReBuildTestsMapIndex();
	AUTOMATIONCONTROLLER_API bool ReflectResultStateToReport(IAutomationReportPtr& TestReport);
	AUTOMATIONCONTROLLER_API void UpdateTestResultStatus(const IAutomationReportPtr& TestReport, EAutomationState State, bool bHasWarning = false);

	void ClearAllEntries()
	{
		Devices.Empty();
		Succeeded = 0;
		SucceededWithWarnings = 0;
		Failed = 0;
		NotRun = 0;
		InProcess = 0;
		TotalDuration = 0;
		IsRequired = false;
		TestsMapIndex.Empty();
		Tests.Empty();
	}

	bool ToJson(FString& OutJson)
	{
		ReportCreatedOn = FDateTime::UtcNow();
		return FJsonObjectConverter::UStructToJsonObjectString(*this, OutJson);
	}

	bool SaveToFile(const FString& FilePath)
	{
		FString Json;
		if (!ToJson(Json))
		{
			return false;
		}

		const int32 WriteAttempts = 3;
		const float SleepBetweenAttempts = 0.05f;
		for (int32 Attempt = 1; Attempt <= WriteAttempts; ++Attempt)
		{
			if (FFileHelper::SaveStringToFile(Json, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8))
			{
				return true;
			}
			FPlatformProcess::Sleep(SleepBetweenAttempts);
		}
		return false;
	}
};
