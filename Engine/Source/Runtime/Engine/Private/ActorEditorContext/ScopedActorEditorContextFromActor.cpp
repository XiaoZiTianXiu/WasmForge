// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "ActorEditorContext/ScopedActorEditorContextFromActor.h"
#include "Subsystems/ActorEditorContextSubsystem.h"

FScopedActorEditorContextFromActor::FScopedActorEditorContextFromActor(AActor* InActor)
{
	UActorEditorContextSubsystem::Get()->PushContext();
	UActorEditorContextSubsystem::Get()->InitializeContextFromActor(InActor);
}

FScopedActorEditorContextFromActor::~FScopedActorEditorContextFromActor()
{
	UActorEditorContextSubsystem::Get()->PopContext();
}

#endif