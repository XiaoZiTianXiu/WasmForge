// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CurveEditorTypes.h"
#include "Curves/KeyHandle.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#define UE_API CURVEEDITOR_API

class FCurveEditor;
class FCurveModel;

namespace UE::CurveEditor
{
	/** One curve's contribution to an in-flight interactive move: the curve and which of its keys are moving. */
	struct FKeyMoveEntry
	{
		FCurveModelID CurveID;
		TArray<FKeyHandle> Handles;
	};

	/** Appends one move entry for InCurveID, skipping empty handle sets (an empty entry drives nothing). */
	UE_API void AppendMoveEntry(TArray<FKeyMoveEntry>& OutEntries, FCurveModelID InCurveID, TArray<FKeyHandle> InHandles);

	/**
	 * Publishes the keys moving together in one interactive operation so a per-curve SetKeyPositions can skip any key
	 * a co-moving driver (a switch key carrying its boundary companions) already relocates. Construct as a stack local
	 * around the write loop; it is the active context for its lifetime. Only driver curves are retained.
	 */
	class FScopedKeyMoveContext : public FNoncopyable
	{
	public:

		UE_API explicit FScopedKeyMoveContext(TWeakPtr<FCurveEditor> InCurveEditor, TArray<FKeyMoveEntry> InEntries);
		UE_API ~FScopedKeyMoveContext();

		/** @return The context currently in scope, or nullptr if no interactive move is publishing one. */
		static UE_API const FScopedKeyMoveContext* GetActive();

		/** @return The curve editor that owns this move, or nullptr if it has since been destroyed. */
		UE_API FCurveEditor* GetCurveEditor() const;

		/** @return The moving entries whose curve drives other keys (a switch curve). Empty when none is moving. */
		TConstArrayView<FKeyMoveEntry> GetDrivers() const { return DriverEntries; }

		/** @return True if the move also includes keys on curves that don't drive other keys (non-switch curves). */
		bool HasNonDriverKeys() const { return bHasNonDriverKeys; }

	private:

		/** The curve editor this move belongs to, used to resolve each entry's FCurveModelID to a live FCurveModel. */
		const TWeakPtr<FCurveEditor> WeakCurveEditor;

		/** The subset of the move's entries whose curve drives other keys; the only entries a lock check consults. */
		TArray<FKeyMoveEntry> DriverEntries;

		/** The context this one nested within, restored as active when this scope ends. */
		const FScopedKeyMoveContext* Previous = nullptr;

		/** True if any non-empty entry's curve is missing or doesn't drive other keys. */
		bool bHasNonDriverKeys = false;
	};

	/**
	 * @return true if InHandle on InCurve is driven by a co-moving key elsewhere in InMove, so an interactive write of
	 * InHandle must be suppressed (the driver's move already relocates it).
	 */
	UE_API bool IsKeyLocked(const FCurveModel& InCurve, FKeyHandle InHandle, const FScopedKeyMoveContext& InMove);

	/**
	 * Convenience overload evaluated against the active context (@see FScopedKeyMoveContext::GetActive). Returns false
	 * when no interactive move is in scope, so SetKeyPositions implementations can call it unconditionally.
	 */
	UE_API bool IsKeyLocked(const FCurveModel& InCurve, FKeyHandle InHandle);
}

#undef UE_API
