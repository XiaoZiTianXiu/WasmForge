// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UnrealCanvas::MediaSupport
{
	/**
	 * The name of the media player that will read this file, or empty if nothing will.
	 *
	 * The honest answer to "what am I actually reading", and one no extension can give: a player is chosen
	 * BY FORMAT, so its name identifies the format in a way a filename does not. A `.mp4` holding only
	 * audio is claimed by the same factory as one holding video, and a `.tmv` scrubbing proxy standing in
	 * for that same mp4 is claimed by a different factory entirely -- which is exactly the question a user
	 * has when a proxy may or may not be in play.
	 *
	 * Asked WITHOUT opening the file, through the same `CanPlayUrl` the real open consults, so this reports
	 * the decision that will be made rather than predicting it.
	 */
	UNREALCANVASVIEWERS_API FString PlayerForFile(const FString& AbsolutePath);
}
