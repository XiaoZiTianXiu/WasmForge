// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSequencerShareTarget.h"
#include "DoodleScene.h"
#include "DoodleSequencerCommands.h"
#include "DoodleSequencerFunctions.h"
#include "DoodleSequencerModule.h"
#include "EditorViewportClient.h"
#include "ISequencer.h"
#include "Modes/DoodleEditorDefaultMode.h"
#include "MovieSceneDoodleBinding.h"
#include "SEditorViewport.h"
#include "Share/DoodleEditorShareRequest.h"
#include "Viewport/DoodleEditorViewportFunctions.h"

namespace UE::Doodle
{

FShareTargetMetadata FShareTargetSequencer::GetMetadata() const
{
	return FShareTargetMetadata::Create(FSequencerCommands::Get().AddToLevelSequence, EShareTargetCategory::Apps);
}

bool FShareTargetSequencer::IsCompatible(const FShareRequest& InRequest) const
{
	if (!IsDoodleBindingAllowed() || !FSequencerModule::FindActiveLevelSequencer().IsValid())
	{
		return false;
	}

	// Sequencer only supported in default doodle mode
	if (!InRequest.CastActiveMode<FDefaultMode>().IsValid())
	{
		return false;
	}

	// Sequencer share target only compatible in level editor
	if (TSharedPtr<const SEditorViewport> Viewport = FindEditorViewport(InRequest))
	{
		const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport->GetViewportClient();
		return ViewportClient.IsValid() && ViewportClient->IsLevelEditorClient();
	}

	return false;
}

bool FShareTargetSequencer::Share(const FShareRequest& InRequest)
{
	const TSharedPtr<ISequencer> Sequencer = FSequencerModule::FindActiveLevelSequencer();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	FDoodleScene Scene;
	{
		const TSharedPtr<SEditorViewport> Viewport = FindEditorViewport(InRequest);
		if (!Viewport.IsValid())
		{
			return false;
		}

		const FDoodleScene* const ViewportScene = FindViewportScratchScene(Viewport);
		if (!ViewportScene)
		{
			return false;
		}

		Scene = *ViewportScene;
	}

	UMovieSceneDoodleBinding* Binding = nullptr;
	if (!CreateDoodleBinding(Sequencer, /*Out*/&Binding))
	{
		return false;
	}
	check(Binding);

	Binding->SetDoodleScene(MoveTemp(Scene));

	// Empty selection. FSequencer::OnAddTrack already empties selection, but we don't want to select this new binding automatically.
	Sequencer->EmptySelection();
	return true;
}

} // UE::Doodle
