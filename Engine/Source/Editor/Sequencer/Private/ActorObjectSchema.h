// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "ISequencerObjectSchema.h"

class AActor;
class ISequencer;
class FMenuBuilder;

namespace UE::Sequencer
{

class FActorSchema : public IObjectSchema
{
	FText GetPrettyName(const UObject* Object) const override;
	UObject* GetParentObject(UObject* Object) const override;
	FObjectSchemaRelevancy GetRelevancy(const UObject* InObject) const override;
	TSharedPtr<FExtender> ExtendObjectBindingMenu(TSharedRef<FUICommandList> CommandList, TWeakPtr<ISequencer> WeakSequencer, TArrayView<UObject* const> ContextSensitiveObjects) const override;
private:

	void HandleTrackMenuExtensionAddTrack(FMenuBuilder& AddTrackMenuBuilder, TWeakPtr<ISequencer> WeakSequencer, TArray<AActor*> Actors) const;
	void HandleAddComponentActionExecute(FText ComponentName, TWeakPtr<ISequencer> WeakSequencer, TArray<AActor*> Actors) const;
};

} // namespace UE::Sequencer