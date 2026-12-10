// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaMp4MuxerFactory.h"

#include "Internationalization/Internationalization.h"
#include "TmvMediaMp4Muxer.h"

FName FTmvMediaMp4MuxerFactory::GetName() const
{
	static const FName Name(TEXT("Tmv"));
	return Name;
}

FText FTmvMediaMp4MuxerFactory::GetDisplayName() const
{
	return NSLOCTEXT("TmvMediaMp4Utils", "MuxerDisplayName", "Tiled-Mipmap Video");
}

TArray<FString> FTmvMediaMp4MuxerFactory::GetSupportedContainerFormats() const
{
	return { TEXT("tmv") };
}

FString FTmvMediaMp4MuxerFactory::GetFileExtension() const
{
	return TEXT("tmv");
}

TSharedPtr<ITmvMediaMuxer, ESPMode::ThreadSafe> FTmvMediaMp4MuxerFactory::CreateMuxer()
{
	return MakeShared<UE::TmvMedia::FTmvMediaMp4Muxer, ESPMode::ThreadSafe>();
}

FName FTmvMediaApvMp4MuxerFactory::GetName() const
{
	static const FName Name(TEXT("ApvMp4"));
	return Name;
}

FText FTmvMediaApvMp4MuxerFactory::GetDisplayName() const
{
	return NSLOCTEXT("TmvMediaMp4Utils", "ApvMp4MuxerDisplayName", "APV MP4");
}

TArray<FString> FTmvMediaApvMp4MuxerFactory::GetSupportedContainerFormats() const
{
	return { TEXT("mp4") };
}

FString FTmvMediaApvMp4MuxerFactory::GetFileExtension() const
{
	return TEXT("mp4");
}
