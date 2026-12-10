// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Units/Execution/RigUnit_Physics.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_Physics)

FRigUnit_HierarchyAddPhysicsSolver_Execute()
{
	UE_CONTROLRIG_RIGUNIT_REPORT_ERROR(TEXT("This node has been deprecated."));
}

FRigVMStructUpgradeInfo FRigUnit_HierarchyAddPhysicsSolver::GetUpgradeInfo() const
{
	// nothing to upgrade to.
	return FRigVMStructUpgradeInfo();
}

FRigUnit_HierarchyAddPhysicsJoint_Execute()
{
	UE_CONTROLRIG_RIGUNIT_REPORT_ERROR(TEXT("This node has been deprecated."));
}

FRigVMStructUpgradeInfo FRigUnit_HierarchyAddPhysicsJoint::GetUpgradeInfo() const
{
	// nothing to upgrade to.
	return FRigVMStructUpgradeInfo();
}
