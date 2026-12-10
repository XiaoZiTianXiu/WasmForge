// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "CurveKeyEditors/SequencerKeyEditor.h"
#include "Channels/MovieSceneByteChannel.h"

class SEnumCurveKeyEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEnumCurveKeyEditor) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, const TSequencerKeyEditor<FMovieSceneByteChannel, uint8>& InKeyEditor, UEnum* Enum);

private:

	int32 OnGetCurrentValueAsInt() const { return KeyEditor.GetCurrentValue(); }
	void OnChangeKey(int32 Selection, ESelectInfo::Type SelectionType);

	TSequencerKeyEditor<FMovieSceneByteChannel, uint8> KeyEditor;
};
