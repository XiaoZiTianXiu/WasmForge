// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeDepthMeshActorFactory.h"

#include "CompositeAnalytics.h"
#include "CompositeDepthMeshActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CompositeDepthMeshActorFactory)

#define LOCTEXT_NAMESPACE "CompositeDepthMeshActorFactory"

UCompositeDepthMeshActorFactory::UCompositeDepthMeshActorFactory(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	DisplayName = LOCTEXT("DisplayName", "Composite Depth Mesh Actor");
	NewActorClass = ACompositeDepthMeshActor::StaticClass();
}

void UCompositeDepthMeshActorFactory::PostSpawnActor(UObject* Asset, AActor* NewActor)
{
	Super::PostSpawnActor(Asset, NewActor);

	ACompositeDepthMeshActor* DepthMeshActor = Cast<ACompositeDepthMeshActor>(NewActor);

	if (IsValid(DepthMeshActor) && !DepthMeshActor->IsTemplate() && !DepthMeshActor->HasAnyFlags(RF_Transient))
	{
		Composite::Analytics::RecordActorAdded(*DepthMeshActor);
	}
}

#undef LOCTEXT_NAMESPACE
