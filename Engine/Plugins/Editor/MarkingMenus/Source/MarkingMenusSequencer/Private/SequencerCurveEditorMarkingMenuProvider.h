// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "IMarkingMenuContextProvider.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"

class FSequencerMarkingMenuProvider;
class FWidgetPath;
class ISequencer;
class SCurveEditorPanel;
class SWidget;
struct FMarkingMenuInvocation;
struct FToolMenuContext;

/**
 * Matches the Curve Editor panel of a level editor sequencer under the cursor and gives menus a USequencerToolMenuContext
 * for that sequencer plus the panel's and the sequencer's Curve Editor command lists. The Curve Editor is a tab outside
 * the sequencer widget, so FSequencerMarkingMenuProvider never matches it. The sequencers come from the Sequencer provider.
 */
class FSequencerCurveEditorMarkingMenuProvider : public IMarkingMenuContextProvider
{
public:
	explicit FSequencerCurveEditorMarkingMenuProvider(TSharedRef<const FSequencerMarkingMenuProvider> InSequencerProvider);

	//~ Begin IMarkingMenuContextProvider
	virtual int32 Match(const FMarkingMenuInvocation& InInvocation) const override;
	virtual void PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const override;
	virtual bool PopulatePreviewContext(FToolMenuContext& OutContext) const override;
	virtual FText GetDescription() const override;
	//~ End IMarkingMenuContextProvider

	/**
	 * The panel of InSequencer's Curve Editor, or null when it has no Curve Editor extension, Curve Editor or panel.
	 * Does not check IsLevelEditorSequencer.
	 */
	static TSharedPtr<SCurveEditorPanel> FindCurveEditorPanel(const ISequencer& InSequencer);

	/** The deepest index in InPath whose widget is one of InPanels, or INDEX_NONE. */
	static int32 FindPanelIndex(const FWidgetPath& InPath, TConstArrayView<TSharedRef<SWidget>> InPanels);

private:
	TSharedRef<const FSequencerMarkingMenuProvider> SequencerProvider;
};
