// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineResolvedCharacter.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"

class ISequencer;
class UMovieSceneTrack;
class UAnimGenOfflineGeneratorSection;
struct FAnimGenOfflineFrameData;

namespace UE::AnimGenOffline
{
	/** Resolved at use time so construction and respawn cannot leave cached component pointers. */
	struct ANIMGENOFFLINE_API FAnimGenOfflineCharacterContext : public FAnimGenOfflineResolvedCharacter
	{
		static bool Resolve(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FAnimGenOfflineCharacterContext& OutContext, FText& OutError);
		static bool GetIdentity(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FString& OutIdentity, FText& OutError);
		static bool MatchesIdentity(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FString& Identity);
		static bool ValidateAnimationDrivers(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FText& OutError, const UMovieSceneTrack* AllowedTrack = nullptr);
		static bool ValidateFrameData(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FAnimGenOfflineFrameData& FrameData, FText& OutError);
	};
}
