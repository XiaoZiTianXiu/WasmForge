// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelInstance/LevelInstanceEditorPivotActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelInstanceEditorPivotActor)

ALevelInstancePivot::ALevelInstancePivot(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("RootComponent"));
	RootComponent->Mobility = EComponentMobility::Static;
#if WITH_EDITORONLY_DATA
	bActorLabelEditable = false;
#endif // WITH_EDITORONLY_DATA
}

#if WITH_EDITOR

void ALevelInstancePivot::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);

	if (bFinished)
	{
		UpdateOffset();
	}
}

void ALevelInstancePivot::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	UpdateOffset();
}

void ALevelInstancePivot::PostEditUndo()
{
	Super::PostEditUndo();

	UpdateOffset();
}

#endif

