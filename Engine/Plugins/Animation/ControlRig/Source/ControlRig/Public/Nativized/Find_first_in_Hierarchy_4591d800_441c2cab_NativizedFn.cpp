// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Find_first_in_Hierarchy_4591d800_441c2cab_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Find_first_in_Hierarchy_4591d800_441c2cab_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Find_first_in_Hierarchy_4591d800_441c2cab. Safe to call multiple times.
void Find_first_in_Hierarchy_4591d800_441c2cab_Literals::InitializeLiterals()
{
	if (bLiteralsInitialized) return;
	bLiteralsInitialized = true;

	Piston_AimConstraintLocalSpaceOffset_AdvancedSettings.DebugSettings.bEnabled = false;
	Piston_AimConstraintLocalSpaceOffset_AdvancedSettings.DebugSettings.Scale = 10.000000f;
	Piston_AimConstraintLocalSpaceOffset_AdvancedSettings.DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	Piston_AimConstraintLocalSpaceOffset_AdvancedSettings.RotationOrderForFilter = EEulerRotationOrder::XZY;
	Local_Chain_Dynamics_AimBoneMath_2_DebugSettings.bEnabled = false;
	Local_Chain_Dynamics_AimBoneMath_2_DebugSettings.Scale = 10.000000f;
	Local_Chain_Dynamics_AimBoneMath_2_DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	IKThreeBone_v2_AimItem_1_1_1_1_DebugSettings.bEnabled = false;
	IKThreeBone_v2_AimItem_1_1_1_1_DebugSettings.Scale = 10.000000f;
	IKThreeBone_v2_AimItem_1_1_1_1_DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	IKTwoBone_TwoBoneIKSimplePerItem_DebugSettings.bEnabled = false;
	IKTwoBone_TwoBoneIKSimplePerItem_DebugSettings.Scale = 10.000000f;
	IKTwoBone_TwoBoneIKSimplePerItem_DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	AimAt_AimBoneMath_DebugSettings.bEnabled = false;
	AimAt_AimBoneMath_DebugSettings.Scale = 10.000000f;
	AimAt_AimBoneMath_DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Local = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(1.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	IKThreeBone_Return_Pose.Elements.Reset();
	IKThreeBone_Return_Pose.HierarchyTopologyVersion = -1;
	IKThreeBone_Return_Pose.PoseHash = -1;
	Piston_AimConstraintLocalSpaceOffset_1_WorldUp.Target = FVector(0.000000,0.000000,1.000000);
	Piston_AimConstraintLocalSpaceOffset_1_WorldUp.Kind = EControlRigVectorKind::Location;
	Piston_AimConstraintLocalSpaceOffset_1_WorldUp.Space.Type = ERigElementType::None;
	Piston_AimConstraintLocalSpaceOffset_1_WorldUp.Space.Name = TEXT("");
	Color_Module_Controls_Get_Module_Metadata_4_1_Default = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_Rotate_Vector_Vector = FVector(0.000000,0.000000,1.000000);
	DrawSlopeRectangle_MathVectorAdd_1_1_B = FVector(0.000000,25.000000,-50.000000);
	DrawSlopeRectangle_MathVectorAdd_2_B = FVector(0.000000,25.000000,50.000000);
	Piston_GetTransform_2_Item.Type = ERigElementType::Bone;
	Piston_GetTransform_2_Item.Name = TEXT("");
	DrawItems_DebugTransformMutableItemSpace_Color = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
	AimAt_DebugLineItemSpace_1_Color = FLinearColor(0.100000f,0.100000f,1.000000f,0.100000f);
	Piston_AimConstraintLocalSpaceOffset_Parents.SetNum(1);
	LocalVariableDefault__GetTransforms_rotArray.SetNum(1);
	LocalVariableDefault__GetTransforms_rotArray[0] = FQuat(0.000000,0.000000,0.000000,1.000000);
	LocalVariableDefault__Control_Stack_at_Position_the_null.Type = ERigElementType::None;
	LocalVariableDefault__Control_Stack_at_Position_the_null.Name = TEXT("");
	LocalVariableDefault__GetLengthOfChain_currentElement.Type = ERigElementType::None;
	LocalVariableDefault__GetLengthOfChain_currentElement.Name = TEXT("");
	AimAt_DebugLineItemSpace_Color = FLinearColor(0.500000f,0.500000f,0.000000f,1.000000f);
	Control_Stack_at_Position_SpawnControl_Parent.Type = ERigElementType::Bone;
	Control_Stack_at_Position_SpawnControl_Parent.Name = TEXT("");
	LocalVariableDefault__GetTransforms_transformArray.SetNum(1);
	LocalVariableDefault__Find_first_in_Hierarchy_found_item.Type = ERigElementType::None;
	LocalVariableDefault__Find_first_in_Hierarchy_found_item.Name = TEXT("");
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	LocalVariableDefault__GetTransforms_posArray.SetNum(1);
	LocalVariableDefault__GetTransforms_posArray[0] = FVector(0.000000,0.000000,0.000000);
	ReparentControls_SwitchParent_1_Parent.Type = ERigElementType::Control;
	ReparentControls_SwitchParent_1_Parent.Name = TEXT("");
	IKTwoBone_DebugLineItemSpace_Color = FLinearColor(0.200000f,0.200000f,0.200000f,1.000000f);
	LocalVariableDefault__FindClosestBone_closestBone.Type = ERigElementType::None;
	LocalVariableDefault__FindClosestBone_closestBone.Name = TEXT("");
	Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Color = FLinearColor(1.000000f,1.000000f,0.000000f,1.000000f);
	DrawSlopeRectangle_DebugLineItemSpace_Color = FLinearColor(1.000000f,0.000000f,1.000000f,1.000000f);
	TwistBones_RotationConstraint_Parents.SetNum(2);
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Name = TEXT("Color left");
	Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Name = TEXT("Orig Parent");
	Add_Null_Above_Replace_New = NAME_None;
	Color_Module_Controls_Get_Module_Metadata_4_1_Name = TEXT("Mirror Axis");
	Control_Stack_at_Position_Concat_2_B = TEXT("_sec");
	Control_Stack_at_Position_Concat_1_1_B = TEXT("_ctrl_null");
	Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Name = TEXT("Null");
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Name = TEXT("Color Center");
	Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Name = TEXT("Secondary");
	Create_Bone_Chain_Concat_Concat_B = TEXT("_");
	Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Name = TEXT("Bottom Null");
	Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Name = TEXT("Item");
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Name = TEXT("Color Right");
	Control_Stack_at_Position_SetMetadataTag_Tag = TEXT("Controls");
	Create_Bone_Chain_Concat_1_Concat_3_B = NAME_None;
	Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Name = TEXT("ChainDynamics:Current");
	Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Name = TEXT("ChainDynamics:Blend");
	AimAt_DebugLineItemSpace_DebugDrawSettings.DepthPriority = SDPG_Foreground;
	AimAt_DebugLineItemSpace_DebugDrawSettings.Lifetime = -1.000000f;
	ChainDynamics_CCDIKItemArray_MaxIterations = 10;
	Piston_DebugTransformMutableItemSpace_1_Scale = 5.000000f;
	TwistBones_MathIntSub_B = 1;
	LocalVariable__FunctionLibrary___FindClosestBone_VariableNode_1_Value = 1000000000.000000f;
	LocalVariable__FunctionLibrary___ColorizeControls_VariableNode_1_Value = -1.000000f;
	ChainDynamics_CCDIKItemArray_BaseRotationLimit = 30.000000f;
	TwistBones_DebugTransformMutableItemSpace_Scale = 10.000000f;
	AimAt_DebugLineItemSpace_Thickness = 0.500000f;
	IKThreeBone_IKTwoBone_1_Stretch_Start_Ratio = 0.750000f;
	TwistBones_MathFloatAdd_B = 2.000000f;
	IKThreeBone_IKTwoBone_1_Line_Thickness = 0.250000f;
	SnapTransform_SetTransform_Weight = 1.000000f;
	DrawSlopeRectangle_DebugLineItemSpace_Thickness = 1.500000f;
	ColorizeControls_MathFloatIsNearlyZero_Tolerance = 0.001000f;
	ComputePoleVector_DebugTransformMutableItemSpace_Scale = 20.000000f;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Index = -1;
	Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_B = 3;
	Create_Bone_Chain_RigVMFunction_StringPadInteger_Digits = 2;
	Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_Scale = 15.000000f;
	Piston_AimConstraintLocalSpaceOffset_Filter.bX = true;
	Piston_AimConstraintLocalSpaceOffset_Filter.bY = true;
	Piston_AimConstraintLocalSpaceOffset_Filter.bZ = true;
	FKChain_ParentConstraint_AdvancedSettings.InterpolationType = EConstraintInterpType::Average;
	FKChain_ParentConstraint_AdvancedSettings.RotationOrderForFilter = EEulerRotationOrder::XZY;
	TwistBones_RotationConstraint_AdvancedSettings.InterpolationType = EConstraintInterpType::Shortest;
	TwistBones_RotationConstraint_AdvancedSettings.RotationOrderForFilter = EEulerRotationOrder::ZYX;
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace = ERigMetaDataNameSpace::Root;
	ReparentControls_SwitchParent_1_Mode = ERigSwitchParentMode::DefaultParent;
	AimAt_GetTransform_bInitial = false;
	IKTwoBone_TwoBoneIKSimplePerItem_PoleVectorKind = EControlRigVectorKind::Direction;
	Add_Jiggle_RigUnit_SetTransform_bInitial = false;
	DrawItems_DebugTransformMutableItemSpace_Mode = ERigUnitDebugTransformMode::Axes;
	AimAt_GetTransform_Space = ERigVMTransformSpace::GlobalSpace;
	DrawSlopeRectangle_DebugTransformMutableItemSpace_Mode = ERigUnitDebugTransformMode::Box;
	Get_Controls_CollectionNameSearchArray_TypeToSearch = ERigElementType::Control;
	DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial = false;
	Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace = ERigMetaDataNameSpace::Self;
	Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Mode = ERigUnitDebugTransformMode::Point;
	ComputePoleVector_MathQuaternionToEuler_RotationOrder = EEulerRotationOrder::XYZ;
	Control_Stack_at_Position_SpawnControl_OffsetSpace = ERigVMTransformSpace::LocalSpace;
	ReparentControls_SwitchParent_3_Mode = ERigSwitchParentMode::ParentItem;
	Get_BBox_of_Skeleton_CollectionNameSearchArray_1_TypeToSearch = ERigElementType::Bone;
}

// Initializes work memory defaults for Find_first_in_Hierarchy_4591d800_441c2cab. Safe to call multiple times.
void FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element.Type = ERigElementType::None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element.Name = TEXT("");
	Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedChild.SetNum(1);
	Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedParents.SetNum(1);
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element.Type = ERigElementType::None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element.Name = TEXT("");
	Find_first_in_Hierarchy_Contains_2_Name = NAME_None;
	Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element = NAME_None;
	Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element = NAME_None;
	Find_first_in_Hierarchy_Contains_Name = NAME_None;
	Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result = false;
	Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result = false;
	Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result = false;
	Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result = false;
	LocalVariable__Find_first_in_Hierarchy_found = false;
	LocalVariable__Find_first_in_Hierarchy_bad_name = false;
	Find_first_in_Hierarchy_Contains_2_Result = false;
	Find_first_in_Hierarchy_Contains_1_Result = false;
	Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result = false;
	Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result = false;
	Find_first_in_Hierarchy_Contains_Result = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(153);
}

void FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_CollectionChildrenArray_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_HierarchyGetParentsItemArray_Parents);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedParents);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Find_first_in_Hierarchy_found);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Find_first_in_Hierarchy_bad_name);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_Result);
}

const FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Find first in Hierarchy
FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_Execute()
{ 
	namespace Literals = Find_first_in_Hierarchy_4591d800_441c2cab_Literals;

	Literals::InitializeLiterals();
	Work.Initialize();

	check(ExecuteContext.GetExtendedExecuteContext());
	FRigVMExtendedExecuteContext& ExtendedExecuteContext = *ExecuteContext.GetExtendedExecuteContext();
	// Copy the caller's slice state so GetOperandSlice works correctly inside this function.
	if (ExtendedExecuteContext.Frame)
	{
		Work.Frame.Slices = ExtendedExecuteContext.Frame->Slices;

		// Only the caller knows how wide the instruction index space BeginLoopSlice keys these by.
		// Grown rather than reset: offsets must keep advancing or a repeat call reuses slice indices.
		if (Work.Frame.SliceOffsetsPerInstruction.Num() < ExtendedExecuteContext.Frame->SliceOffsetsPerInstruction.Num())
		{
			Work.Frame.SliceOffsetsPerInstruction.SetNumZeroed(ExtendedExecuteContext.Frame->SliceOffsetsPerInstruction.Num());
		}
	}
	TGuardValue<FRigVMExecuteCallFrame*> FrameGuard(ExtendedExecuteContext.Frame, &Work.Frame);
	TGuardValue<int32> InstructionIndexGuard(ExecuteContext.InstructionIndex, ExecuteContext.InstructionIndex);

	// Declared up front: a block may call another that is only assigned further down.
	TFunction<ERigVMExecuteResult()> RunBlock_0132_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0133_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0135_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0137_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0139_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0140_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0142_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0144_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0145_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0147_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0149_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0151_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0152_False;
	RunBlock_0132_True = [&]() -> ERigVMExecuteResult { 
		URigVMNativized::Copy(Literals::DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_bad_name);
		FRigUnit_CollectionChildrenArray::StaticExecute(ExecuteContext, Item, Literals::ColorizeControls_GetTransform_2_bInitial, Literals::ColorizeControls_GetTransform_2_bInitial, Literals::ColorizeControls_GetTransform_2_bInitial, Type_to_Search, Work.Find_first_in_Hierarchy_CollectionChildrenArray_Items);
		Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
				static const FName DispatchName_738(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_738 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_738);
				if (!ensureMsgf(DispatchFn_738 && DispatchFn_738->Factory && DispatchFn_738->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_738_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_738_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_738_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_738_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_738_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_738_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_738;
				MemoryHandles_738.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_CollectionChildrenArray_Items), Invoke_RigVMDispatch_ArrayIterator_000_Array_738_Prop, nullptr));
				MemoryHandles_738.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_738_Prop, nullptr));
				MemoryHandles_738.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_738_Prop, nullptr));
				MemoryHandles_738.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_738_Prop, nullptr));
				MemoryHandles_738.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_738_Prop, nullptr));
				MemoryHandles_738.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_738_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_738;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_738(ExtendedExecuteContext.Factory, DispatchFn_738->Factory);
				(*DispatchFn_738->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_738, Predicates_738);
			}
			if(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0135_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0133_False = [&]() -> ERigVMExecuteResult { 
		FRigUnit_HierarchyGetParentsItemArray::StaticExecute(ExecuteContext, Item, Literals::ColorizeControls_GetTransform_2_bInitial, Literals::DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial, Literals::ColorizeControls_GetTransform_2_bInitial, Work.Find_first_in_Hierarchy_HierarchyGetParentsItemArray_Parents, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedChild), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedParents));
		Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
				static const FName DispatchName_780(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_780 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_780);
				if (!ensureMsgf(DispatchFn_780 && DispatchFn_780->Factory && DispatchFn_780->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_780_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_780_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_780_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_780_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_780_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_780_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_780;
				MemoryHandles_780.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_HierarchyGetParentsItemArray_Parents), Invoke_RigVMDispatch_ArrayIterator_000_Array_780_Prop, nullptr));
				MemoryHandles_780.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_780_Prop, nullptr));
				MemoryHandles_780.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_780_Prop, nullptr));
				MemoryHandles_780.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_780_Prop, nullptr));
				MemoryHandles_780.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_780_Prop, nullptr));
				MemoryHandles_780.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_780_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_780;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_780(ExtendedExecuteContext.Factory, DispatchFn_780->Factory);
				(*DispatchFn_780->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_780, Predicates_780);
			}
			if(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0147_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0135_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Count, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Index);
		URigVMNativized::Copy(Literals::DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_bad_name);
		Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_002
				static const FName DispatchName_743(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_743 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_743);
				if (!ensureMsgf(DispatchFn_743 && DispatchFn_743->Factory && DispatchFn_743->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Array_743_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Element_743_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Index_743_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Count_743_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Ratio_743_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun_743_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_743;
				MemoryHandles_743.Add(FRigVMMemoryHandle((uint8*)&(Ignore), Invoke_RigVMDispatch_ArrayIterator_002_Array_743_Prop, nullptr));
				MemoryHandles_743.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element), Invoke_RigVMDispatch_ArrayIterator_002_Element_743_Prop, nullptr));
				MemoryHandles_743.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Index), Invoke_RigVMDispatch_ArrayIterator_002_Index_743_Prop, nullptr));
				MemoryHandles_743.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Count), Invoke_RigVMDispatch_ArrayIterator_002_Count_743_Prop, nullptr));
				MemoryHandles_743.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Ratio), Invoke_RigVMDispatch_ArrayIterator_002_Ratio_743_Prop, nullptr));
				MemoryHandles_743.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun_743_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_743;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_743(ExtendedExecuteContext.Factory, DispatchFn_743->Factory);
				(*DispatchFn_743->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_743, Predicates_743);
			}
			if(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0137_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_002
				static const FName DispatchName_757(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_757 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_757);
				if (!ensureMsgf(DispatchFn_757 && DispatchFn_757->Factory && DispatchFn_757->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Array_757_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Element_757_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Index_757_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Count_757_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Ratio_757_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun_757_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_757;
				MemoryHandles_757.Add(FRigVMMemoryHandle((uint8*)&(Search_for), Invoke_RigVMDispatch_ArrayIterator_002_Array_757_Prop, nullptr));
				MemoryHandles_757.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element), Invoke_RigVMDispatch_ArrayIterator_002_Element_757_Prop, nullptr));
				MemoryHandles_757.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Index), Invoke_RigVMDispatch_ArrayIterator_002_Index_757_Prop, nullptr));
				MemoryHandles_757.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Count), Invoke_RigVMDispatch_ArrayIterator_002_Count_757_Prop, nullptr));
				MemoryHandles_757.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_002_Ratio_757_Prop, nullptr));
				MemoryHandles_757.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun_757_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_757;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_757(ExtendedExecuteContext.Factory, DispatchFn_757->Factory);
				(*DispatchFn_757->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_757, Predicates_757);
			}
			if(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0142_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0137_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Count, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Index);
		URigVMNativized::Copy(Resolve_PropertyPath_FRigElementKey_Name(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element), Work.Find_first_in_Hierarchy_Contains_2_Name);
		FRigVMFunction_Contains::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_Contains_2_Name, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element, Work.Find_first_in_Hierarchy_Contains_2_Result);
		Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_Contains_2_Result, Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun);
			if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0139_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0140_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0139_True = [&]() -> ERigVMExecuteResult { 
		URigVMNativized::Copy(Literals::ColorizeControls_GetTransform_2_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_bad_name);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0140_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0142_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Count, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Index);
		URigVMNativized::Copy(Resolve_PropertyPath_FRigElementKey_Name(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element), Work.Find_first_in_Hierarchy_Contains_2_Name);
		FRigVMFunction_Contains::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_Contains_2_Name, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element, Work.Find_first_in_Hierarchy_Contains_1_Result);
		FRigVMFunction_MathBoolNot::StaticExecute(ExecuteContext, Work.LocalVariable__Find_first_in_Hierarchy_found, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result);
		FRigVMFunction_MathBoolAnd::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_Contains_1_Result, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result);
		FRigVMFunction_MathBoolNot::StaticExecute(ExecuteContext, Work.LocalVariable__Find_first_in_Hierarchy_bad_name, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result);
		FRigVMFunction_MathBoolAnd::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result);
		Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result, Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun);
			if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0144_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0145_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0144_True = [&]() -> ERigVMExecuteResult { 
		URigVMNativized::Copy(Literals::ColorizeControls_GetTransform_2_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_found);
		URigVMNativized::Copy(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element, Item_Found);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0145_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0147_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Count, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Index);
		Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_002
				static const FName DispatchName_784(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_784 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_784);
				if (!ensureMsgf(DispatchFn_784 && DispatchFn_784->Factory && DispatchFn_784->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Array_784_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Element_784_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Index_784_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Count_784_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_Ratio_784_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun_784_Prop = FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_784;
				MemoryHandles_784.Add(FRigVMMemoryHandle((uint8*)&(Search_for), Invoke_RigVMDispatch_ArrayIterator_002_Array_784_Prop, nullptr));
				MemoryHandles_784.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element), Invoke_RigVMDispatch_ArrayIterator_002_Element_784_Prop, nullptr));
				MemoryHandles_784.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Index), Invoke_RigVMDispatch_ArrayIterator_002_Index_784_Prop, nullptr));
				MemoryHandles_784.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Count), Invoke_RigVMDispatch_ArrayIterator_002_Count_784_Prop, nullptr));
				MemoryHandles_784.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio), Invoke_RigVMDispatch_ArrayIterator_002_Ratio_784_Prop, nullptr));
				MemoryHandles_784.Add(FRigVMMemoryHandle((uint8*)&(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun_784_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_784;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_784(ExtendedExecuteContext.Factory, DispatchFn_784->Factory);
				(*DispatchFn_784->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_784, Predicates_784);
			}
			if(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0149_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0149_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Count, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);
		URigVMNativized::Copy(Resolve_PropertyPath_FRigElementKey_Name(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element), Work.Find_first_in_Hierarchy_Contains_Name);
		FRigVMFunction_Contains::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_Contains_Name, Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element, Work.Find_first_in_Hierarchy_Contains_Result);
		FRigVMFunction_MathBoolNot::StaticExecute(ExecuteContext, Work.LocalVariable__Find_first_in_Hierarchy_found, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result);
		FRigVMFunction_MathBoolAnd::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_Contains_Result, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result);
		Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
		while(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Work.Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result, Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun);
			if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0151_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0152_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0151_True = [&]() -> ERigVMExecuteResult { 
		URigVMNativized::Copy(Literals::ColorizeControls_GetTransform_2_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_found);
		URigVMNativized::Copy(Work.Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element, Item_Found);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0152_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	URigVMNativized::Copy(Literals::AimAt_GetTransform_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_found);
	URigVMNativized::Copy(Literals::LocalVariableDefault__Find_first_in_Hierarchy_found_item, Item_Found);
	URigVMNativized::Copy(Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_bad_name);
	URigVMNativized::Copy(Literals::DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial, Work.LocalVariable__Find_first_in_Hierarchy_found);
	Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	while(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Children, Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun);
	if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun == FLazyName(TEXT("True")))
	{
		if (RunBlock_0132_True() != ERigVMExecuteResult::Succeeded) return;
	}
	if(Work.Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun == FLazyName(TEXT("False")))
	{
		if (RunBlock_0133_False() != ERigVMExecuteResult::Succeeded) return;
	}
	}
}
