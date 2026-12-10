// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// The display rotation a video file asks for. Phone clips are stored landscape
// with a rotation in the video track header's matrix (ISO BMFF: MP4, MOV).
// ffmpeg applies it, so the web's thumbnails, probes and plans are upright,
// but Electra does not report it (its texture samples always say Original),
// so the punch reads it from the file to draw the clip upright.

#pragma once

#include "CoreMinimal.h"

namespace UnrealCanvasPunchVideoRotation
{
	/** Degrees counterclockwise the first video track turns for display, normalized to 0, 90, 180 or 270 (ffprobe's
	 *  "rotation" of -90 is 270). 0 for any other container, an unreadable file, a mirrored matrix, or no rotation.
	 *  Reads box headers and the tkhd and hdlr fields only, and remembers the answer per file version. Game thread. */
	int32 ReadDegreesCCW(const FString& File);
}
