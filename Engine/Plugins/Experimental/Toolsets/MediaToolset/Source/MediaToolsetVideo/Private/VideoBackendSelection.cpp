// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VideoBackendSelection.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProperties.h"
#include "MediaToolsetVideo/FfmpegVideoBackends.h"
#include "StringCVarSnapshot.h"

#if PLATFORM_DESKTOP
#include "Ffmpeg/FfmpegProcess.h"
#endif

/** Read through this, since writers and readers are created on worker threads. */
static UE::MediaToolsetVideo::FStringCVarSnapshot VideoBackendSetting(TEXT("auto"));

static TAutoConsoleVariable<FString> CVarMediaToolsetVideoBackend(
	TEXT("r.MediaToolsetVideo.Backend"),
	TEXT("auto"),
	TEXT("Which backend writes and reads video files: auto, mediafoundation or ffmpeg. auto is Media Foundation where it is built in (Win64) and ffmpeg elsewhere. Read whenever a writer or reader is created; a backend that cannot run here fails with the reason rather than falling back to another."),
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* Variable)
	{
		VideoBackendSetting.Refresh(*Variable);
	}));

static const bool bVideoBackendSettingRead = (VideoBackendSetting.Refresh(*CVarMediaToolsetVideoBackend.AsVariable()), true);

namespace UE::MediaToolsetVideo
{
namespace
{
	/** Names the selected backend in an error, quoting the cvar's value so a user can see which setting chose it. */
	FString DescribeUnavailableVideoBackend(EVideoBackend Backend, const FString& Reason)
	{
		return FString::Printf(TEXT("The %s video backend (r.MediaToolsetVideo.Backend is '%s') is unavailable: %s"),
			LexToString(Backend), *VideoBackendSetting.Get(), *Reason);
	}

#if !MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	FString DescribeMissingMediaFoundation()
	{
		return FString::Printf(TEXT("Media Foundation is only built for Win64, and this is %s."), *FString(FPlatformProperties::IniPlatformName()));
	}
#endif
}

const TCHAR* LexToString(EVideoBackend Backend)
{
	switch (Backend)
	{
	case EVideoBackend::MediaFoundation:
		return TEXT("mediafoundation");
	case EVideoBackend::Ffmpeg:
		return TEXT("ffmpeg");
	default:
		return TEXT("unknown");
	}
}

bool GetSelectedVideoBackend(EVideoBackend& OutBackend, FString& OutError)
{
	const FString Value = VideoBackendSetting.Get().TrimStartAndEnd();
	if (Value.IsEmpty() || Value.Equals(TEXT("auto"), ESearchCase::IgnoreCase))
	{
		OutBackend = MEDIATOOLSET_WITH_MEDIA_FOUNDATION ? EVideoBackend::MediaFoundation : EVideoBackend::Ffmpeg;
		return true;
	}
	if (Value.Equals(TEXT("mediafoundation"), ESearchCase::IgnoreCase))
	{
		OutBackend = EVideoBackend::MediaFoundation;
		return true;
	}
	if (Value.Equals(TEXT("ffmpeg"), ESearchCase::IgnoreCase))
	{
		OutBackend = EVideoBackend::Ffmpeg;
		return true;
	}
	OutError = FString::Printf(TEXT("r.MediaToolsetVideo.Backend is '%s', which is not a video backend; it accepts auto, mediafoundation or ffmpeg."), *Value);
	return false;
}

bool SelectVideoWriter(FVideoWriterSelection& OutSelection, FString& OutError)
{
	OutSelection = FVideoWriterSelection();
	if (!GetSelectedVideoBackend(OutSelection.Backend, OutError))
	{
		return false;
	}
#if PLATFORM_DESKTOP
	if (OutSelection.Backend == EVideoBackend::Ffmpeg)
	{
		// A path that does not resolve is left for the writer's Open to report, as it does without a selection.
		FString Unused;
		if (!Ffmpeg::ResolveFfmpegExecutable(OutSelection.FfmpegExecutablePath, Unused))
		{
			OutSelection.FfmpegExecutablePath.Reset();
		}
	}
#endif
	return true;
}

TUniquePtr<IVideoFileWriter> CreateVideoFileWriter(const FVideoWriterSelection& Selection, FString& OutError)
{
	if (Selection.Backend == EVideoBackend::Ffmpeg)
	{
		TUniquePtr<IVideoFileWriter> Writer = Selection.FfmpegExecutablePath.IsEmpty()
			? CreateFfmpegVideoFileWriter()
			: CreateFfmpegVideoFileWriterAt(Selection.FfmpegExecutablePath);
		FString Reason;
		if (!Writer && !IsFfmpegWriterAvailable(Reason))
		{
			OutError = FString::Printf(TEXT("The %s video backend is unavailable: %s"), LexToString(Selection.Backend), *Reason);
		}
		return Writer;
	}
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	return CreateMediaFoundationVideoFileWriter();
#else
	OutError = FString::Printf(TEXT("The %s video backend is unavailable: %s"), LexToString(Selection.Backend), *DescribeMissingMediaFoundation());
	return nullptr;
#endif
}

TUniquePtr<IVideoFileWriter> IVideoFileWriter::Create()
{
	EVideoBackend Backend = EVideoBackend::MediaFoundation;
	FString Error;
	if (!GetSelectedVideoBackend(Backend, Error))
	{
		return nullptr;
	}
	FVideoWriterSelection Selection;
	Selection.Backend = Backend;
	return CreateVideoFileWriter(Selection, Error);
}

bool IVideoFileWriter::IsSupported(FString& OutError)
{
	EVideoBackend Backend = EVideoBackend::MediaFoundation;
	if (!GetSelectedVideoBackend(Backend, OutError))
	{
		return false;
	}
	FString Reason;
	bool bAvailable = false;
	if (Backend == EVideoBackend::Ffmpeg)
	{
		bAvailable = IsFfmpegWriterAvailable(Reason);
	}
	else
	{
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
		bAvailable = IsMediaFoundationInstalled(Reason);
#else
		Reason = DescribeMissingMediaFoundation();
#endif
	}
	if (!bAvailable)
	{
		OutError = DescribeUnavailableVideoBackend(Backend, Reason);
	}
	return bAvailable;
}

TUniquePtr<IVideoFrameReader> IVideoFrameReader::Create()
{
	EVideoBackend Backend = EVideoBackend::MediaFoundation;
	FString Unused;
	if (!GetSelectedVideoBackend(Backend, Unused))
	{
		return nullptr;
	}
	if (Backend == EVideoBackend::Ffmpeg)
	{
		return CreateFfmpegVideoFrameReader();
	}
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	return CreateMediaFoundationVideoFrameReader();
#else
	return nullptr;
#endif
}
}
