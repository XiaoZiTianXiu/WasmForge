// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreZenQuery.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "IoStoreConfigHelpers.h"

namespace IoStoreZenQuery
{

TSharedPtr<FJsonObject> BuildToJsonObject(const FCloudBuild& Build)
{
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("buildId"), Build.BuildId);
	Obj->SetStringField(TEXT("buildName"), Build.BuildName);
	Obj->SetStringField(TEXT("changelist"), Build.Changelist);
	Obj->SetStringField(TEXT("bucket"), Build.BucketId);
	Obj->SetStringField(TEXT("namespace"), Build.Namespace);
	Obj->SetStringField(TEXT("createdAt"), Build.CreatedAt.ToString());

	TArray<TSharedPtr<FJsonValue>> PlatformArray;
	for (const FString& P : Build.Platforms)
	{
		PlatformArray.Add(MakeShared<FJsonValueString>(P));
	}
	Obj->SetArrayField(TEXT("platforms"), PlatformArray);
	return Obj;
}

int32 RunZenCommand(const FString& ZenExePath, const FString& Command, FString& OutResult,
	double TimeoutSeconds, FOutputCallback OnOutput, FCancellationCheck IsCancelled)
{
	FString FullCommand = FString::Printf(TEXT("\"%s\" %s"), *ZenExePath, *Command);

	UE_LOGF(LogTemp, Display, "Running: %ls", *FullCommand);

	void* ReadPipe = nullptr;
	void* WritePipe = nullptr;
	if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
	{
		UE_LOGF(LogTemp, Error, "Failed to create pipe for zen.exe process (platform limitation or resource exhaustion)");
		return -1;
	}

	FProcHandle ProcHandle = FPlatformProcess::CreateProc(
		*ZenExePath,
		*Command,
		false,
		true,
		true,
		nullptr,
		0,
		nullptr,
		WritePipe,
		ReadPipe
	);

	if (!ProcHandle.IsValid())
	{
		UE_LOGF(LogTemp, Error, "Failed to launch zen.exe");
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		return -1;
	}

	// Close parent's copy of write pipe - child has its own copy
	// This ensures proper EOF detection when child closes its write handle
	FPlatformProcess::ClosePipe(0, WritePipe);

	// Track progress
	double StartTime = FPlatformTime::Seconds();
	double LastProgressTime = StartTime;

	// Wait for process to complete with timeout (default 2 hours)
	while (FPlatformProcess::IsProcRunning(ProcHandle))
	{
		// Check for timeout
		double CurrentTime = FPlatformTime::Seconds();
		double ElapsedTime = CurrentTime - StartTime;
		if (ElapsedTime > TimeoutSeconds)
		{
			UE_LOGF(LogTemp, Error, "zen.exe operation timed out after %.1f hours", ElapsedTime / 3600.0);
			FPlatformProcess::TerminateProc(ProcHandle, true);
			FPlatformProcess::ClosePipe(ReadPipe, 0);
			FPlatformProcess::CloseProc(ProcHandle);
			return -1;
		}

		FPlatformProcess::Sleep(0.05f);

		// Read output
		FString NewOutput = FPlatformProcess::ReadPipe(ReadPipe);
		if (!NewOutput.IsEmpty())
		{
			OutResult += NewOutput;
			// Limit OutResult size to prevent OOM on very verbose/long-running commands
			const int32 MaxOutputSize = 50000;
			if (OutResult.Len() > MaxOutputSize)
			{
				OutResult = OutResult.Right(MaxOutputSize);
			}
			UE_LOGF(LogTemp, Display, "%ls", *NewOutput.TrimStartAndEnd());
			LastProgressTime = FPlatformTime::Seconds();
		}

		// Always call output callback so callers can pump UI even during silent periods
		if (OnOutput)
		{
			OnOutput(NewOutput, CurrentTime - StartTime);
		}

		// Check if caller requested cancellation
		if (IsCancelled && IsCancelled())
		{
			UE_LOGF(LogTemp, Warning, "Cancellation requested - terminating zen.exe");
			FPlatformProcess::TerminateProc(ProcHandle, true);
			FPlatformProcess::ClosePipe(ReadPipe, 0);
			FPlatformProcess::CloseProc(ProcHandle);
			return -1;
		}
	}

	// Read any remaining output
	FString FinalOutput = FPlatformProcess::ReadPipe(ReadPipe);
	if (!FinalOutput.IsEmpty())
	{
		OutResult += FinalOutput;
		const int32 MaxOutputSize = 50000;
		if (OutResult.Len() > MaxOutputSize)
		{
			OutResult = OutResult.Right(MaxOutputSize);
		}
		UE_LOGF(LogTemp, Display, "%ls", *FinalOutput.TrimStartAndEnd());

		if (OnOutput)
		{
			OnOutput(FinalOutput, FPlatformTime::Seconds() - StartTime);
		}
	}

	int32 ReturnCode = 0;
	FPlatformProcess::GetProcReturnCode(ProcHandle, &ReturnCode);

	double TotalTime = FPlatformTime::Seconds() - StartTime;
	int32 TotalMinutes = (int32)TotalTime / 60;
	int32 TotalSeconds = (int32)TotalTime % 60;
	UE_LOGF(LogTemp, Display, "zen.exe completed in %02d:%02d (exit code: %d)",
		TotalMinutes, TotalSeconds, ReturnCode);

	FPlatformProcess::CloseProc(ProcHandle);
	FPlatformProcess::ClosePipe(ReadPipe, 0);

	// Give zen.exe background threads time to finish file operations before returning
	if (ReturnCode == 0)
	{
		UE_LOGF(LogTemp, Display, "Waiting for zen.exe background operations to complete...");
		FPlatformProcess::Sleep(2.0f);
	}

	return ReturnCode;
}

