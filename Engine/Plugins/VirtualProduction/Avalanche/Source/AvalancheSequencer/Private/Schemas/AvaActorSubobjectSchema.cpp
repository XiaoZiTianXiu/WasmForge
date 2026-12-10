// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaActorSubobjectSchema.h"
#include "GameFramework/Actor.h"

UObject* FAvaActorSubobjectSchema::GetParentObject(UObject* InObject) const
{
	if (InObject)
	{
		return InObject->GetTypedOuter<AActor>();
	}
	return nullptr;
}

UE::Sequencer::FObjectSchemaRelevancy FAvaActorSubobjectSchema::GetRelevancy(const UObject* InObject) const
{
	// Return a non-zero priority so that it wins against the default relevancy
	return UE::Sequencer::FObjectSchemaRelevancy(nullptr, 1);
}

TSharedPtr<FExtender> FAvaActorSubobjectSchema::ExtendObjectBindingMenu(TSharedRef<FUICommandList> InCommandList
	, TWeakPtr<ISequencer> InSequencerWeak
	, TConstArrayView<UObject*> InContextSensitiveObjects) const
{
	return nullptr;
}
