// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "MovieSceneObjectBindingID.h"

#include "AudioSequencerEditorSubsystem.generated.h"

class UMovieSceneAudioSection;

/** Scriptable editing of audio in Level Sequences. Edits apply the same rules as Sequencer. */
UCLASS()
class UAudioSequencerEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Attaches Section's sound to an actor, as the audio track's Attach menu does. Binding is the actor's binding (for
	 * example from LevelSequence.get_binding_id); like the menu, it isn't checked, since it may point into a parent or
	 * sub-sequence. ComponentName and SocketName optionally pick a component and socket on it. Pass an empty Binding to detach.
	 * Only root audio tracks attach. Keys on the Attach channel override this, and its set_default clears the component and socket.
	 * Raises if Section is None, locked or read-only, or a component or socket is given without a binding.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sequencer")
	void SetAudioSectionAttach(UMovieSceneAudioSection* Section, const FMovieSceneObjectBindingID& Binding, FName ComponentName = NAME_None, FName SocketName = NAME_None);

	/** Returns Section's attach binding, component and socket. Raises if Section is None. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sequencer")
	void GetAudioSectionAttach(UMovieSceneAudioSection* Section, FMovieSceneObjectBindingID& Binding, FName& ComponentName, FName& SocketName);
};