bool QueryNamespaces(const FString& ZenExePath, const FString& OidcExePath, const FString& ProxyUrl,
	TArray<FCloudNamespace>& OutNamespaces, FString& OutError)
{
	// Ensure intermediate directory exists
	FString IntermediateDir = FPaths::ProjectIntermediateDir();
	if (!IFileManager::Get().DirectoryExists(*IntermediateDir))
	{
		if (!IFileManager::Get().MakeDirectory(*IntermediateDir, true))
		{
			OutError = TEXT("Failed to create intermediate directory");
			return false;
		}
	}

	FString TempResultPath = FPaths::CreateTempFilename(*IntermediateDir, TEXT("namespaces_"), TEXT(".json"));
	FString Command = FString::Printf(
		TEXT("builds list-namespaces --recursive --host \"%s\" --oidctoken-exe-path \"%s\" --result-path \"%s\""),
		*IoStoreConfig::EscapeCommandLineArgument(ProxyUrl),
		*IoStoreConfig::EscapeCommandLineArgument(OidcExePath),
		*IoStoreConfig::EscapeCommandLineArgument(TempResultPath)
	);

	FString Result;
	int32 ExitCode = RunZenCommand(ZenExePath, Command, Result);

	if (ExitCode != 0 || !FPaths::FileExists(TempResultPath))
	{
		OutError = FString::Printf(TEXT("Failed to query namespaces. Exit code: %d"), ExitCode);
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		IFileManager::Get().Delete(*TempResultPath);
		return false;
	}

	// Parse JSON result
	FString JsonString;
	if (!FFileHelper::LoadFileToString(JsonString, *TempResultPath))
	{
		OutError = TEXT("Failed to read namespace result file");
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		IFileManager::Get().Delete(*TempResultPath);
		return false;
	}

	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	OutNamespaces.Empty();

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid())
	{
		OutError = TEXT("Failed to deserialize namespace JSON response");
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		IFileManager::Get().Delete(*TempResultPath);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Results;
	if (!JsonObject->TryGetArrayField(TEXT("results"), Results))
	{
		OutError = TEXT("Namespace JSON response missing 'results' array");
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		IFileManager::Get().Delete(*TempResultPath);
		return false;
	}

	for (const TSharedPtr<FJsonValue>& ResultValue : *Results)
	{
		const TSharedPtr<FJsonObject>* ResultObj;
		if (ResultValue->TryGetObject(ResultObj))
		{
			FString NamespaceName;
			if ((*ResultObj)->TryGetStringField(TEXT("name"), NamespaceName))
			{
				FCloudNamespace Namespace(NamespaceName);

				const TArray<TSharedPtr<FJsonValue>>* Items;
				if ((*ResultObj)->TryGetArrayField(TEXT("items"), Items))
				{
					for (const TSharedPtr<FJsonValue>& ItemValue : *Items)
					{
						FString BucketName;
						if (ItemValue.IsValid() && ItemValue->TryGetString(BucketName) && !BucketName.IsEmpty())
						{
							Namespace.Buckets.Add(BucketName);
						}
					}
				}

				OutNamespaces.Add(Namespace);
				UE_LOGF(LogTemp, Log, "Namespace %ls has %d buckets", *NamespaceName, Namespace.Buckets.Num());
			}
		}
	}

	IFileManager::Get().Delete(*TempResultPath);
	return OutNamespaces.Num() > 0;
}

