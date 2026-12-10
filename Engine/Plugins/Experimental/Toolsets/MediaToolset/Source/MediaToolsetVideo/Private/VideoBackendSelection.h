// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "Templates/UniquePtr.h"

namespace UE::MediaToolsetVideo
{
	/** The backend's name as r.MediaToolsetVideo.Backend spells it. */
	const TCHAR* LexToString(EVideoBackend Backend);

	/**
	 * The backend r.MediaToolsetVideo.Backend selects, with auto resolved for this build. False with OutError naming
	 * the value when it is not one the cvar accepts.
	 */
	bool GetSelectedVideoBackend(EVideoBackend& OutBackend, FString& OutError);

	/**
	 * Game thread. Settles which writer a recording started now creates: the selected backend, and for ffmpeg its
	 * resolved executable. False with OutError when r.MediaToolsetVideo.Backend names no backend.
	 */
	bool SelectVideoWriter(FVideoWriterSelection& OutSelection, FString& OutError);

	/** Any thread. The writer Selection names, or nullptr with OutError saying why that backend has none here. */
	TUniquePtr<IVideoFileWriter> CreateVideoFileWriter(const FVideoWriterSelection& Selection, FString& OutError);

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	/** The Media Foundation writer, whatever r.MediaToolsetVideo.Backend says. */
	TUniquePtr<IVideoFileWriter> CreateMediaFoundationVideoFileWriter();

	/** The Media Foundation reader, whatever r.MediaToolsetVideo.Backend says. */
	TUniquePtr<IVideoFrameReader> CreateMediaFoundationVideoFrameReader();
#endif
}
