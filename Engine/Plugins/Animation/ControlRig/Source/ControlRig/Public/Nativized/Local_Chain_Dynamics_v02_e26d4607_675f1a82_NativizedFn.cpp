// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Local_Chain_Dynamics_v02_e26d4607_675f1a82_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Local_Chain_Dynamics_v02_e26d4607_675f1a82_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Local_Chain_Dynamics_v02_e26d4607_675f1a82. Safe to call multiple times.
void Local_Chain_Dynamics_v02_e26d4607_675f1a82_Literals::InitializeLiterals()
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

// Initializes work memory defaults for Local_Chain_Dynamics_v02_e26d4607_675f1a82. Safe to call multiple times.
void FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(1.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO.Axis = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO.Kind = EControlRigVectorKind::Location;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO.Axis = FVector(0.000000,0.000000,1.000000);
	Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO.Kind = EControlRigVectorKind::Direction;
	Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Axis = FVector(0.000000,0.000000,1.000000);
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Kind = EControlRigVectorKind::Direction;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO.Axis = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO.Kind = EControlRigVectorKind::Location;
	Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Scale = FVector(1.000000,1.000000,1.000000);
	Local_Chain_Dynamics_v02_Set_Transform_1_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_GetTransform_1_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_bIsInitialized.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_bIsInitialized[0] = false;
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SimulatedResult.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SimulatedResult[0] = FVector(0.000000,0.000000,0.000000);
	Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult[0] = FQuat(0.000000,0.000000,0.000000,1.000000);
	Local_Chain_Dynamics_v02_Set_Transform_2_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element.Name = TEXT("");
	Local_Chain_Dynamics_v02_AimBoneMath_2_SecondaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element.Name = TEXT("");
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element.Name = TEXT("");
	Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element.Name = TEXT("");
	Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element.Name = TEXT("");
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SpringState.SetNum(1);
	Local_Chain_Dynamics_v02_AimBoneMath_2_bIsInitialized.SetNum(1);
	Local_Chain_Dynamics_v02_AimBoneMath_2_bIsInitialized[0] = false;
	Local_Chain_Dynamics_v02_AimBoneMath_2_PrimaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element.Name = TEXT("");
	Local_Chain_Dynamics_v02_GetTransform_6_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState.SetNum(1);
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping = 1.000000f;
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength = 4.000000f;
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Strength = 2.000000f;
	Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_CriticalDamping = 0.500000f;
	Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_T = 1.000000f;
	Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result = false;
	Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition = false;
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result = false;
	Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(233);
}

void FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_At_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_GetTransform_6_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_At_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_AimBoneMath_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Global);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Rotation);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Rotate_Vector_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Translation);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Rotate_Vector_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Rotate_Vector_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Scale);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Velocity);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Set_Transform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SimulatedResult);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Set_Transform_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_AimBoneMath_2_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Local_Chain_Dynamics_v02_Blend_Values);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SpringState);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_AimBoneMath_2_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_AimBoneMath_2_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_GetTransform_6_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Interpolate_2_T);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Multiply_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_At_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Interpolate_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Subtract_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Add_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Add_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Add_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_T);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Add_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Subtract_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Strength);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_CriticalDamping);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_T);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition);
}

const FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Local Chain Dynamics v02
FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_Execute()
{ 
	namespace Literals = Local_Chain_Dynamics_v02_e26d4607_675f1a82_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0223_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0225_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0226_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0227_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0229_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0232_False;
	RunBlock_0223_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		// {"BlockIndex":225,"LazyValueName":"True_1225_1","NativeType":"FTransform","Operand":{"Direction":"Input","NativeType":"FTransform","Property":1157,"Type":"Work"}}
		static const FProperty* Lazy_True_1225_1_Property = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties, True_1225_1));
		TRigVMNativizedLazyValue<FTransform> Lazy_True_1225_1(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Global, Lazy_True_1225_1_Property, 225, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0225_True();
		});
		// {"BlockIndex":226,"LazyValueName":"False_1225_2","NativeType":"FTransform","Operand":{"Direction":"Input","NativeType":"FTransform","Property":1160,"Type":"Work"}}
		static const FProperty* Lazy_False_1225_2_Property = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties, False_1225_2));
		TRigVMNativizedLazyValue<FTransform> Lazy_False_1225_2(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_Transform, Lazy_False_1225_2_Property, 226, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0226_False();
		});
		ExtendedExecuteContext.BeginLoopSlice(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_GetTransform_6_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_GetTransform_6_CachedIndex));
		URigVMNativized::Copy(Primary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_018
			static const FName DispatchName_1210(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
			const FRigVMFunction* DispatchFn_1210 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1210);
			if (!ensureMsgf(DispatchFn_1210 && DispatchFn_1210->Factory && DispatchFn_1210->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Array_1210_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Num_1210_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_1210;
			MemoryHandles_1210.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetNum_018_Array_1210_Prop, nullptr));
			MemoryHandles_1210.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_018_Num_1210_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1210;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1210(ExtendedExecuteContext.Factory, DispatchFn_1210->Factory);
			(*DispatchFn_1210->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1210, Predicates_1210);
		}
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Subtract_1_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
			static const FName DispatchName_1212(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_1212 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1212);
			if (!ensureMsgf(DispatchFn_1212 && DispatchFn_1212->Factory && DispatchFn_1212->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_1212_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_1212_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_1212_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1212;
			MemoryHandles_1212.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index), Invoke_RigVMDispatch_CoreEquals_008_A_1212_Prop, nullptr));
			MemoryHandles_1212.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Subtract_1_1_Result), Invoke_RigVMDispatch_CoreEquals_008_B_1212_Prop, nullptr));
			MemoryHandles_1212.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_1212_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1212;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1212(ExtendedExecuteContext.Factory, DispatchFn_1212->Factory);
			(*DispatchFn_1212->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1212, Predicates_1212);
		}
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition);
		// Jump Forward: Nothing to do here
		{ // Dispatch: Invoke_RigVMDispatch_If_013
			static const FName DispatchName_1225(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FTransform,False:FTransform,Result:FTransform"));
			const FRigVMFunction* DispatchFn_1225 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1225);
			if (!ensureMsgf(DispatchFn_1225 && DispatchFn_1225->Factory && DispatchFn_1225->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FTransform,False:FTransform,Result:FTransform' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_If_013_Condition_1225_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_If_013_Condition));
			static const FProperty* Invoke_RigVMDispatch_If_013_Result_1225_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_If_013_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_1225;
			MemoryHandles_1225.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition), Invoke_RigVMDispatch_If_013_Condition_1225_Prop, nullptr));
			MemoryHandles_1225.Add(Lazy_True_1225_1.GetMemoryHandle());
			MemoryHandles_1225.Add(Lazy_False_1225_2.GetMemoryHandle());
			MemoryHandles_1225.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Invoke_RigVMDispatch_If_013_Result_1225_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1225;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1225(ExtendedExecuteContext.Factory, DispatchFn_1225->Factory);
			(*DispatchFn_1225->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1225, Predicates_1225);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Secondary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_v02_GetTransform_6_Transform), Work.Local_Chain_Dynamics_v02_Rotate_Vector_Transform);
		FRigVMFunction_MathQuaternionRotateVector::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Rotate_Vector_Transform, Secondary_Axis, Work.Local_Chain_Dynamics_v02_Rotate_Vector_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Rotate_Vector_Result, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO));
		FRigUnit_AimBoneMath::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_GetTransform_6_Transform, Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO, Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO, Literals::SnapTransform_SetTransform_Weight, Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Result, Literals::Local_Chain_Dynamics_AimBoneMath_2_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_AimBoneMath_2_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_AimBoneMath_2_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_AimBoneMath_2_bIsInitialized));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_024
			static const FName DispatchName_1235(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32"));
			const FRigVMFunction* DispatchFn_1235 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1235);
			if (!ensureMsgf(DispatchFn_1235 && DispatchFn_1235->Factory && DispatchFn_1235->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_024_Array_1235_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_024_Element_1235_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_024_Index_1235_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1235;
			MemoryHandles_1235.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms), Invoke_RigVMDispatch_ArrayAdd_024_Array_1235_Prop, nullptr));
			MemoryHandles_1235.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_AimBoneMath_2_Result), Invoke_RigVMDispatch_ArrayAdd_024_Element_1235_Prop, nullptr));
			MemoryHandles_1235.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Add_Index), Invoke_RigVMDispatch_ArrayAdd_024_Index_1235_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1235;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1235(ExtendedExecuteContext.Factory, DispatchFn_1235->Factory);
			(*DispatchFn_1235->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1235, Predicates_1235);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0225_True = [&]() -> ERigVMExecuteResult { 
		URigVMNativized::Copy(Primary_Axis, Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Primary_Axis), Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Primary_Axis), Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Primary_Axis), Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_1219(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_1219 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1219);
			if (!ensureMsgf(DispatchFn_1219 && DispatchFn_1219->Factory && DispatchFn_1219->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1219_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1219_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1219_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1219;
			MemoryHandles_1219.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1219_Prop, nullptr));
			MemoryHandles_1219.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1219_Prop, nullptr));
			MemoryHandles_1219.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1219_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1219;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1219(ExtendedExecuteContext.Factory, DispatchFn_1219->Factory);
			(*DispatchFn_1219->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1219, Predicates_1219);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_CachedIndex));
		FRigVMFunction_MathTransformMakeAbsolute::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_Transform, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Global);
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0226_False = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_MathIntAdd::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Add_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_1223(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_1223 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1223);
			if (!ensureMsgf(DispatchFn_1223 && DispatchFn_1223->Factory && DispatchFn_1223->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1223_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1223_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1223_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1223;
			MemoryHandles_1223.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1223_Prop, nullptr));
			MemoryHandles_1223.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Add_1_Result), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1223_Prop, nullptr));
			MemoryHandles_1223.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1223_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1223;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1223(ExtendedExecuteContext.Factory, DispatchFn_1223->Factory);
			(*DispatchFn_1223->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1223, Predicates_1223);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_CachedIndex));
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0227_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_004
			static const FName DispatchName_1242(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FTransform>,Index:int32,Element:FTransform"));
			const FRigVMFunction* DispatchFn_1242 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1242);
			if (!ensureMsgf(DispatchFn_1242 && DispatchFn_1242->Factory && DispatchFn_1242->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FTransform>,Index:int32,Element:FTransform' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array_1242_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index_1242_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element_1242_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1242;
			MemoryHandles_1242.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms), Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array_1242_Prop, nullptr));
			MemoryHandles_1242.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index_1242_Prop, nullptr));
			MemoryHandles_1242.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_At_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element_1242_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1242;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1242(ExtendedExecuteContext.Factory, DispatchFn_1242->Factory);
			(*DispatchFn_1242->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1242, Predicates_1242);
		}
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_At_Element, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Set_Transform_2_CachedIndex));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio, Work.Local_Chain_Dynamics_v02_Interpolate_2_T);
		FRigVMFunction_MathDoubleLerp::StaticExecute(ExecuteContext, Blend_Start, Blend_End, Work.Local_Chain_Dynamics_v02_Interpolate_2_T, Work.Local_Chain_Dynamics_v02_Interpolate_2_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_028
			static const FName DispatchName_1246(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<double>,Element:double,Index:int32"));
			const FRigVMFunction* DispatchFn_1246 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1246);
			if (!ensureMsgf(DispatchFn_1246 && DispatchFn_1246->Factory && DispatchFn_1246->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<double>,Element:double,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_028_Array_1246_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_028_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_028_Element_1246_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_028_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_028_Index_1246_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_028_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1246;
			MemoryHandles_1246.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Blend_Values), Invoke_RigVMDispatch_ArrayAdd_028_Array_1246_Prop, nullptr));
			MemoryHandles_1246.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Interpolate_2_Result), Invoke_RigVMDispatch_ArrayAdd_028_Element_1246_Prop, nullptr));
			MemoryHandles_1246.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Add_1_Index), Invoke_RigVMDispatch_ArrayAdd_028_Index_1246_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1246;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1246(ExtendedExecuteContext.Factory, DispatchFn_1246->Factory);
			(*DispatchFn_1246->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1246, Predicates_1246);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0229_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		// {"BlockIndex":231,"LazyValueName":"True_1274_1","NativeType":"int32","Operand":{"Direction":"Input","NativeType":"int32","Property":1183,"Type":"Work"}}
		static const FProperty* Lazy_True_1274_1_Property = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties, True_1274_1));
		TRigVMNativizedLazyValue<int32> Lazy_True_1274_1(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index, Lazy_True_1274_1_Property);
		// {"BlockIndex":232,"LazyValueName":"False_1274_2","NativeType":"int32","Operand":{"Direction":"Input","NativeType":"int32","Property":1199,"Type":"Work"}}
		static const FProperty* Lazy_False_1274_2_Property = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_LazyProperties, False_1274_2));
		TRigVMNativizedLazyValue<int32> Lazy_False_1274_2(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Add_Result, Lazy_False_1274_2_Property, 232, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0232_False();
		});
		ExtendedExecuteContext.BeginLoopSlice(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_GetTransform_1_CachedIndex));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Primary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Primary_Axis), Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Primary_Axis), Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Primary_Axis), Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Translation);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_004
			static const FName DispatchName_1264(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FTransform>,Index:int32,Element:FTransform"));
			const FRigVMFunction* DispatchFn_1264 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1264);
			if (!ensureMsgf(DispatchFn_1264 && DispatchFn_1264->Factory && DispatchFn_1264->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FTransform>,Index:int32,Element:FTransform' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array_1264_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index_1264_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element_1264_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1264;
			MemoryHandles_1264.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms), Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array_1264_Prop, nullptr));
			MemoryHandles_1264.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index_1264_Prop, nullptr));
			MemoryHandles_1264.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_At_1_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element_1264_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1264;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1264(ExtendedExecuteContext.Factory, DispatchFn_1264->Factory);
			(*DispatchFn_1264->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1264, Predicates_1264);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_v02_At_1_Element), Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Rotation);
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Scale3D(Work.Local_Chain_Dynamics_v02_At_1_Element), Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Scale);
		FRigVMFunction_MathTransformMake::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Translation, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Rotation, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Scale, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_018
			static const FName DispatchName_1268(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
			const FRigVMFunction* DispatchFn_1268 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1268);
			if (!ensureMsgf(DispatchFn_1268 && DispatchFn_1268->Factory && DispatchFn_1268->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Array_1268_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Num_1268_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_1268;
			MemoryHandles_1268.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetNum_018_Array_1268_Prop, nullptr));
			MemoryHandles_1268.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_018_Num_1268_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1268;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1268(ExtendedExecuteContext.Factory, DispatchFn_1268->Factory);
			(*DispatchFn_1268->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1268, Predicates_1268);
		}
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Subtract_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
			static const FName DispatchName_1270(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_1270 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1270);
			if (!ensureMsgf(DispatchFn_1270 && DispatchFn_1270->Factory && DispatchFn_1270->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_1270_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_1270_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_1270_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1270;
			MemoryHandles_1270.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_CoreEquals_008_A_1270_Prop, nullptr));
			MemoryHandles_1270.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Subtract_1_Result), Invoke_RigVMDispatch_CoreEquals_008_B_1270_Prop, nullptr));
			MemoryHandles_1270.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_1270_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1270;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1270(ExtendedExecuteContext.Factory, DispatchFn_1270->Factory);
			(*DispatchFn_1270->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1270, Predicates_1270);
		}
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition);
		// Jump Forward: Nothing to do here
		{ // Dispatch: Invoke_RigVMDispatch_If_014
			static const FName DispatchName_1274(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:int32,False:int32,Result:int32"));
			const FRigVMFunction* DispatchFn_1274 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1274);
			if (!ensureMsgf(DispatchFn_1274 && DispatchFn_1274->Factory && DispatchFn_1274->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:int32,False:int32,Result:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_If_014_Condition_1274_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_If_014_Condition));
			static const FProperty* Invoke_RigVMDispatch_If_014_Result_1274_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_If_014_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_1274;
			MemoryHandles_1274.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition), Invoke_RigVMDispatch_If_014_Condition_1274_Prop, nullptr));
			MemoryHandles_1274.Add(Lazy_True_1274_1.GetMemoryHandle());
			MemoryHandles_1274.Add(Lazy_False_1274_2.GetMemoryHandle());
			MemoryHandles_1274.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_If_014_Result_1274_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1274;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1274(ExtendedExecuteContext.Factory, DispatchFn_1274->Factory);
			(*DispatchFn_1274->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1274, Predicates_1274);
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_1275(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_1275 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1275);
			if (!ensureMsgf(DispatchFn_1275 && DispatchFn_1275->Factory && DispatchFn_1275->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1275_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1275_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1275_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1275;
			MemoryHandles_1275.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1275_Prop, nullptr));
			MemoryHandles_1275.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1275_Prop, nullptr));
			MemoryHandles_1275.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1275_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1275;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1275(ExtendedExecuteContext.Factory, DispatchFn_1275->Factory);
			(*DispatchFn_1275->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1275, Predicates_1275);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element, Literals::Control_Stack_at_Position_SpawnControl_OffsetSpace, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_CachedIndex));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform), Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location);
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform), Resolve_PropertyPath_FVector_X(Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform), Resolve_PropertyPath_FVector_Y(Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform), Resolve_PropertyPath_FVector_Z(Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location));
		FRigVMFunction_MathTransformTransformVector::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Result, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Result);
		URigVMNativized::Copy(Strength, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Strength);
		URigVMNativized::Copy(Damping, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_CriticalDamping);
		FRigUnit_SpringInterpVectorV2::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Result, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Strength, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_CriticalDamping, Force, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Literals::ChainDynamics_SpringInterpVectorV2_Force, Literals::ChainDynamics_SpringInterpVectorV2_TargetVelocityAmount, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Velocity, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SimulatedResult), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SpringState));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO));
		URigVMNativized::Copy(Secondary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Secondary_Axis), Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Secondary_Axis), Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Secondary_Axis), Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_A);
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform), Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_A);
		URigVMNativized::Copy(Strength, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength);
		URigVMNativized::Copy(Damping, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping);
		FRigUnit_SpringInterpQuaternionV2::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_A, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping, Literals::ChainDynamics_SpringInterpVectorV2_Force, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Literals::Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Current, Literals::ChainDynamics_SpringInterpVectorV2_TargetVelocityAmount, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Result, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_005
			static const FName DispatchName_1295(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<double>,Index:int32,Element:double"));
			const FRigVMFunction* DispatchFn_1295 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1295);
			if (!ensureMsgf(DispatchFn_1295 && DispatchFn_1295->Factory && DispatchFn_1295->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<double>,Index:int32,Element:double' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_005_Array_1295_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_005_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_005_Index_1295_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_005_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_005_Element_1295_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_005_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1295;
			MemoryHandles_1295.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Blend_Values), Invoke_RigVMDispatch_ArrayGetAtIndex_005_Array_1295_Prop, nullptr));
			MemoryHandles_1295.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_005_Index_1295_Prop, nullptr));
			MemoryHandles_1295.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_At_2_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_005_Element_1295_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1295;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1295(ExtendedExecuteContext.Factory, DispatchFn_1295->Factory);
			(*DispatchFn_1295->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1295, Predicates_1295);
		}
		FRigVMFunction_MathDoubleMul::StaticExecute(ExecuteContext, Blend_Twist, Work.Local_Chain_Dynamics_v02_At_2_Element, Work.Local_Chain_Dynamics_v02_Aim_Spring_Multiply_1_1_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Aim_Spring_Multiply_1_1_Result, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_T);
		FRigVMFunction_MathQuaternionSlerp::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_A, Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Result, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_T, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_Result);
		FRigVMFunction_MathQuaternionRotateVector::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_Result, Secondary_Axis, Work.Local_Chain_Dynamics_v02_Aim_Spring_Rotate_Vector_1_2_1_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Aim_Spring_Rotate_Vector_1_2_1_Result, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO));
		FRigUnit_AimBoneMath::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO, Literals::SnapTransform_SetTransform_Weight, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Result, Literals::Local_Chain_Dynamics_AimBoneMath_2_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_bIsInitialized));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_At_2_Element, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_T);
		FRigVMFunction_MathTransformLerp::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_GetTransform_1_Transform, Work.Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Result, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_T, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_Result);
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_Result, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_v02_Set_Transform_1_CachedIndex));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result, Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result), Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result), Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Work.Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result), Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		FRigVMFunction_DebugTransformMutableNoSpace::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO, Literals::Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Mode, Literals::Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Color, Literals::SnapTransform_SetTransform_Weight, Literals::Piston_DebugTransformMutableItemSpace_1_Scale, Literals::AimAt_DebugLineItemSpace_WorldOffset, Draw_Debug, Literals::AimAt_DebugLineItemSpace_DebugDrawSettings);
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0232_False = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_MathIntAdd::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Add_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	URigVMNativized::Copy(Literals::LocalVariableDefault__GetTransforms_transformArray, Work.LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms);
	URigVMNativized::Copy(Literals::LocalVariableDefault__Local_Chain_Dynamics_v02_Blend_Values, Work.LocalVariable__Local_Chain_Dynamics_v02_Blend_Values);
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_019
		static const FName DispatchName_1200(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>"));
		const FRigVMFunction* DispatchFn_1200 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1200);
		if (!ensureMsgf(DispatchFn_1200 && DispatchFn_1200->Factory && DispatchFn_1200->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_019_Array_1200_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_019_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_1200;
		MemoryHandles_1200.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms), Invoke_RigVMDispatch_ArrayReset_019_Array_1200_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1200;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1200(ExtendedExecuteContext.Factory, DispatchFn_1200->Factory);
		(*DispatchFn_1200->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1200, Predicates_1200);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_023
		static const FName DispatchName_1201(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<double>"));
		const FRigVMFunction* DispatchFn_1201 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1201);
		if (!ensureMsgf(DispatchFn_1201 && DispatchFn_1201->Factory && DispatchFn_1201->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<double>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_023_Array_1201_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_023_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_1201;
		MemoryHandles_1201.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__Local_Chain_Dynamics_v02_Blend_Values), Invoke_RigVMDispatch_ArrayReset_023_Array_1201_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1201;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1201(ExtendedExecuteContext.Factory, DispatchFn_1201->Factory);
		(*DispatchFn_1201->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1201, Predicates_1201);
	}
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	while(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_1205(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_1205 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1205);
		if (!ensureMsgf(DispatchFn_1205 && DispatchFn_1205->Factory && DispatchFn_1205->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_1205_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_1205_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_1205_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_1205_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1205_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1205_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_1205;
		MemoryHandles_1205.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_1205_Prop, nullptr));
		MemoryHandles_1205.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_1205_Prop, nullptr));
		MemoryHandles_1205.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_1205_Prop, nullptr));
		MemoryHandles_1205.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_1205_Prop, nullptr));
		MemoryHandles_1205.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1205_Prop, nullptr));
		MemoryHandles_1205.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1205_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1205;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1205(ExtendedExecuteContext.Factory, DispatchFn_1205->Factory);
		(*DispatchFn_1205->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1205, Predicates_1205);
	}
	if(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0223_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	while(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_1239(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_1239 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1239);
		if (!ensureMsgf(DispatchFn_1239 && DispatchFn_1239->Factory && DispatchFn_1239->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_1239_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_1239_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_1239_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_1239_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1239_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1239_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_1239;
		MemoryHandles_1239.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_1239_Prop, nullptr));
		MemoryHandles_1239.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_1239_Prop, nullptr));
		MemoryHandles_1239.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_1239_Prop, nullptr));
		MemoryHandles_1239.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_1239_Prop, nullptr));
		MemoryHandles_1239.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1239_Prop, nullptr));
		MemoryHandles_1239.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1239_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1239;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1239(ExtendedExecuteContext.Factory, DispatchFn_1239->Factory);
		(*DispatchFn_1239->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1239, Predicates_1239);
	}
	if(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0227_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	while(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_1251(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_1251 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1251);
		if (!ensureMsgf(DispatchFn_1251 && DispatchFn_1251->Factory && DispatchFn_1251->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_1251_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_1251_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_1251_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_1251_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1251_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1251_Prop = FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_v02_e26d4607_675f1a82_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_1251;
		MemoryHandles_1251.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_1251_Prop, nullptr));
		MemoryHandles_1251.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_1251_Prop, nullptr));
		MemoryHandles_1251.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_1251_Prop, nullptr));
		MemoryHandles_1251.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_1251_Prop, nullptr));
		MemoryHandles_1251.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1251_Prop, nullptr));
		MemoryHandles_1251.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1251_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1251;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1251(ExtendedExecuteContext.Factory, DispatchFn_1251->Factory);
		(*DispatchFn_1251->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1251, Predicates_1251);
	}
	if(Work.Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0229_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
}
