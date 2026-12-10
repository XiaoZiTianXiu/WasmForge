// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Evaluation/PreAnimatedState/MovieSceneRestoreStateParams.h"

#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneInstanceRegistry.h"
#include "EntitySystem/MovieSceneSequenceInstance.h"
#include "IMovieScenePlayer.h"

namespace UE
{
namespace MovieScene
{

IMovieScenePlayer* FRestoreStateParams::GetTerminalPlayer() const
{
	if (Linker && TerminalInstanceHandle.IsValid())
	{
		const FSequenceInstance& Instance = Linker->GetInstanceRegistry()->GetInstance(TerminalInstanceHandle);
		return UE::MovieScene::FPlayerIndexPlaybackCapability::GetPlayer(Instance.GetSharedPlaybackState());
	}

	ensureAlways(false);
	return nullptr;
}

TSharedPtr<FSharedPlaybackState> FRestoreStateParams::GetTerminalPlaybackState() const
{
	if (Linker && TerminalInstanceHandle.IsValid())
	{
		const FSequenceInstance& TerminalInstance = Linker->GetInstanceRegistry()->GetInstance(TerminalInstanceHandle);
		return TerminalInstance.GetSharedPlaybackState().ToSharedPtr();
	}

	ensureAlways(false);
	return nullptr;
}

} // namespace MovieScene
} // namespace UE
