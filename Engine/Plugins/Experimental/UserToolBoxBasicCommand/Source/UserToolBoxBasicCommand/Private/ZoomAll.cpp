// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "ZoomAll.h"

#include "GameFramework/Actor.h"
#include "EngineUtils.h"
#include "EditorViewportClient.h"

UZoomAll::UZoomAll()
{
	Name="Zoom All";
	Tooltip="Zoom the camera to see the whole scene";
	Category="Viewport";
}

void UZoomAll::Execute()
{
	UWorld* World = GEngine->GetWorldContexts()[0].World();

	TActorIterator<AActor> Actor(World, AActor::StaticClass());
	FBox BoundingBox = Actor->GetComponentsBoundingBox();

	for (; Actor; ++Actor)
	{
		if (*Actor != nullptr)
		{
			BoundingBox += Actor->GetComponentsBoundingBox();
		}
	}

	FEditorViewportClient* EditorViewportClient = static_cast<FEditorViewportClient*>(GEditor->GetActiveViewport()->GetClient());
	EditorViewportClient->FocusViewportOnBox(BoundingBox);

	
}
