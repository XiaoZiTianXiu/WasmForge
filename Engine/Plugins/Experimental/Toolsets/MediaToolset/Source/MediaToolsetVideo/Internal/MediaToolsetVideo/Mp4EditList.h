// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"

namespace UE::MediaToolsetVideo
{
	/**
	 * Seconds of composition time the file's edit list places before its first presented frame.
	 *
	 * An MP4 muxer shifts composition times positive for reordered video and writes an edit list
	 * saying where presentation starts. Media Foundation reports the shifted times and ignores the
	 * edit, so its timestamps run late by this amount and its final frames land past the duration
	 * it reports for the same file. Subtracting this from reported times, and adding it to seek
	 * targets, restores the timeline the file describes. Returns zero whenever no usable edit is
	 * readable, which leaves a timeline needing no correction untouched. Only the first edit
	 * backed by real media is honoured.
	 */
	MEDIATOOLSETVIDEO_API double ReadMp4VideoPresentationOffsetSeconds(const FString& FilesystemPath);
}
