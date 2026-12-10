// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SequencerKeyEditor.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "Channels/MovieSceneTextChannel.h"
#include "Widgets/SCompoundWidget.h"

class ISequencer;

/**
 * A widget for editing a curve representing text keys.
 */
class STextCurveKeyEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STextCurveKeyEditor){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSequencerKeyEditor<FMovieSceneTextChannel, FText>& InKeyEditor);

private:
	/** Gets the evaluated Text value at the current sequencer time */
	FText GetText() const;

	/** Updates the CachedText result to the committed text and adds/updates a key to the text channel at the current sequencer time */
	void OnTextCommitted(const FText& InText, ETextCommit::Type InCommitType);

	TSequencerKeyEditor<FMovieSceneTextChannel, FText> KeyEditor;
};
