// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Simulation/CRSimPointForce.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CRSimPointForce)

FVector FCRSimPointForce::Calculate(const FRigVMSimPoint& InPoint, float InDeltaTime) const
{
	FVector Force = FVector::ZeroVector;
	if(InPoint.Mass > SMALL_NUMBER)
	{
		switch(ForceType)
		{
			case ECRSimPointForceType::Direction:
			{
				if(bNormalize)
				{
					Force = Vector.GetSafeNormal();
				}
				else
				{
					Force = Vector;
				}
				Force = Force * Coefficient;
				break;
			}
		}
	}
	return Force;
}

