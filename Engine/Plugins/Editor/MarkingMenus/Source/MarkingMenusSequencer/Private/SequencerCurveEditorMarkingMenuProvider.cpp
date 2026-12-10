// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerCurveEditorMarkingMenuProvider.h"

#include "CurveEditor.h"
#include "Framework/Commands/UICommandList.h"
#include "ISequencer.h"
#include "Internationalization/Internationalization.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/WidgetPath.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MarkingMenuTypes.h"
#include "SCurveEditorPanel.h"
#include "SequencerMarkingMenuProvider.h"
#include "SequencerToolMenuContext.h"
#include "ToolMenuContext.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SWidget.h"

#define LOCTEXT_NAMESPACE "MarkingMenusSequencerCurveEditorProvider"

namespace UE::MarkingMenus::SequencerMenus::Private::CurveEditorProvider
{
	/** The level editor sequencers that have a Curve Editor panel, with each panel at the same index in OutPanels. */
	static void CurveEditorProvider_CollectPanels(const FSequencerMarkingMenuProvider& InSequencerProvider, TArray<TSharedRef<ISequencer>>& OutSequencers, TArray<TSharedRef<SWidget>>& OutPanels)
	{
		for (const TSharedRef<ISequencer>& Sequencer : InSequencerProvider.GetLiveSequencers())
		{
			if (!Sequencer->IsLevelEditorSequencer())
			{
				continue;
			}

			const TSharedPtr<SCurveEditorPanel> Panel = FSequencerCurveEditorMarkingMenuProvider::FindCurveEditorPanel(*Sequencer);
			if (Panel.IsValid())
			{
				OutSequencers.Add(Sequencer);
				OutPanels.Add(Panel.ToSharedRef());
			}
		}
	}

	/** The index of the deepest path widget that is one of InPanels, with that panel in OutPanelIndex. */
	static int32 CurveEditorProvider_FindMatch(const FWidgetPath& InPath, TConstArrayView<TSharedRef<SWidget>> InPanels, int32& OutPanelIndex)
	{
		OutPanelIndex = INDEX_NONE;

		for (int32 PathIndex = InPath.Widgets.Num() - 1; PathIndex >= 0; --PathIndex)
		{
			const SWidget* PathWidget = &InPath.Widgets[PathIndex].Widget.Get();
			for (int32 PanelIndex = 0; PanelIndex < InPanels.Num(); ++PanelIndex)
			{
				if (PathWidget == &InPanels[PanelIndex].Get())
				{
					OutPanelIndex = PanelIndex;
					return PathIndex;
				}
			}
		}
		return INDEX_NONE;
	}

	static void CurveEditorProvider_PopulateContext(const TSharedRef<ISequencer>& InSequencer, const SCurveEditorPanel& InPanel, FToolMenuContext& OutContext)
	{
		// The open menu keeps this context alive, so it may only reference the sequencer weakly.
		USequencerToolMenuContext* SequencerContext = NewObject<USequencerToolMenuContext>();
		SequencerContext->WeakSequencer = InSequencer;
		OutContext.AddObject(SequencerContext);

		OutContext.AppendCommandList(InPanel.GetCommands());
		OutContext.AppendCommandList(InSequencer->GetCommandBindings(ESequencerCommandBindings::CurveEditor));
	}
}

FSequencerCurveEditorMarkingMenuProvider::FSequencerCurveEditorMarkingMenuProvider(TSharedRef<const FSequencerMarkingMenuProvider> InSequencerProvider)
	: SequencerProvider(MoveTemp(InSequencerProvider))
{
}

int32 FSequencerCurveEditorMarkingMenuProvider::Match(const FMarkingMenuInvocation& InInvocation) const
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::CurveEditorProvider;

	TArray<TSharedRef<ISequencer>> Sequencers;
	TArray<TSharedRef<SWidget>> Panels;
	CurveEditorProvider_CollectPanels(*SequencerProvider, Sequencers, Panels);
	return FindPanelIndex(InInvocation.WidgetPath, Panels);
}

void FSequencerCurveEditorMarkingMenuProvider::PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::CurveEditorProvider;

	TArray<TSharedRef<ISequencer>> Sequencers;
	TArray<TSharedRef<SWidget>> Panels;
	CurveEditorProvider_CollectPanels(*SequencerProvider, Sequencers, Panels);

	int32 PanelIndex = INDEX_NONE;
	if (CurveEditorProvider_FindMatch(InInvocation.WidgetPath, Panels, PanelIndex) == INDEX_NONE)
	{
		return;
	}

	const TSharedPtr<SCurveEditorPanel> Panel = FindCurveEditorPanel(*Sequencers[PanelIndex]);
	if (Panel.IsValid())
	{
		CurveEditorProvider_PopulateContext(Sequencers[PanelIndex], *Panel, OutContext);
	}
}

bool FSequencerCurveEditorMarkingMenuProvider::PopulatePreviewContext(FToolMenuContext& OutContext) const
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::CurveEditorProvider;

	TArray<TSharedRef<ISequencer>> Sequencers;
	TArray<TSharedRef<SWidget>> Panels;
	CurveEditorProvider_CollectPanels(*SequencerProvider, Sequencers, Panels);
	if (Sequencers.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<SCurveEditorPanel> Panel = FindCurveEditorPanel(*Sequencers[0]);
	if (!Panel.IsValid())
	{
		return false;
	}

	CurveEditorProvider_PopulateContext(Sequencers[0], *Panel, OutContext);
	return true;
}

FText FSequencerCurveEditorMarkingMenuProvider::GetDescription() const
{
	return LOCTEXT("SequencerCurveEditorDescription", "The Level Sequence Editor's Curve Editor");
}

TSharedPtr<SCurveEditorPanel> FSequencerCurveEditorMarkingMenuProvider::FindCurveEditorPanel(const ISequencer& InSequencer)
{
	const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = InSequencer.GetViewModel();
	if (!ViewModel.IsValid())
	{
		return nullptr;
	}

	// Null for a sequencer that has no Curve Editor, so unlike Control Rig's lookup this must not ensure.
	const UE::Sequencer::FCurveEditorExtension* CurveEditorExtension = ViewModel->CastDynamic<UE::Sequencer::FCurveEditorExtension>();
	if (CurveEditorExtension == nullptr)
	{
		return nullptr;
	}

	const TSharedPtr<FCurveEditor> CurveEditor = CurveEditorExtension->GetCurveEditor();
	return CurveEditor.IsValid() ? CurveEditor->GetPanel() : nullptr;
}

int32 FSequencerCurveEditorMarkingMenuProvider::FindPanelIndex(const FWidgetPath& InPath, TConstArrayView<TSharedRef<SWidget>> InPanels)
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::CurveEditorProvider;

	int32 PanelIndex = INDEX_NONE;
	return CurveEditorProvider_FindMatch(InPath, InPanels, PanelIndex);
}

#undef LOCTEXT_NAMESPACE
