// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "ActorEditorContextState.generated.h"

UCLASS(MinimalAPI, Within = ActorEditorContextStateCollection)
class UActorEditorContextClientState : public UObject
{
	GENERATED_BODY()
};

UCLASS(MinimalAPI)
class UActorEditorContextStateCollection : public UObject
{
	GENERATED_BODY()

public:
	template <class TState>
	const TState* GetState() const
	{
		return Cast<TState>(ClientStates.FindRef(TState::StaticClass()));
	}

	void AddState(UActorEditorContextClientState* InState)
	{
		ClientStates.Emplace(InState->GetClass(), InState);
	}

	bool IsEmpty() const
	{
		return ClientStates.IsEmpty();
	}

private:
	void Reset()
	{
		ClientStates.Reset();
	}

	UPROPERTY(VisibleAnywhere, Instanced, Category = States, meta = (DisplayName = "Context"))
	TMap<TSubclassOf<UActorEditorContextClientState>, TObjectPtr<UActorEditorContextClientState>> ClientStates;

	friend class UActorEditorContextSubsystem;
};
