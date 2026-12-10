// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaPlayerOptions.h"

class UMediaPlayer;
class UMediaStream;

namespace UE::MediaStream::Utils
{
	/** Build player options from the stream's config; injects a ViewMediaTexture entry pointing at the stream's media texture when available. */
	FMediaPlayerOptions MakePlayerOptions(const UMediaStream* InMediaStream);

	/**
	 * Assign the media player to the current media stream's media texture.
	 * @param InMediaStream Media stream to get the media texture from.
	 * @param InMediaPlayer Media player to bind to the media texture.
	 */
	void BindMediaTextureToPlayer(const UMediaStream* InMediaStream, UMediaPlayer* InMediaPlayer);
}