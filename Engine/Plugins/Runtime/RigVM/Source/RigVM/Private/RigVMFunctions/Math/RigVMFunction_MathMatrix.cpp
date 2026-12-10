// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Math/RigVMFunction_MathMatrix.h"
#include "RigVMFunctions/Math/RigVMFunction_MathTransform.h"
#include "RigVMFunctions/Math/RigVMMathLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_MathMatrix)

FRigVMFunction_MathMatrixFromTransform_Execute()
{
#if WITH_EDITORONLY_DATA
	Result = FRigVMMathLibrary::GetTransformWithNormalizedRotation(ExecuteContext, Transform).ToMatrixWithScale();
#else
	Result = Transform.ToMatrixWithScale();
#endif
}

FRigVMStructUpgradeInfo FRigVMFunction_MathMatrixFromTransform::GetUpgradeInfo() const
{
	FRigVMFunction_MathMatrixFromTransformV2 NewNode;
	NewNode.Value = Transform;

	FRigVMStructUpgradeInfo Info(*this, NewNode);
	Info.AddRemappedPin(TEXT("Transform"), TEXT("Value"));
	return Info;
}

FRigVMFunction_MathMatrixFromTransformV2_Execute()
{
#if WITH_EDITORONLY_DATA
	Result = FRigVMMathLibrary::GetTransformWithNormalizedRotation(ExecuteContext, Value).ToMatrixWithScale();
#else
	Result = Value.ToMatrixWithScale();
#endif
}

FRigVMFunction_MathMatrixToTransform_Execute()
{
	Result.SetFromMatrix(Value);
}

FRigVMFunction_MathMatrixFromVectors_Execute()
{
	Result = FMatrix(X, Y, Z, FVector::ZeroVector);
	Result.SetOrigin(Origin);
}

FRigVMFunction_MathMatrixToVectors_Execute()
{
	X = Value.GetScaledAxis(EAxis::X);
	Y = Value.GetScaledAxis(EAxis::Y);
	Z = Value.GetScaledAxis(EAxis::Z);
	Origin = Value.GetOrigin();
}

FRigVMFunction_MathMatrixMul_Execute()
{
	Result = A * B;
}

FRigVMFunction_MathMatrixInverse_Execute()
{
	Result = Value.Inverse();
}

