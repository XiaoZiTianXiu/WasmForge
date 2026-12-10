// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/Text3DEditorActorFactory.h"
#include "Text3DActor.h"

#define LOCTEXT_NAMESPACE "Text3DEditorActorFactory"

UText3DEditorActorFactory::UText3DEditorActorFactory()
{
	DisplayName = LOCTEXT("Text3D", "Text 3D");
	NewActorClass = AText3DActor::StaticClass();
	SpawnPositionOffset = FVector(0, 0, 0);
	bUseSurfaceOrientation = false;
}

#undef LOCTEXT_NAMESPACE
