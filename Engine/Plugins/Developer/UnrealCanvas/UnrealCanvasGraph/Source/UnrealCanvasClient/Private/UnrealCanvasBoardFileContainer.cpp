// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardFileContainer.h"

#include "HAL/FileManager.h"
#include "UnrealCanvasClientModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBoardFileContainer"

FUnrealCanvasBoardFileContainer::FUnrealCanvasBoardFileContainer(FString InCanvasId, FString InAbsolutePath)
	: CanvasId(MoveTemp(InCanvasId))
	, AbsolutePath(MoveTemp(InAbsolutePath))
{
}

FString FUnrealCanvasBoardFileContainer::GetDisplayName() const
{
	return FPaths::GetBaseFilename(AbsolutePath);
}

bool FUnrealCanvasBoardFileContainer::Exists() const
{
	return IFileManager::Get().FileExists(*AbsolutePath);
}

bool FUnrealCanvasBoardFileContainer::ReadDocument(FString& OutJson, FText& OutError) const
{
	if (!FFileHelper::LoadFileToString(OutJson, *AbsolutePath))
	{
		OutError = FText::Format(
			LOCTEXT("ReadFailed", "Could not read canvas file '{0}'."),
			FText::FromString(AbsolutePath));
		return false;
	}

	return true;
}

void FUnrealCanvasBoardFileContainer::WriteDocument(const FString& InJson, FOnWriteComplete OnDone)
{
	// Same-directory temp so the move stays within one volume and is therefore atomic.
	const FString TempPath = FString::Printf(TEXT("%s.%s.tmp"), *AbsolutePath, *FGuid::NewGuid().ToString(EGuidFormats::Digits));

	// UTF-8 without BOM: the server and the web UI both expect plain UTF-8, and a BOM would make
	// the file byte-different for no reason.
	if (!FFileHelper::SaveStringToFile(InJson, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OnDone(false, FText::Format(
			LOCTEXT("WriteTempFailed", "Could not write temporary canvas file '{0}'."),
			FText::FromString(TempPath)));
		return;
	}

	if (!IFileManager::Get().Move(*AbsolutePath, *TempPath, /*bReplace*/ true, /*bEvenIfReadOnly*/ false))
	{
		IFileManager::Get().Delete(*TempPath, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);

		OnDone(false, FText::Format(
			LOCTEXT("MoveFailed", "Could not replace canvas file '{0}'."),
			FText::FromString(AbsolutePath)));
		return;
	}

	UE_LOGF(LogUnrealCanvasClient, Verbose, "[UnrealCanvasClient] Saved canvas '%ls' to '%ls'.", *CanvasId, *AbsolutePath);
	OnDone(true, FText::GetEmpty());
}

#undef LOCTEXT_NAMESPACE
