// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeSkySphereActorFactory.h"

#include "CompositeAnalytics.h"
#include "CompositeSkySphereActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CompositeSkySphereActorFactory)

#define LOCTEXT_NAMESPACE "CompositeSkySphereActorFactory"

UCompositeSkySphereActorFactory::UCompositeSkySphereActorFactory(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	DisplayName = LOCTEXT("DisplayName", "Composite Sky Sphere Actor");
	NewActorClass = ACompositeSkySphereActor::StaticClass();
}

void UCompositeSkySphereActorFactory::PostSpawnActor(UObject* Asset, AActor* NewActor)
{
	Super::PostSpawnActor(Asset, NewActor);

	ACompositeSkySphereActor* SkySphereActor = Cast<ACompositeSkySphereActor>(NewActor);

	if (IsValid(SkySphereActor) && !SkySphereActor->IsTemplate() && !SkySphereActor->HasAnyFlags(RF_Transient))
	{
		Composite::Analytics::RecordActorAdded(*SkySphereActor);
	}
}

#undef LOCTEXT_NAMESPACE
