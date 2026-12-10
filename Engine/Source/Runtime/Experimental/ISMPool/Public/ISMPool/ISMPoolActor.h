// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "GameFramework/Actor.h"
#include "ISMPoolActor.generated.h"

class UISMPoolComponent;
class UISMPoolDebugDrawComponent;

UCLASS(ConversionRoot, ComponentWrapperClass, MinimalAPI)
class AISMPoolActor : public AActor
{
	GENERATED_UCLASS_BODY()

private:
	UPROPERTY(Category = ISMPoolActor, VisibleAnywhere, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UISMPoolComponent> ISMPoolComp;

#if UE_ENABLE_DEBUG_DRAWING
	TObjectPtr<class UISMPoolDebugDrawComponent> ISMPoolDebugDrawComp;
#endif

public:
	/** Returns ISMPoolComp subobject **/
	UISMPoolComponent* GetISMPoolComp() const { return ISMPoolComp; }
};



