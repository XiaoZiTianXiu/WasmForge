// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "AvaTickerActor.generated.h"

class UAvaTickerComponent;

UCLASS(MinimalAPI, DisplayName="Motion Design Ticker Actor")
class AAvaTickerActor : public AActor
{
	GENERATED_BODY()

public:
	AAvaTickerActor();

	UAvaTickerComponent* GetTickerComponent() const
	{
		return TickerComponent;
	}

	//~ Begin AActor
#if WITH_EDITOR
	virtual FString GetDefaultActorLabel() const override;
#endif
	//~ End AActor

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Ticker")
	TObjectPtr<UAvaTickerComponent> TickerComponent;
};
