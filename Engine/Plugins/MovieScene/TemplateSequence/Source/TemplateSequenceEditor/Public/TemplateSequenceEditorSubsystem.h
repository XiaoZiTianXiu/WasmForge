// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "MovieSceneBindingProxy.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "TemplateSequenceEditorSubsystem.generated.h"

#define UE_API TEMPLATESEQUENCEEDITOR_API

class AActor;
class ISequencer;
class UTemplateSequence;

/**
 * Script access to template sequences and camera animation sequences, without needing them open in Sequencer.
 */
UCLASS(MinimalAPI)
class UTemplateSequenceEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/** The actor class the sequence binds to, or None when the sequence has no root binding. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TSubclassOf<AActor> GetBoundActorClass(UTemplateSequence* TemplateSequence);

	/**
	 * Rebind the sequence to ActorClass by replacing its root spawnable, moving the tracks and component bindings
	 * under the old root to the new one. Component bindings resolve by component name, so those ActorClass lacks no
	 * longer bind. Camera animation sequences only accept ACameraActor and its subclasses, and a sequence with more
	 * than one spawnable is rejected since its root is ambiguous.
	 * @return The new root binding, or the existing one when the sequence is already bound to ActorClass.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMovieSceneBindingProxy SetBoundActorClass(UTemplateSequence* TemplateSequence, TSubclassOf<AActor> ActorClass);

	//~ USubsystem interface
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	//~ IToolsetProvider interface
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	UE_API virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;

private:

	void OnSequencerCreated(TSharedRef<ISequencer> InSequencer);

	FDelegateHandle OnSequencerCreatedHandle;

	/** Open Sequencers, whose previews of a replaced root binding must be destroyed. */
	TArray<TWeakPtr<ISequencer>> Sequencers;
};

#undef UE_API
