// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasProjectScanner.h"

#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasProjectSettings.h"

#include "Dom/JsonObject.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Widgets/Notifications/SNotificationList.h"

TArray<FUnrealCanvasProjectTargetInfo> UnrealCanvasProjectScanner::ScanTargets()
{
	TArray<FUnrealCanvasProjectTargetInfo> Result;
	const FString UnrealCanvasConfigDir = FPaths::Combine(FPaths::ProjectConfigDir(), UE::UnrealCanvas::ExternalNames::SharedFolderName);

	TArray<FString> SubDirs;
	IFileManager::Get().FindFiles(SubDirs, *(UnrealCanvasConfigDir / TEXT("*")), /*Files=*/false, /*Directories=*/true);

	for (const FString& Dir : SubDirs)
	{
		const FString ConfigPath = FPaths::ConvertRelativePathToFull(UnrealCanvasConfigDir / Dir / TEXT("project.json"));
		if (!FPaths::FileExists(ConfigPath))
		{
			continue;
		}

		FString JsonText;
		TSharedPtr<FJsonObject> Json;
		const bool bLoaded = FFileHelper::LoadFileToString(JsonText, *ConfigPath);
		if (!bLoaded || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Json) || !Json.IsValid())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Skipping malformed Unreal Canvas project config: %ls", *ConfigPath);
			continue;
		}

		FUnrealCanvasProjectTargetInfo Info;
		Info.FolderName = Dir;
		Info.ConfigPath = ConfigPath;
		Json->TryGetStringField(TEXT("projectId"), Info.ProjectId);
		Json->TryGetStringField(TEXT("projectName"), Info.ProjectName);
		Result.Add(MoveTemp(Info));
	}

	// FindFiles returns platform-dependent order; sort for deterministic dropdowns.
	Result.Sort([](const FUnrealCanvasProjectTargetInfo& A, const FUnrealCanvasProjectTargetInfo& B)
	{
		return A.FolderName < B.FolderName;
	});
	return Result;
}

const FUnrealCanvasProjectTargetInfo* UnrealCanvasProjectScanner::FindTarget(const TArray<FUnrealCanvasProjectTargetInfo>& Targets, const FString& FolderName)
{
	return Targets.FindByPredicate([&FolderName](const FUnrealCanvasProjectTargetInfo& T)
	{
		return T.FolderName == FolderName;
	});
}

FString UnrealCanvasProjectScanner::ResolveProjectConfigPath(const TArray<FUnrealCanvasProjectTargetInfo>& Targets)
{
	auto TryResolve = [&Targets](const FString& FolderName, const TCHAR* Origin) -> FString
	{
		if (FolderName.IsEmpty())
		{
			return FString();
		}
		if (const FUnrealCanvasProjectTargetInfo* Found = FindTarget(Targets, FolderName))
		{
			return Found->ConfigPath;
		}

		UE_LOGF(LogUnrealCanvasBridge, Warning,
			"[UnrealCanvasBridge] %ls Unreal Canvas project target '%ls' has no Config/%ls/%ls/project.json — falling back.",
			Origin, *FolderName, UE::UnrealCanvas::ExternalNames::SharedFolderName, *FolderName);
		FNotificationInfo Info(FText::Format(
			NSLOCTEXT("UnrealCanvasBridge", "ProjectTargetMissing",
				"Unreal Canvas project target '{0}' was not found under Config/{1}/.\nFalling back; check Project Settings (or your Editor Preferences override) under Plugins > Unreal Canvas Bridge."),
			FText::FromString(FolderName), FText::AsCultureInvariant(UE::UnrealCanvas::ExternalNames::SharedFolderName)));
		Info.ExpireDuration = 8.0f;
		FSlateNotificationManager::Get().AddNotification(Info);
		return FString();
	};

	const FString FromOverride = TryResolve(
		GetDefault<UUnrealCanvasBridgeSettings>()->ProjectTargetOverride, TEXT("Per-user override"));
	if (!FromOverride.IsEmpty())
	{
		return FromOverride;
	}
	return TryResolve(GetDefault<UUnrealCanvasProjectSettings>()->ProjectTarget, TEXT("Project-wide"));
}
