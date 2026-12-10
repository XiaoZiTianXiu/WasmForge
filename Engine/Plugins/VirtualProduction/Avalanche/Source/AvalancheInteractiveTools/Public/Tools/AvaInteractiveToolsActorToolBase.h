// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/AvaInteractiveToolsToolBase.h"
#include "Templates/SubclassOf.h"
#include "AvaInteractiveToolsActorToolBase.generated.h"

UCLASS(Abstract)
class AVALANCHEINTERACTIVETOOLS_API UAvaInteractiveToolsActorToolBase : public UAvaInteractiveToolsToolBase
{
	GENERATED_BODY()

	friend class UAvaInteractiveToolsActorToolBuilder;

protected:
	UPROPERTY()
	TSubclassOf<AActor> ActorClass = nullptr;

	//~ Begin UAvaInteractiveToolsToolBase
	virtual bool OnBegin() override;
	virtual void DefaultAction() override;
	virtual bool UseIdentityLocation() const override { return bPerformingDefaultAction; }
	virtual bool UseIdentityRotation() const override;
	//~ End UAvaInteractiveToolsToolBase

	FAvaInteractiveToolsToolParameters CreateDefaultToolParameters() const;
};
