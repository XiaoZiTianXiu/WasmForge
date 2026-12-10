// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSchema.h"
#include "ControlRigBlueprintLegacy.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "Rigs/RigHierarchyPose.h"
#include "Rigs/RigPhysics.h"
#include "Curves/CurveFloat.h"
#include "Units/RigUnitContext.h"
#include "Units/Execution/RigUnit_DynamicHierarchy.h"
#include "Units/Modules/RigUnit_ConnectorExecution.h"
#include "Units/Modules/RigUnit_ConnectionCandidates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigSchema)

UControlRigSchema::UControlRigSchema(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetExecuteContextStruct(FControlRigExecuteContext::StaticStruct());
}

bool UControlRigSchema::ShouldUnfoldStruct(URigVMController* InController, const UStruct* InStruct) const
{
	RIGVMSCHEMA_DEFAULT_FUNCTION_BODY
	
	if(!Super::ShouldUnfoldStruct(InController, InStruct))
	{
		return false;
	}
	if (InStruct == TBaseStructure<FQuat>::Get())
	{
		return false;
	}
	if (InStruct == FRuntimeFloatCurve::StaticStruct())
	{
		return false;
	}
	if (InStruct == FRigPose::StaticStruct())
	{
		return false;
	}
	if (InStruct == FRigPhysicsSolverID::StaticStruct())
	{
		return false;
	}
	
	return true;
}

bool UControlRigSchema::SupportsUnitFunction_NoLock(URigVMController* InController, const FRigVMFunction* InUnitFunction, FRigVMRegistryHandle& InRegistry) const
{
	if (InUnitFunction->Struct == FRigUnit_ConnectorExecution::StaticStruct() ||
		InUnitFunction->Struct == FRigUnit_GetCandidates::StaticStruct() ||
		InUnitFunction->Struct == FRigUnit_DiscardMatches::StaticStruct())
	{
		if (InController)
		{
			if (UControlRigBlueprint* Blueprint = Cast<UControlRigBlueprint>(InController->GetOuter()))
			{
				return Blueprint->IsControlRigModule();
			}
		}
	}
	return Super::SupportsUnitFunction_NoLock(InController, InUnitFunction, InRegistry);
}

TOptional<FName> UControlRigSchema::GetVariableNameForPromotedPin(URigVMController* InController, const URigVMPin* InPin) const
{
	// Promoting the resulting item of a spawn node should create a variable carrying the
	// spawned element's name rather than the generic pin name "Item".
	const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(InPin->GetNode());
	const UScriptStruct* UnitStruct = UnitNode ? UnitNode->GetScriptStruct() : nullptr;
	const bool bIsSpawnedElementItemPin = UnitStruct &&
		UnitStruct->IsChildOf(FRigUnit_HierarchyAddElement::StaticStruct()) &&
		!InPin->GetParentPin() &&
		InPin->GetFName() == GET_MEMBER_NAME_CHECKED(FRigUnit_HierarchyAddElement, Item);

	if (bIsSpawnedElementItemPin)
	{
		if (const URigVMPin* NamePin = UnitNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_HierarchyAddElement, Name)))
		{
			// Only a static name describes the spawned element. A linked or bound name pin is
			// evaluated at runtime, so its default value is not trustworthy.
			const bool bNameIsStatic = NamePin->GetSourceLinks().IsEmpty() && !NamePin->IsBoundToVariable();
			const FName SpawnedElementName(*NamePin->GetDefaultValue());
			if (bNameIsStatic && !SpawnedElementName.IsNone())
			{
				return SpawnedElementName;
			}
		}
	}

	return Super::GetVariableNameForPromotedPin(InController, InPin);
}
