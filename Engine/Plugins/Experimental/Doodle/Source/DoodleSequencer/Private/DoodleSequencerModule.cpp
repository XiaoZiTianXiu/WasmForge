// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSequencerModule.h"
#include "DoodleSequencerBinding.h"
#include "DoodleSequencerCommands.h"
#include "DoodleSequencerSelection.h"
#include "DoodleSequencerStyle.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "LevelSequence.h"
#include "MovieSceneSequence.h"
#include "Share/DoodleEditorShareTargetRegistry.h"
#include "Share/DoodleSequencerShareTarget.h"
#include "Styling/SlateStyleRegistry.h"
#include "Templates/SharedPointer.h"

namespace UE::Doodle
{

TSharedPtr<ISequencer> FSequencerModule::FindActiveLevelSequencer()
{
	const FSequencerModule* const Module = FModuleManager::GetModulePtr<FSequencerModule>(UE_MODULE_NAME);
	if (!Module)
	{
		return nullptr;
	}

	// Mirrors the logic from ULevelSequenceEditorSubsystem::GetActiveSequencer
	for (const TUniquePtr<FSequencerSelection>& Selection : Module->SequencerSelections)
	{
		if (!Selection.IsValid())
		{
			continue;
		}

		const TSharedPtr<ISequencer> Sequencer = Selection->GetSequencer();
		if (!Sequencer.IsValid())
		{
			continue;
		}

		const UMovieSceneSequence* const Sequence = Sequencer->GetFocusedMovieSceneSequence();
		if (Sequence && Sequence->IsA<ULevelSequence>())
		{
			return Sequencer;
		}
	}

	return nullptr;
}

void FSequencerModule::StartupModule()
{
	FSlateStyleRegistry::RegisterSlateStyle(FSequencerStyle::Get());
	FSequencerCommands::Register();

	RegisterSequencerCustomizations();
	RegisterShareTargets();
}

void FSequencerModule::ShutdownModule()
{
	UnregisterShareTargets();
	UnregisterSequencerCustomizations();

	FSequencerCommands::Unregister();
	FSlateStyleRegistry::UnRegisterSlateStyle(FSequencerStyle::Get());
	FSequencerStyle::TearDown();
}

void FSequencerModule::RegisterSequencerCustomizations()
{
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");

	CreateBindingDelegate = SequencerModule.RegisterEditorObjectBinding(FOnCreateEditorObjectBinding::CreateLambda(
		[](const TSharedRef<ISequencer>& InSequencer)
		{
			return MakeShared<FSequencerBinding>(InSequencer);
		}));

	SequencerCreatedDelegate = SequencerModule.RegisterOnSequencerCreated(FOnSequencerCreated::FDelegate::CreateRaw(this, &FSequencerModule::OnSequencerCreated));
}

void FSequencerModule::UnregisterSequencerCustomizations()
{
	SequencerSelections.Reset();

	ISequencerModule* const SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer");
	if (!SequencerModule)
	{
		return;
	}

	SequencerModule->UnRegisterEditorObjectBinding(CreateBindingDelegate);
	CreateBindingDelegate.Reset();

	SequencerModule->UnregisterOnSequencerCreated(SequencerCreatedDelegate);
	SequencerCreatedDelegate.Reset();
}

void FSequencerModule::RegisterShareTargets()
{
	FShareTargetRegistry& Registry = FShareTargetRegistry::Get();
	ShareTargetHandles =
		{
			Registry.RegisterShareTarget<FShareTargetSequencer>(),
		};
}

void FSequencerModule::UnregisterShareTargets()
{
	if (FShareTargetRegistry* const Registry = FShareTargetRegistry::TryGet())
	{
		for (const FShareTargetHandle& Handle : ShareTargetHandles)
		{
			Registry->UnregisterShareTarget(Handle);
		}
	}
	ShareTargetHandles.Reset();
}

void FSequencerModule::OnSequencerCreated(TSharedRef<ISequencer> InSequencer)
{
	SequencerSelections.RemoveAll(
		[](const TUniquePtr<FSequencerSelection>& InSelection)
		{
			return !InSelection.IsValid() || !InSelection->IsValid();
		});

	SequencerSelections.Add(MakeUnique<FSequencerSelection>(InSequencer));
}

} // UE::Doodle


IMPLEMENT_MODULE(UE::Doodle::FSequencerModule, DoodleSequencer)
