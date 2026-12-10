// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"

class SWidget;
struct FSlateEndWindowPaintArgs;

namespace UE::WidgetFinder::Private
{
	/**
	 * Draws a debug border around the selected widgets in the live UI, as the Widget Reflector visualizes a
	 * picked widget.
	 *
	 * Hooks FSlateCoreDelegates::OnEndWindowPaint and outlines each selection's cached geometry whenever its
	 * owning window paints. The selection is weak, so a destroyed widget simply stops being drawn.
	 */
	class FHighlighter
	{
	public:
		FHighlighter();
		~FHighlighter();

		FHighlighter(const FHighlighter&) = delete;
		FHighlighter& operator=(const FHighlighter&) = delete;

		/** Begin drawing highlights, subscribing to the paint hook. */
		void Enable();

		/** Stop drawing and unsubscribe. */
		void Disable();

		/** Set the widgets to outline. An empty array clears. */
		void SetSelection(const TArray<TWeakPtr<const SWidget>>& InWidgets);

		/** Clear the current selection. */
		void ClearSelection();

	private:
		void HandleEndWindowPaint(const FSlateEndWindowPaintArgs& Args);
		FDelegateHandle PaintHandle;

		TArray<TWeakPtr<const SWidget>> SelectedWidgetsWeak;
	};
}
