// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RCSignatureControllerAction.h"
#include "RCSignatureControllerBindAction.generated.h"

USTRUCT(DisplayName="Controller Bind Action")
struct FRCSignatureControllerBindAction : public FRCSignatureControllerAction
{
	GENERATED_BODY()

	//~ Begin FRCSignatureAction
	virtual bool IsSupported(const FRCSignatureField& InField) const override;
	//~ End FRCSignatureAction

	//~ Begin FRCSignatureControllerAction
	virtual bool IsControllerCompatible(const FRCSignatureActionContext& InContext, URCController* InController) const override;
	virtual bool MakeControllerDesc(const FRCSignatureActionContext& InContext, FPropertyBagPropertyDesc& OutDesc) const override;
	virtual void OnControllerCreated(const FRCSignatureActionContext& InContext, URCController* InController) const override;
	virtual bool ExecuteControllerAction(const FRCSignatureActionContext& InContext, URCController* InController) const override;
	//~ End FRCSignatureControllerAction
};
