// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolset.h"
#include "MediaToolsetInternal.h"
#include "Video/VideoInternal.h"
#include "ToolsetRegistry/ToolCallAsyncResultImage.h"
#include "ToolsetRegistry/ToolCallAsyncResultImageArray.h"
#include "FileSystemToolsetPaths.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MediaToolset::Private
{
	static bool PrepareRead(const FString& Path, FString& OutPath, UAsyncFunctionResult& Result)
	{
		if (!GetMediaRequests().IsAcceptingRequests())
		{
			Result.SetError(TEXT("Media work is shutting down."));
			return false;
		}
		FString Error;
		if (!UE::FileSystemToolset::TryResolvePath(Path, false, OutPath, Error))
		{
			Result.SetError(Error);
			return false;
		}
		return true;
	}
}

bool UMediaToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	// Native paths bypass asset permissions, including for read-only tools.
	return Provider->IsRestricted();
}

UToolCallAsyncResultImage* UMediaToolset::ReadImageFile(const FString& Path)
{
	UToolCallAsyncResultImage* Result = NewObject<UToolCallAsyncResultImage>();
	FString FullPath;
	if (UE::MediaToolset::Private::PrepareRead(Path, FullPath, *Result))
	{
		UE::MediaToolset::Private::StartImageRead(FullPath, Result);
	}
	return Result;
}

UToolCallAsyncResultMediaVideoInfo* UMediaToolset::GetVideoInfo(const FString& Path)
{
	UToolCallAsyncResultMediaVideoInfo* Result = NewObject<UToolCallAsyncResultMediaVideoInfo>();
	FString FullPath;
	if (UE::MediaToolset::Private::PrepareRead(Path, FullPath, *Result))
	{
		UE::MediaToolset::Private::StartVideoRequest(FullPath, UE::MediaToolset::Private::EVideoOperation::Info, 0.0, 0.0, 1, 512, Result);
	}
	return Result;
}

UToolCallAsyncResultImageArray* UMediaToolset::SkimVideo(const FString& Path, int32 MaxFrames, int32 MaxEdge)
{
	UToolCallAsyncResultImageArray* Result = NewObject<UToolCallAsyncResultImageArray>();
	FString FullPath;
	if (UE::MediaToolset::Private::PrepareRead(Path, FullPath, *Result))
	{
		UE::MediaToolset::Private::StartVideoRequest(FullPath, UE::MediaToolset::Private::EVideoOperation::Skim, 0.0, 0.0, MaxFrames, MaxEdge, Result);
	}
	return Result;
}

UToolCallAsyncResultImageArray* UMediaToolset::SampleFrames(
	const FString& Path,
	double StartSeconds,
	double EndSeconds,
	int32 MaxFrames,
	int32 MaxEdge)
{
	UToolCallAsyncResultImageArray* Result = NewObject<UToolCallAsyncResultImageArray>();
	FString FullPath;
	if (UE::MediaToolset::Private::PrepareRead(Path, FullPath, *Result))
	{
		UE::MediaToolset::Private::StartVideoRequest(FullPath, UE::MediaToolset::Private::EVideoOperation::Sample, StartSeconds, EndSeconds, MaxFrames, MaxEdge, Result);
	}
	return Result;
}
