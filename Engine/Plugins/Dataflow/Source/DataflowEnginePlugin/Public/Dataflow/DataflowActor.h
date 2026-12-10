// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "Dataflow/DataflowComponent.h"

#include "DataflowActor.generated.h"

#define UE_API DATAFLOWENGINEPLUGIN_API


UCLASS(MinimalAPI)
class ADataflowActor : public AActor
{
	GENERATED_UCLASS_BODY()

public:

	/* DataflowComponent */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = Destruction, meta = (ExposeFunctionCategories = "Components|Dataflow", AllowPrivateAccess = "true"))
	TObjectPtr<UDataflowComponent> DataflowComponent;
	UDataflowComponent* GetDataflowComponent() const { return DataflowComponent; }


#if WITH_EDITOR
	UE_API virtual bool GetReferencedContentObjects(TArray<UObject*>& Objects) const override;
#endif
};

#undef UE_API
