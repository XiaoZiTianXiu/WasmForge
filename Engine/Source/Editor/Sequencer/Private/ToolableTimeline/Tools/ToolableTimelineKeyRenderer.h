// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/Views/KeyRenderer.h"
#include "MVVM/Views/KeyingFilterRendererInterface.h"
#include "SequencerSelectedKey.h"

enum class ESelectionPreviewState;
struct FSequencerFilterData;

namespace UE::Sequencer::ToolableTimeline
{

class FToolableTimelineKeySelection;

struct FToolableTimelineKeyRenderer : FKeyingFilterRendererInterface
{
	FToolableTimelineKeyRenderer(const FToolableTimelineKeySelection& InKeySelection, const FSequencerFilterData& InKeyingFilterData);

	//~ Begin IKeyRendererInterface

	virtual bool HasAnySelectedKeys() const override;
	virtual bool HasAnyPreviewSelectedKeys() const override;
	virtual bool HasAnyHoveredKeys() const override;

	virtual bool IsKeySelected(const TViewModelPtr<IKeyExtension>& InOwner, const FKeyHandle InKey) const override;
	virtual bool IsKeyHovered(const TViewModelPtr<IKeyExtension>& InOwner, const FKeyHandle InKey) const override;

	virtual EKeySelectionPreviewState GetPreviewSelectionState(const TViewModelPtr<IKeyExtension>& InOwner, const FKeyHandle InKey) const override;

	//~ End IKeyRendererInterface

private:
	TSet<FSequencerSelectedKey> HoveredKeys;

	TMap<FSequencerSelectedKey, ESelectionPreviewState> SelectionPreview;

	TSet<FSequencerSelectedKey> SelectedKeys;
};

} // namespace UE::Sequencer::ToolableTimeline
