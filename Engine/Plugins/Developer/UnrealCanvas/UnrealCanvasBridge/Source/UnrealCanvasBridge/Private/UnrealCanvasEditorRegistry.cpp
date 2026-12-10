// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasEditorRegistry.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace UE::UnrealCanvasBridge::EditorRegistry
{
	namespace Private
	{
		/** Bump only for a change readers cannot ignore: they skip entries of another version. */
		constexpr int32 FormatVersion = 1;

		static FString EntryPath()
		{
			return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("UnrealEngine"), UE::UnrealCanvas::ExternalNames::SharedFolderName, TEXT("Editors"),
				FString::Printf(TEXT("%u.json"), FPlatformProcess::GetCurrentProcessId()));
		}

		/** A reader takes an entry whose process started after this time for a file left behind by an
		 *  earlier process with the same ID. */
		static int64 PublishedSince()
		{
			static const int64 Since = FDateTime::UtcNow().ToUnixTimestamp();
			return Since;
		}

		/** Moves Source over Destination in one step, so a reader sees the old entry or the new one,
		 *  never none. IFileManager::Move deletes the destination first. */
		static bool ReplaceFile(const FString& Destination, const FString& Source)
		{
#if PLATFORM_WINDOWS
			return ::MoveFileExW(*Source, *Destination, MOVEFILE_REPLACE_EXISTING) != 0;
#else
			// rename() on the POSIX platforms, which replaces in one step.
			return FPlatformFileManager::Get().GetPlatformFile().MoveFile(*Destination, *Source);
#endif
		}
	}

	void Publish(const FEntry& Entry)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("version"), Private::FormatVersion);
		Json->SetNumberField(TEXT("pid"), FPlatformProcess::GetCurrentProcessId());
		Json->SetNumberField(TEXT("since"), static_cast<double>(Private::PublishedSince()));
		Json->SetStringField(TEXT("project"), FApp::GetProjectName());
		Json->SetStringField(TEXT("projectFile"), FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()));
		Json->SetBoolField(TEXT("levelEditor"), Entry.bHasLevelEditor);
		Json->SetStringField(TEXT("level"), Entry.Level);
		Json->SetNumberField(TEXT("mcpPort"), Entry.MCPServerPort);
		Json->SetNumberField(TEXT("viewportPort"), Entry.ViewportStreamPort);
		Json->SetNumberField(TEXT("windowSharePort"), Entry.WindowSharePort);
		Json->SetStringField(TEXT("engineVersion"), FEngineVersion::Current().ToString());

		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		if (!FJsonSerializer::Serialize(Json, Writer))
		{
			return;
		}

		const FString Path = Private::EntryPath();
		const FString TempPath = Path + TEXT(".tmp");
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree*/ true);
		if (!FFileHelper::SaveStringToFile(Text, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
			|| !Private::ReplaceFile(Path, TempPath))
		{
			IFileManager::Get().Delete(*TempPath, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Could not list this editor for Unreal Canvas apps at '%ls'.", *Path);
		}
	}

	void Withdraw()
	{
		IFileManager::Get().Delete(*Private::EntryPath(), /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);
	}
}
