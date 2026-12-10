// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaSceneStateBlueprint.h"
#include "AvaSceneStateSchema.h"
#include "SceneStateVersion.h"

void UAvaSceneStateBlueprint::PostLoad()
{
	Super::PostLoad();

	// Previous versions to default to the motion design schema type
	if (GetLinkerCustomVersion(UE::SceneState::FVersion::Guid) < UE::SceneState::FVersion::Schema)
	{
		SetSceneStateSchema(UAvaSceneStateSchema::StaticClass());
	}
}
