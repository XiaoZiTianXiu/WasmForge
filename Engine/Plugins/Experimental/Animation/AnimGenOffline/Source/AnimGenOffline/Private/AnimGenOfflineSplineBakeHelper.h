// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "MovieSceneToolsModule.h"

class UObject;

namespace UE::AnimGenOffline
{
	/**
	 * Keeps characters on their spline while Sequencer bakes, for example Bake Animation Sequence or an FBX export.
	 * A spline actor moves its mount only when it ticks, and a bake evaluates its frames without ticking actors.
	 * After each evaluated frame this places the mount of every spline actor at its evaluated rail position.
	 */
	class FAnimGenOfflineSplineBakeHelper final : public IMovieSceneToolsAnimationBakeHelper
	{
	public:
		virtual void PostEvaluation(UMovieScene* MovieScene, FFrameNumber Frame) override;

	private:
		// Reused for every evaluated frame so a bake does not allocate per frame. Empty between calls.
		TArray<UObject*> SplineActorObjects;

		// True while the mounts are placed, so a nested call cannot reset the array that is being walked.
		bool bIsPlacingMounts = false;
	};
}
