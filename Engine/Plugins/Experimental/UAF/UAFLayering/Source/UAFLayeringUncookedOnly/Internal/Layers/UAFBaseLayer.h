// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFLayer.h"
#include "UAFBaseLayer.generated.h"

// The editor representation of a base layer in a layer stack
UCLASS(editinlinenew, meta =(Hidden))
class UAFLAYERINGUNCOOKEDONLY_API UUAFBaseLayer : public UUAFLayer
{
	GENERATED_BODY()

public:
	UUAFBaseLayer();
	virtual TSharedRef<SWidget> CreateLayerWidget(TWeakPtr<const UE::UAF::Layering::SLayerStack> WeakLayerStackWidget) override;
};


