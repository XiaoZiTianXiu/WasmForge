// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/LoaderAdapter/LoaderAdapterActor.h"
#include "GameFramework/Actor.h"

#if WITH_EDITOR
FLoaderAdapterActor::FLoaderAdapterActor(AActor* InActor)
	: ILoaderAdapterSpatial(InActor->GetWorld())
	, Actor(InActor)
{
	SetUserCreated(true);
}

TOptional<FBox> FLoaderAdapterActor::GetBoundingBox() const
{
	return Actor->GetComponentsBoundingBox(/*bNonColliding*/true);
}

TOptional<FString> FLoaderAdapterActor::GetLabel() const
{
	return Actor->GetActorNameOrLabel();
}

bool FLoaderAdapterActor::Intersect(const FBox& Box) const
{
	// we'll always intersect until we start handling custom brushes
	return true;
}
#endif
