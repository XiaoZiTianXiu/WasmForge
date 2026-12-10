// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCollection/GeometryCollectionISMPoolActor.h"
#include "GeometryCollection/GeometryCollectionISMPoolComponent.h"
#include "GeometryCollection/GeometryCollectionISMPoolDebugDrawComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GeometryCollectionISMPoolActor)

AGeometryCollectionISMPoolActor::AGeometryCollectionISMPoolActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	ISMPoolComp = CreateDefaultSubobject<UGeometryCollectionISMPoolComponent>(TEXT("ISMPoolComp"));
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	RootComponent = ISMPoolComp;

#if UE_ENABLE_DEBUG_DRAWING
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	ISMPoolDebugDrawComp = CreateDefaultSubobject<UGeometryCollectionISMPoolDebugDrawComponent>(TEXT("ISMPoolDebug"));
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	ISMPoolDebugDrawComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISMPoolDebugDrawComp->SetCanEverAffectNavigation(false);
	ISMPoolDebugDrawComp->CanCharacterStepUpOn = ECanBeCharacterBase::ECB_No;
	ISMPoolDebugDrawComp->SetGenerateOverlapEvents(false);
	ISMPoolDebugDrawComp->SetupAttachment(ISMPoolComp);
#endif
}
