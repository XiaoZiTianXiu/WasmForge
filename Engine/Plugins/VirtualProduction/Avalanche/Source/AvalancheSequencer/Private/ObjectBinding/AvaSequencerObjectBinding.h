// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "ISequencerEditorObjectBinding.h"
#include "Templates/SharedPointer.h"

class AActor;
class ISequencer;

class FAvaSequencerObjectBinding : public ISequencerEditorObjectBinding
{
public:
	FAvaSequencerObjectBinding(TSharedRef<ISequencer> InSequencer);

	//~ Begin ISequencerEditorObjectBinding
	virtual FText GetDisplayName() const override;
	virtual void BuildSequencerAddMenu(FMenuBuilder& OutMenuBuilder) override;
	virtual bool SupportsSequence(UMovieSceneSequence* InSequence) const override;
	//~ End ISequencerEditorObjectBinding
	
private:
	/** Menu extension callback for the add menu */
	void AddPossessActorMenuExtensions(FMenuBuilder& OutMenuBuilder);
	
	/** Add the specified actors to the sequencer */
	void AddActorsToSequencer(const TArray<AActor*>& InActors);

	TWeakPtr<ISequencer> SequencerWeak;
};