bool QueryBuilds(const FString& ZenExePath, const FString& OidcExePath, const FString& ProxyUrl,
	const FString& Namespace, const TArray<FString>& Buckets,
	int32 MaxBuildsPerBucket,
	TArray<FCloudBuild>& OutBuilds, FString& OutError)
{
	if (Namespace.IsEmpty())
	{
		OutError = TEXT("Namespace is empty");
		return false;
	}

	if (Buckets.Num() == 0)
	{
		OutError = TEXT("No buckets specified");
		return false;
	}

	OutBuilds.Empty();
	TMap<FString, TSharedPtr<FCloudBuild>> BuildGroups;

	// Ensure intermediate directory exists
	FString IntermediateDir = FPaths::ProjectIntermediateDir();
	if (!IFileManager::Get().DirectoryExists(*IntermediateDir))
	{
		if (!IFileManager::Get().MakeDirectory(*IntermediateDir, true))
		{
			OutError = TEXT("Failed to create intermediate directory");
			return false;
		}
	}

	// Track consecutive failures to detect persistent auth errors.
	// If every bucket fails in a row, auth is likely broken and there's no
	// point trying the remaining hundreds of buckets.
	const int32 MaxConsecutiveFailures = 10;
	int32 ConsecutiveFailures = 0;

	// If caller wants more than zen's default (~500) per bucket, write a query JSON
	// once and pass it via --query-path on every bucket call. Format matches the
	// schema in Engine/Source/Developer/Zen/Private/BuildServerInterface.cpp.
	FString QueryFilePath;
	if (MaxBuildsPerBucket > 0)
	{
		QueryFilePath = FPaths::CreateTempFilename(*IntermediateDir, TEXT("builds_query_"), TEXT(".json"));
		const FString QueryJson = FString::Printf(
			TEXT("{\"query\":{},\"options\":{\"max\":%d,\"limit\":50000}}"),
			MaxBuildsPerBucket);
		if (!FFileHelper::SaveStringToFile(QueryJson, *QueryFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("Failed to write query JSON to %s"), *QueryFilePath);
			return false;
		}
	}

	// Query each bucket
	for (int32 BucketIdx = 0; BucketIdx < Buckets.Num(); ++BucketIdx)
	{
		const FString& Bucket = Buckets[BucketIdx];
		UE_LOGF(LogTemp, Log, "Querying bucket %d/%d: %ls",
			BucketIdx + 1, Buckets.Num(), *Bucket);

		FString TempResultPath = FPaths::CreateTempFilename(*IntermediateDir, TEXT("builds_"), TEXT(".json"));
		FString Command = FString::Printf(
			TEXT("builds list --namespace=\"%s\" --bucket \"%s\" --host \"%s\" --oidctoken-exe-path \"%s\" --result-path \"%s\""),
			*IoStoreConfig::EscapeCommandLineArgument(Namespace),
			*IoStoreConfig::EscapeCommandLineArgument(Bucket),
			*IoStoreConfig::EscapeCommandLineArgument(ProxyUrl),
			*IoStoreConfig::EscapeCommandLineArgument(OidcExePath),
			*IoStoreConfig::EscapeCommandLineArgument(TempResultPath)
		);
		if (!QueryFilePath.IsEmpty())
		{
			Command += FString::Printf(TEXT(" --query-path \"%s\""),
				*IoStoreConfig::EscapeCommandLineArgument(QueryFilePath));
		}

		FString Result;
		int32 ExitCode = RunZenCommand(ZenExePath, Command, Result);

		if (ExitCode != 0 || !FPaths::FileExists(TempResultPath))
		{
			UE_LOGF(LogTemp, Warning, "Failed to query bucket %ls. Exit code: %d", *Bucket, ExitCode);
			IFileManager::Get().Delete(*TempResultPath);

			++ConsecutiveFailures;
			if (ConsecutiveFailures >= MaxConsecutiveFailures)
			{
				OutError = FString::Printf(
					TEXT("%d consecutive bucket queries failed (possible authentication error). ")
					TEXT("Aborting remaining %d buckets. Last zen.exe output: %s"),
					MaxConsecutiveFailures,
					Buckets.Num() - BucketIdx - 1,
					*Result.Right(500));
				UE_LOGF(LogTemp, Error, "%ls", *OutError);
				break;
			}

			continue;
		}

		// Reset consecutive failure counter on success
		ConsecutiveFailures = 0;

		// Parse JSON result for this bucket
		FString JsonString;
		if (!FFileHelper::LoadFileToString(JsonString, *TempResultPath))
		{
			UE_LOGF(LogTemp, Warning, "Failed to read result file for bucket %ls", *Bucket);
			IFileManager::Get().Delete(*TempResultPath);
			continue;
		}

		TSharedPtr<FJsonObject> JsonObject;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

		if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
		{
			const TArray<TSharedPtr<FJsonValue>>* Results;
			if (JsonObject->TryGetArrayField(TEXT("results"), Results))
			{
				UE_LOGF(LogTemp, Log, "  Bucket %ls returned %d builds", *Bucket, Results->Num());

				for (const TSharedPtr<FJsonValue>& ResultValue : *Results)
				{
					const TSharedPtr<FJsonObject>* ResultObj;
					if (ResultValue->TryGetObject(ResultObj))
					{
						FString BuildId;
						(*ResultObj)->TryGetStringField(TEXT("buildId"), BuildId);

						const TSharedPtr<FJsonObject>* MetadataObj;
						if ((*ResultObj)->TryGetObjectField(TEXT("metadata"), MetadataObj))
						{
							FString BuildGroup, PlatformName;
							(*MetadataObj)->TryGetStringField(TEXT("buildgroup"), BuildGroup);
							(*MetadataObj)->TryGetStringField(TEXT("name"), PlatformName);

							if (!BuildGroup.IsEmpty())
							{
								// Use composite key to distinguish builds
								FString CompositeKey = FString::Printf(TEXT("%s|%s|%s"), *BuildGroup, *BuildId, *Bucket);
								TSharedPtr<FCloudBuild>* ExistingBuild = BuildGroups.Find(CompositeKey);
								if (ExistingBuild)
								{
									// Add platform to existing build
									if (!PlatformName.IsEmpty() && !(*ExistingBuild)->Platforms.Contains(PlatformName))
									{
										(*ExistingBuild)->Platforms.Add(PlatformName);
									}
								}
								else
								{
									// Create new build entry
									FString CreatedAtStr;
									(*MetadataObj)->TryGetStringField(TEXT("createdAt"), CreatedAtStr);
									FDateTime CreatedAt;
									FDateTime::ParseIso8601(*CreatedAtStr, CreatedAt);

									FString Commit;
									(*MetadataObj)->TryGetStringField(TEXT("commit"), Commit);

									TSharedPtr<FCloudBuild> NewBuild = MakeShared<FCloudBuild>(
										BuildGroup, BuildId, Commit, Bucket, Namespace, CreatedAt
									);

									if (!PlatformName.IsEmpty())
									{
										NewBuild->Platforms.Add(PlatformName);
									}

									BuildGroups.Add(CompositeKey, NewBuild);
								}
							}
						}
					}
				}
			}
		}

		IFileManager::Get().Delete(*TempResultPath);
	}

	if (!QueryFilePath.IsEmpty())
	{
		IFileManager::Get().Delete(*QueryFilePath);
	}

	// Convert map to array and sort by CL number (descending - newest first)
	for (auto& Pair : BuildGroups)
	{
		OutBuilds.Add(*Pair.Value);
		UE_LOGF(LogTemp, Log, "  Build: %ls, Platforms: %d", *Pair.Value->BuildName, Pair.Value->Platforms.Num());
	}

	OutBuilds.Sort([](const FCloudBuild& A, const FCloudBuild& B)
	{
		// Sort by CL number descending (newest first)
		int32 CL_A = FCString::Atoi(*A.Changelist);
		int32 CL_B = FCString::Atoi(*B.Changelist);
		return CL_A > CL_B;
	});

	// Warn if we got partial results due to circuit breaker
	if (OutBuilds.Num() > 0 && !OutError.IsEmpty())
	{
		UE_LOGF(LogTemp, Warning, "QueryBuilds returned %d builds but encountered errors: %ls", OutBuilds.Num(), *OutError);
	}

	return OutBuilds.Num() > 0;
}

