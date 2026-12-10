// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioSequencerEditorSubsystem.h"

#include "AudioEditorScriptingUtils.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneAudioSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioSequencerEditorSubsystem)

#define LOCTEXT_NAMESPACE "AudioSequencerEditorSubsystem"

namespace AudioSequencerEditorSubsystemPrivate
{
	// Sequencer won't edit a locked section or a read-only movie scene.
	bool CheckCanEditSection(const TCHAR* FunctionName, const UMovieSceneSection& Section)
	{
		using namespace UE::Audio::EditorScripting;

		if (!CheckCanWriteAsset(FunctionName, &Section))
		{
			return false;
		}

		if (Section.IsLocked())
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is locked"), *ToDisplayPath(&Section)));
			return false;
		}

		const UMovieScene* MovieScene = Section.GetTypedOuter<UMovieScene>();
		if (MovieScene && MovieScene->IsReadOnly())
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is in a read-only movie scene"), *ToDisplayPath(&Section)));
			return false;
		}
		return true;
	}
}

void UAudioSequencerEditorSubsystem::SetAudioSectionAttach(UMovieSceneAudioSection* Section, const FMovieSceneObjectBindingID& Binding, FName ComponentName, FName SocketName)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("SetAudioSectionAttach");
	if (!Section)
	{
		RaiseError(FunctionName, TEXT("Section must not be None"));
		return;
	}

	if (!Binding.IsValid() && (!ComponentName.IsNone() || !SocketName.IsNone()))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("component '%s' and socket '%s' need a Binding to attach to"), *ComponentName.ToString(), *SocketName.ToString()));
		return;
	}

	if (!AudioSequencerEditorSubsystemPrivate::CheckCanEditSection(FunctionName, *Section))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetAudioSectionAttach", "Set Audio Section Attach"));
	Section->SetDefaultActorKey(Binding, ComponentName, SocketName);
}

void UAudioSequencerEditorSubsystem::GetAudioSectionAttach(UMovieSceneAudioSection* Section, FMovieSceneObjectBindingID& Binding, FName& ComponentName, FName& SocketName)
{
	using namespace UE::Audio::EditorScripting;

	Binding = FMovieSceneObjectBindingID();
	ComponentName = NAME_None;
	SocketName = NAME_None;

	const TCHAR* FunctionName = TEXT("GetAudioSectionAttach");
	if (!Section)
	{
		RaiseError(FunctionName, TEXT("Section must not be None"));
		return;
	}

	if (!CheckCanReadAsset(FunctionName, Section))
	{
		return;
	}

	const FMovieSceneActorReferenceKey& Key = Section->GetAttachActorData().GetDefault();
	Binding = Key.Object;
	ComponentName = Key.ComponentName;
	SocketName = Key.SocketName;
}

#undef LOCTEXT_NAMESPACE
