// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FootageIngest/Utils/MetaHumanMediaSourceReader.h"
#include "MetaHumanCaptureSourceLog.h"

#if UE_SERVER || (!PLATFORM_WINDOWS && !PLATFORM_MAC)

TSharedPtr<IMetaHumanMediaAudioSourceReader> IMetaHumanMediaAudioSourceReader::Create()
{
	UE_LOGF(LogMetaHumanCaptureSource, Error,
		"MetaHumanMediaAudioSourceReader is not supported on this platform. Use Live Link Hub, or the Capture Manager Python / Blueprint ingest interface.");
	return nullptr;
}

TSharedPtr<IMetaHumanMediaVideoSourceReader> IMetaHumanMediaVideoSourceReader::Create()
{
	UE_LOGF(LogMetaHumanCaptureSource, Error,
		"MetaHumanMediaVideoSourceReader is not supported on this platform. Use Live Link Hub, or the Capture Manager Python / Blueprint ingest interface.");
	return nullptr;
}

#endif	// UE_SERVER || (!PLATFORM_WINDOWS && !PLATFORM_MAC)