bool DownloadBuild(const FString& ZenExePath, const FString& OidcExePath, const FString& ProxyUrl,
	const FCloudBuild& Build, const FString& LocalPath, bool bPartialDownload, FString& OutError,
	FOutputCallback OnOutput, FCancellationCheck IsCancelled)
{
	// Create download directory if it doesn't exist
	if (!IFileManager::Get().DirectoryExists(*LocalPath))
	{
		if (!IFileManager::Get().MakeDirectory(*LocalPath, true))
		{
			OutError = FString::Printf(TEXT("Failed to create download directory: %s"), *LocalPath);
			UE_LOGF(LogTemp, Error, "%ls", *OutError);
			return false;
		}
	}

	// Determine wildcard based on partial download setting
	FString Wildcard;
	if (bPartialDownload)
	{
		// For partial downloads: download only metadata files
		Wildcard = TEXT("*.utoc;*.uondemandtoc;*.umeta");
		UE_LOGF(LogTemp, Log, "Using partial downloads - downloading metadata only");
	}
	else
	{
		// For full downloads: download all IoStore files
		Wildcard = TEXT("*.utoc;*.ucas;*.uondemandtoc;*.umeta");
	}

	// Build download command
	FString Command = FString::Printf(
		TEXT("builds download --namespace=\"%s\" --bucket=\"%s\" --build-id=\"%s\" --local-path=\"%s\" --host=\"%s\" --oidctoken-exe-path=\"%s\" --wildcard=\"%s\" --clean --enable-scavenge --verbose"),
		*IoStoreConfig::EscapeCommandLineArgument(Build.Namespace),
		*IoStoreConfig::EscapeCommandLineArgument(Build.BucketId),
		*IoStoreConfig::EscapeCommandLineArgument(Build.BuildId),
		*IoStoreConfig::EscapeCommandLineArgument(LocalPath),
		*IoStoreConfig::EscapeCommandLineArgument(ProxyUrl),
		*IoStoreConfig::EscapeCommandLineArgument(OidcExePath),
		*Wildcard
	);

	UE_LOGF(LogTemp, Display, "Executing zen.exe download:");
	UE_LOGF(LogTemp, Display, "  Wildcard: %ls", *Wildcard);
	UE_LOGF(LogTemp, Display, "  Partial downloads enabled: %ls", bPartialDownload ? TEXT("YES") : TEXT("NO"));
	UE_LOGF(LogTemp, Display, "  Download directory: %ls", *LocalPath);

	FString Result;
	int32 ExitCode = RunZenCommand(ZenExePath, Command, Result, 2.0 * 60.0 * 60.0, OnOutput, IsCancelled);

	UE_LOGF(LogTemp, Display, "zen.exe download completed with exit code: %d", ExitCode);

	// Extract the most-informative line(s) from zen.exe output to surface in user-facing errors.
	// Useful signals tend to be "Downloaded X" (final summary) and any "error:" / "FAIL" lines.
	auto ExtractZenSignal = [&Result]() -> FString
	{
		TArray<FString> Lines;
		Result.ParseIntoArrayLines(Lines, /*bCullEmpty*/ true);
		FString DownloadedLine;
		TArray<FString> ErrorLines;
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("Downloaded ")) && Line.Contains(TEXT("bits/s")))
			{
				DownloadedLine = Line.TrimStartAndEnd();
			}
			else if (Line.Contains(TEXT("error:"), ESearchCase::IgnoreCase)
				  || Line.Contains(TEXT("FAIL"), ESearchCase::CaseSensitive)
				  || Line.StartsWith(TEXT("Error")))
			{
				ErrorLines.Add(Line.TrimStartAndEnd());
			}
		}
		FString Out;
		if (!DownloadedLine.IsEmpty()) Out = DownloadedLine;
		if (ErrorLines.Num() > 0)
		{
			// Keep the message bounded — first 3 error lines is usually enough context.
			const int32 KeepCount = FMath::Min(3, ErrorLines.Num());
			for (int32 i = 0; i < KeepCount; ++i)
			{
				if (!Out.IsEmpty()) Out += TEXT("\n");
				Out += ErrorLines[i];
			}
		}
		return Out;
	};

	if (ExitCode != 0)
	{
		const FString ZenSignal = ExtractZenSignal();
		OutError = FString::Printf(TEXT("zen.exe exited with code %d.%s%s"),
			ExitCode,
			ZenSignal.IsEmpty() ? TEXT("") : TEXT("\n"),
			*ZenSignal);
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		UE_LOGF(LogTemp, Error, "zen.exe output (last 1000 chars): %ls", *Result.Right(1000));
		return false;
	}

	// Verify files were actually downloaded (check both .utoc and .uondemandtoc for partial downloads)
	TArray<FString> DownloadedUtocFiles;
	TArray<FString> DownloadedOnDemandFiles;
	IFileManager::Get().FindFilesRecursive(DownloadedUtocFiles, *LocalPath, TEXT("*.utoc"), true, false);
	IFileManager::Get().FindFilesRecursive(DownloadedOnDemandFiles, *LocalPath, TEXT("*.uondemandtoc"), true, false);
	UE_LOGF(LogTemp, Display, "Found %d .utoc and %d .uondemandtoc files after download",
		DownloadedUtocFiles.Num(), DownloadedOnDemandFiles.Num());
	if (DownloadedUtocFiles.Num() == 0 && DownloadedOnDemandFiles.Num() == 0)
	{
		// Common cause: zen succeeded but matched zero files for the wildcard, usually
		// because the build has no TOCs at all (e.g. a non-IoStore build) or the platform
		// folder we're looking in is empty. Include the zen summary so the user can see
		// "Downloaded 0B" rather than guessing.
		const FString ZenSignal = ExtractZenSignal();
		OutError = FString::Printf(
			TEXT("No .utoc or .uondemandtoc files found after download.\n")
			TEXT("Directory: %s\n")
			TEXT("Wildcard:  %s%s%s"),
			*LocalPath, *Wildcard,
			ZenSignal.IsEmpty() ? TEXT("") : TEXT("\nzen.exe: "),
			*ZenSignal);
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		return false;
	}

	return true;
}

