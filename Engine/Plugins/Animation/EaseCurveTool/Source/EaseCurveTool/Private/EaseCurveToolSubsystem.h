// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveKeySelection.h"
#include "EaseCurveTangents.h"
#include "EditorSubsystem.h"
#include "Internationalization/Text.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "EaseCurveToolSubsystem.generated.h"

class UEaseCurveLibrary;
class UMovieSceneSequence;

/**
 * Scripting entry points of the Ease Curve Tool. Each acts on the keys selected in the open Sequencer focused on a sequence,
 * through the tool instance that Sequencer has, so a Curve Editor selection takes priority over a Sequencer selection as it
 * does for the tool's own widgets. A sequence that more than one open Sequencer is focused on is refused as ambiguous, and so
 * is one whose display rate or tick resolution is not positive, a selected channel or section that is no longer in the
 * sequence, a selected float or double key that is no longer in its channel, and a selection that could not be read in full,
 * which the widgets act on as far as it was read. As the tool's own commands do, an ease leaves the selected key and the next
 * one cubic, broken and weighted on both sides, so a cubic segment before the selected key or after the next can change shape
 * where those keys were not already in that form.
 */
UCLASS(MinimalAPI)
class UEaseCurveToolSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override;
	virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

	/**
	 * Eases each selected key toward the key after it with Tangents, which describe the ease normalized to run from (0, 0)
	 * to (1, 1). Raises when a value is not finite or beyond a float, when a weight is negative, when a tangent scales past what
	 * a key tangent holds, when no open Sequencer or more than one is focused on Sequence, when that Sequencer is read-only,
	 * when Sequence or a section holding a selected key may not be written, when no selected float or double key has a key
	 * after it, or when an In operation meets a selected key whose segment ignores tangents, a constant key or a linear one
	 * while Sequencer.LinearCubicInterpolation is off, which InOut would make cubic. A tangent steeper than the key conversion
	 * represents, near vertical once scaled to the keys, is written at the steepest slope it holds, as the tool's own commands
	 * write it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	void ApplyTangentsToSelectedKeys(UMovieSceneSequence* const Sequence
		, const FEaseCurveTangents& Tangents
		, const EEaseCurveToolOperation Operation = EEaseCurveToolOperation::InOut);

	/**
	 * Eases each selected key toward the key after it with the preset Library holds under Category and Name, compared
	 * without regard to case. Raises as ApplyTangentsToSelectedKeys does, and when Library is None or may not be read,
	 * Category or Name is empty, or Library has no such preset.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	void ApplyPresetToSelectedKeys(UMovieSceneSequence* const Sequence
		, UEaseCurveLibrary* const Library
		, const FText& Category
		, const FText& Name
		, const EEaseCurveToolOperation Operation = EEaseCurveToolOperation::InOut);

	/**
	 * The average ease of the selected keys toward the keys after them, normalized to run from (0, 0) to (1, 1), as the
	 * tool's graph shows it: a key without weighted tangents reads back the weight its tangent stores, zero unless it was
	 * weighted once, which the channel ignores and GetSelectedKeyError reports, and a near vertical tangent reads back within
	 * the graph's float precision. Raises when no open Sequencer or more than one is focused on Sequence, a section holding
	 * a selected key may not be read, or no selected float or double key has a key after it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	FEaseCurveTangents GetSelectedKeyTangents(UMovieSceneSequence* const Sequence) const;

	/**
	 * What keeps the selected keys from showing an ease, or None. LastKey stops an apply, and the other values describe the keys
	 * as they are now. Raises when no open Sequencer or more than one is focused on Sequence, a section holding a selected key
	 * may not be read, no key is selected, or none is on a float or double channel.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	EEaseCurveToolError GetSelectedKeyError(UMovieSceneSequence* const Sequence) const;
};
