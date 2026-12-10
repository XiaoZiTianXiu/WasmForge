// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class FCurveEditorTree;
class FCurveEditor;
class SCurveEditorTree;

namespace UE::Sequencer
{
class FCurveModelSyncer;
class FSequencerSelection;

/** Applies selection in Sequencer to Curve Editor. */
void ApplySequencerToCurveEditorSelection(
	const TSharedPtr<FSequencerSelection>& InSelection, 
	const TSharedRef<FCurveEditor>& InCurveEditorModel, 
	const TSharedRef<SCurveEditorTree>& InCurveEditorTreeView
	);

/** Expands the tree hierarchy to show all items selected in Curve Editor. */
void ExpandSelectedCurveEditorItems(FCurveEditorTree& InTree, SCurveEditorTree& InTreeView);

/** Applies selection in Curve Editor to Sequencer.*/
void ApplyCurveEditorToSequencer(FSequencerSelection& InSelection, const FCurveEditorTree& InTree, const FCurveModelSyncer& InCurveModelSyncer);

/** Expands the tree hierarchy to show all items selected in Sequencer. */
void ExpandSelectedSequencerItems(const FSequencerSelection& InSelection);
} // namespace UE::Sequencer