bool QueryBuildsToJson(
	const FString& ZenExePath,
	const FString& OidcExePath,
	const FString& ProxyUrl,
	const FString& Namespace,
	const FString& BucketFilter,
	int32 MaxBuildsPerBucket,
	TArray<FCloudBuild>& OutBuilds,
	FString& OutJsonString,
	FString& OutError)
{
	TArray<FString> BucketsToQuery;

	if (!BucketFilter.IsEmpty())
	{
		BucketsToQuery.Add(BucketFilter);
	}
	else
	{
		// Discover buckets from namespace
		TArray<FCloudNamespace> Namespaces;
		if (!QueryNamespaces(ZenExePath, OidcExePath, ProxyUrl, Namespaces, OutError))
		{
			return false;
		}
		for (const FCloudNamespace& NS : Namespaces)
		{
			if (NS.Name == Namespace)
			{
				BucketsToQuery = NS.Buckets;
				break;
			}
		}
		if (BucketsToQuery.Num() == 0)
		{
			OutError = FString::Printf(TEXT("Namespace '%s' not found or has no buckets"), *Namespace);
			return false;
		}
	}

	if (!QueryBuilds(ZenExePath, OidcExePath, ProxyUrl, Namespace, BucketsToQuery, MaxBuildsPerBucket, OutBuilds, OutError))
	{
		return false;
	}

	// Serialize to JSON
	TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> BuildArray;
	for (const FCloudBuild& Build : OutBuilds)
	{
		BuildArray.Add(MakeShared<FJsonValueObject>(BuildToJsonObject(Build)));
	}
	RootObj->SetArrayField(TEXT("builds"), BuildArray);

	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJsonString);
	FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer);
	Writer->Close();

	return true;
}

} // namespace IoStoreZenQuery
