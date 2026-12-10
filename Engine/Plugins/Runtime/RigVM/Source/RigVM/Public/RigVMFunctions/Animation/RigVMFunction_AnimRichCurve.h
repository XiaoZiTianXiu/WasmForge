// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMFunction_AnimBase.h"
#include "Curves/CurveFloat.h"
#include "RigVMFunction_AnimRichCurve.generated.h"

/**
 * Provides a constant curve to be used for multiple curve evaluations
 */
USTRUCT(meta=(DisplayName="Curve", Keywords="Curve,Profile"))
struct FRigVMFunction_AnimRichCurve : public FRigVMFunction_AnimBase
{
	GENERATED_BODY()
	
	FRigVMFunction_AnimRichCurve()
	{
		Curve = FRuntimeFloatCurve();
		Curve.GetRichCurve()->AddKey(0.f, 0.f);
		Curve.GetRichCurve()->AddKey(1.f, 1.f);
	}

	RIGVM_METHOD()
	RIGVM_API virtual void Execute() override;

	// The pass through animation rich curve
	UPROPERTY(meta=(Input, Output, Constant))
	FRuntimeFloatCurve Curve;
};
