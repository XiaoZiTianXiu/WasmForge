// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/AvaInteractiveToolsStaticMeshActorTool.h"
#include "AvalancheInteractiveToolsModule.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Builders/AvaInteractiveToolsStaticMeshActorToolBuilder.h"

UAvaInteractiveToolsStaticMeshActorTool::UAvaInteractiveToolsStaticMeshActorTool()
{
	ActorClass = AStaticMeshActor::StaticClass();
}

void UAvaInteractiveToolsStaticMeshActorTool::OnRegisterTool(IAvalancheInteractiveToolsModule* InAITModule)
{
	FAvaInteractiveToolsToolParameters ToolParameters = UAvaInteractiveToolsStaticMeshActorToolBuilder::CreateToolParameters(
		Category,
		Command,
		Identifier,
		Priority,
		StaticMesh,
		GetClass()
	);

	InAITModule->RegisterTool(Category, MoveTemp(ToolParameters));
}

AActor* UAvaInteractiveToolsStaticMeshActorTool::SpawnActor(TSubclassOf<AActor> InActorClass, EAvaViewportStatus InViewportStatus,
	const FVector2f& InViewportPosition, bool bInPreview, FString* InActorLabelOverride)
{
	AActor* Actor = Super::SpawnActor(InActorClass, InViewportStatus, InViewportPosition, bInPreview, InActorLabelOverride);

	if (AStaticMeshActor* StaticMeshActor = Cast<AStaticMeshActor>(Actor))
	{
		StaticMeshActor->GetStaticMeshComponent()->SetStaticMesh(StaticMesh);
		StaticMeshActor->SetMobility(EComponentMobility::Type::Movable);
	}

	return Actor;
}
