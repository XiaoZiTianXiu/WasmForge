// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class UMediaTexture;
class UMovieSceneMediaSection;

#define UE_API MEDIACOMPOSITINGEDITOR_API

namespace UE::MediaCompositingEditor::Private
{

struct FMovieSceneMediaSectionHelpers
{
	static UE_API void ShowMediaTexturePrompt(UMovieSceneMediaSection* InMediaSection);

private:
	/** Disables the prompt for the future. */
	static void DisablePrompt();

	/** Callback to set the media texture on to the section. */
	static void SetMediaTexture(UMovieSceneMediaSection* InSection, UMediaTexture* InTexture);
};

}

#undef UE_API
