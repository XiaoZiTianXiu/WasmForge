// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditorScreenSpace.h"
#include "CurveEditorSnapMetrics.h"
#include "Tools/Lattice/Drag/EKeyMoveMode.h"

struct FCurveModelID;
struct FKeyPosition;
class FCurveEditor;
template<typename OptionalType> struct TOptional;

namespace UE::CurveEditorTools
{
/** Util that you can snap points according to a curve editor's snapping settings. */
class FCurvePointSnapper
{
public:

	/** @return Unset if there's no curve view from which to get the FCurveEditorScreenSpace transform. */
	static TOptional<FCurvePointSnapper> MakeSnapper(FCurveEditor& InCurveEditor, const FCurveModelID& InCurveModelId);

	/** Snaps the point as per the snapping settings */
	FVector2D SnapPoint(const FVector2D& InCurveSpacePoint, EKeyMoveMode InDragMode = EKeyMoveMode::Unrestricted) const;

	/** Snaps the key as per the snapping settings */
	FKeyPosition SnapKey(const FKeyPosition& InKeyPosition, EKeyMoveMode InDragMode = EKeyMoveMode::Unrestricted) const;

private:

	explicit FCurvePointSnapper(const FCurveEditorScreenSpace& InCurveSpace, const FCurveSnapMetrics& InMetrics)
		: CurveSpace(InCurveSpace), SnapMetrics(InMetrics)
	{}

	const FCurveEditorScreenSpace CurveSpace;
	const FCurveSnapMetrics SnapMetrics;
};
}

