// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InteractiveTools/AvaCameraActorTool.h"
#include "AvaViewportUtils.h"
#include "EditorViewportClient.h"
#include "InteractiveToolManager.h"
#include "ViewportClient/IAvaViewportClient.h"

UAvaCameraActorTool::UAvaCameraActorTool()
{
}

void UAvaCameraActorTool::DefaultAction()
{
	Super::DefaultAction();

	if (IsValid(SpawnedActor))
	{
		if (IToolsContextQueriesAPI* ContextAPI = GetToolManager()->GetContextQueriesAPI())
		{
			if (UWorld* World = ContextAPI->GetCurrentEditingWorld())
			{
				if (TSharedPtr<IAvaViewportClient> AvaViewportClient = FAvaViewportUtils::GetAvaViewportClient(GetViewport(EAvaViewportStatus::Focused)))
				{
					if (const FEditorViewportClient* EditorViewportClient = AvaViewportClient->AsEditorViewportClient())
					{
						const FViewportCameraTransform ViewTransform = EditorViewportClient->GetViewTransform();

						SpawnedActor->SetActorLocationAndRotation(
							ViewTransform.GetLocation(),
							ViewTransform.GetRotation()
						);
					}
				}
			}
		}
	}
}
