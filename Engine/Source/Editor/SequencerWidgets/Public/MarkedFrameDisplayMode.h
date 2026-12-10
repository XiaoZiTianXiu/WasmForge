// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "MarkedFrameDisplayMode.generated.h"

/** Represents how marked frames are displayed on a timeline */
UENUM()
enum class EMarkedFrameDisplayMode : uint8
{
	/** Do not draw marks, mark ranges, or the marked frames timeline area */
	Hidden = 0 UMETA(DisplayName="Hidden", Hidden),

	/** Draw marks and mark ranges on a single row, allowing overlapping mark ranges to draw on top of each other */
	Stack = 1 UMETA(DisplayName="Stack"),

	/** Draw overlapping mark ranges on separate rows while reusing rows for mark ranges that do not overlap */
	Compact = 2 UMETA(DisplayName="Compact"),

	/** Draw each mark range on its own row, expanding the timeline height to fit all mark range rows */
	Layer = 3 UMETA(DisplayName="Layer"),

	SequencerDefault = Compact UMETA(Hidden),
	CurveEditorDefault = Stack UMETA(Hidden)
};

namespace UE::Sequencer
{

/** Returns the next display mode in the order used by the "Cycle Display" command */
constexpr EMarkedFrameDisplayMode GetNextMarkedFrameDisplayMode(const EMarkedFrameDisplayMode InDisplayMode)
{
	switch (InDisplayMode)
	{
	case EMarkedFrameDisplayMode::Hidden:
		return EMarkedFrameDisplayMode::Stack;
	case EMarkedFrameDisplayMode::Stack:
		return EMarkedFrameDisplayMode::Compact;
	case EMarkedFrameDisplayMode::Compact:
		return EMarkedFrameDisplayMode::Layer;
	case EMarkedFrameDisplayMode::Layer:
	default:
		return EMarkedFrameDisplayMode::Hidden;
	}
}

} // namespace UE::Sequencer
