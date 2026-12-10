// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorkspaceAssetViewportClient.h"

#include "PreviewScene.h"

namespace UE::Workspace
{
	void FWorkspaceAssetViewportClient::Tick(float DeltaTime)
	{
		if (PreviewScene)
		{
			PreviewScene->GetWorld()->Tick(LEVELTICK_All, DeltaTime);
		}

		FEditorViewportClient::Tick(DeltaTime);
	}
}