// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Local_Chain_Dynamics_723c6daf_3d6484df_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Local_Chain_Dynamics_723c6daf_3d6484df_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Local_Chain_Dynamics_723c6daf_3d6484df. Safe to call multiple times.
void Local_Chain_Dynamics_723c6daf_3d6484df_Literals::InitializeLiterals()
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

// Initializes work memory defaults for Local_Chain_Dynamics_723c6daf_3d6484df. Safe to call multiple times.
void FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Axis = FVector(0.000000,0.000000,1.000000);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Kind = EControlRigVectorKind::Direction;
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO.Axis = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO.Kind = EControlRigVectorKind::Location;
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_AimBoneMath_2_Primary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_AimBoneMath_2_Primary__IO.Axis = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_AimBoneMath_2_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_AimBoneMath_2_Primary__IO.Kind = EControlRigVectorKind::Location;
	Local_Chain_Dynamics_AimBoneMath_2_Primary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_AimBoneMath_2_Primary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO.Weight = 1.000000f;
	Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO.Axis = FVector(0.000000,0.000000,1.000000);
	Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO.Kind = EControlRigVectorKind::Direction;
	Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO.Space.Type = ERigElementType::Bone;
	Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO.Space.Name = TEXT("");
	Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Scale = FVector(1.000000,1.000000,1.000000);
	Local_Chain_Dynamics_Set_Transform_2_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_AimBoneMath_2_SecondaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_AimBoneMath_2_bIsInitialized.SetNum(1);
	Local_Chain_Dynamics_AimBoneMath_2_bIsInitialized[0] = false;
	Local_Chain_Dynamics_AimBoneMath_2_PrimaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element.Name = TEXT("");
	Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element.Name = TEXT("");
	Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element.Name = TEXT("");
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element.Name = TEXT("");
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element.Name = TEXT("");
	Local_Chain_Dynamics_GetTransform_1_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element.Type = ERigElementType::None;
	Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element.Name = TEXT("");
	Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SimulatedResult.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SimulatedResult[0] = FVector(0.000000,0.000000,0.000000);
	Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SpringState.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult[0] = FQuat(0.000000,0.000000,0.000000,1.000000);
	Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_bIsInitialized.SetNum(1);
	Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_bIsInitialized[0] = false;
	Local_Chain_Dynamics_Set_Transform_1_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_GetTransform_6_CachedIndex.SetNum(1);
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_B = 1.000000;
	Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_T = 1.000000f;
	Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_CriticalDamping = 0.500000f;
	Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping = 1.000000f;
	Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Strength = 2.000000f;
	Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength = 4.000000f;
	Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Success = false;
	Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result = false;
	Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Found = false;
	Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition = false;
	Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result = false;
	Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Success = false;
	Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Found = false;
	Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition = false;
	Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Found = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(127);
}

void FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Interpolate_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_AimBoneMath_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_GetTransform_6_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Global);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_AimBoneMath_2_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Rotation);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Rotate_Vector_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Scale);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Translation);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Rotate_Vector_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Rotate_Vector_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Velocity);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Set_Transform_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_AimBoneMath_2_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_AimBoneMath_2_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_AimBoneMath_2_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SimulatedResult);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SpringState);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Set_Transform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_GetTransform_6_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Interpolate_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Interpolate_2_T);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_T);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_Subtract_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_CriticalDamping);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_Add_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_Add_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Strength);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_Subtract_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Found);
}

const FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Local Chain Dynamics
FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_Execute()
{ 
	namespace Literals = Local_Chain_Dynamics_723c6daf_3d6484df_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0117_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0119_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0120_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0121_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0123_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0126_False;
	RunBlock_0117_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		// {"BlockIndex":119,"LazyValueName":"True_624_1","NativeType":"FTransform","Operand":{"Direction":"Input","NativeType":"FTransform","Property":600,"Type":"Work"}}
		static const FProperty* Lazy_True_624_1_Property = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties, True_624_1));
		TRigVMNativizedLazyValue<FTransform> Lazy_True_624_1(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Global, Lazy_True_624_1_Property, 119, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0119_True();
		});
		// {"BlockIndex":120,"LazyValueName":"False_624_2","NativeType":"FTransform","Operand":{"Direction":"Input","NativeType":"FTransform","Property":603,"Type":"Work"}}
		static const FProperty* Lazy_False_624_2_Property = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties, False_624_2));
		TRigVMNativizedLazyValue<FTransform> Lazy_False_624_2(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_Transform, Lazy_False_624_2_Property, 120, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0120_False();
		});
		ExtendedExecuteContext.BeginLoopSlice(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_GetTransform_6_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_GetTransform_6_CachedIndex));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_018
			static const FName DispatchName_613(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
			const FRigVMFunction* DispatchFn_613 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_613);
			if (!ensureMsgf(DispatchFn_613 && DispatchFn_613->Factory && DispatchFn_613->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Array_613_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Num_613_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_613;
			MemoryHandles_613.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetNum_018_Array_613_Prop, nullptr));
			MemoryHandles_613.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_018_Num_613_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_613;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_613(ExtendedExecuteContext.Factory, DispatchFn_613->Factory);
			(*DispatchFn_613->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_613, Predicates_613);
		}
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_Subtract_1_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
			static const FName DispatchName_615(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_615 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_615);
			if (!ensureMsgf(DispatchFn_615 && DispatchFn_615->Factory && DispatchFn_615->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_615_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_615_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_615_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_615;
			MemoryHandles_615.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index), Invoke_RigVMDispatch_CoreEquals_008_A_615_Prop, nullptr));
			MemoryHandles_615.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_Subtract_1_1_Result), Invoke_RigVMDispatch_CoreEquals_008_B_615_Prop, nullptr));
			MemoryHandles_615.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_615_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_615;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_615(ExtendedExecuteContext.Factory, DispatchFn_615->Factory);
			(*DispatchFn_615->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_615, Predicates_615);
		}
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition);
		// Jump Forward: Nothing to do here
		{ // Dispatch: Invoke_RigVMDispatch_If_013
			static const FName DispatchName_624(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FTransform,False:FTransform,Result:FTransform"));
			const FRigVMFunction* DispatchFn_624 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_624);
			if (!ensureMsgf(DispatchFn_624 && DispatchFn_624->Factory && DispatchFn_624->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FTransform,False:FTransform,Result:FTransform' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_If_013_Condition_624_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_If_013_Condition));
			static const FProperty* Invoke_RigVMDispatch_If_013_Result_624_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_If_013_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_624;
			MemoryHandles_624.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition), Invoke_RigVMDispatch_If_013_Condition_624_Prop, nullptr));
			MemoryHandles_624.Add(Lazy_True_624_1.GetMemoryHandle());
			MemoryHandles_624.Add(Lazy_False_624_2.GetMemoryHandle());
			MemoryHandles_624.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Invoke_RigVMDispatch_If_013_Result_624_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_624;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_624(ExtendedExecuteContext.Factory, DispatchFn_624->Factory);
			(*DispatchFn_624->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_624, Predicates_624);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(Work.Local_Chain_Dynamics_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(Work.Local_Chain_Dynamics_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(Work.Local_Chain_Dynamics_AimBoneMath_2_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_GetTransform_6_Transform), Work.Local_Chain_Dynamics_Rotate_Vector_Transform);
		FRigVMFunction_MathQuaternionRotateVector::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Rotate_Vector_Transform, Literals::Local_Chain_Dynamics_Rotate_Vector_Vector, Work.Local_Chain_Dynamics_Rotate_Vector_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Rotate_Vector_Result, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO));
		FRigUnit_AimBoneMath::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_GetTransform_6_Transform, Work.Local_Chain_Dynamics_AimBoneMath_2_Primary__IO, Work.Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO, Literals::SnapTransform_SetTransform_Weight, Work.Local_Chain_Dynamics_AimBoneMath_2_Result, Literals::Local_Chain_Dynamics_AimBoneMath_2_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_AimBoneMath_2_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_AimBoneMath_2_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_AimBoneMath_2_bIsInitialized));
		{ // Dispatch: Invoke_RigDispatch_SetMetadata_030
			static const FName DispatchName_633(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FTransform,Success:bool"));
			const FRigVMFunction* DispatchFn_633 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_633);
			if (!ensureMsgf(DispatchFn_633 && DispatchFn_633->Factory && DispatchFn_633->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FTransform,Success:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_SetMetadata_030_Item_633_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_030_Item));
			static const FProperty* Invoke_RigDispatch_SetMetadata_030_Name_633_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_030_Name));
			static const FProperty* Invoke_RigDispatch_SetMetadata_030_NameSpace_633_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_030_NameSpace));
			static const FProperty* Invoke_RigDispatch_SetMetadata_030_Cache_633_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_030_Cache));
			static const FProperty* Invoke_RigDispatch_SetMetadata_030_Value_633_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_030_Value));
			static const FProperty* Invoke_RigDispatch_SetMetadata_030_Success_633_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_030_Success));
			TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_633;
			MemoryHandles_633.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element), Invoke_RigDispatch_SetMetadata_030_Item_633_Prop, nullptr));
			MemoryHandles_633.Add(FRigVMMemoryHandle((uint8*)&(Literals::Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Name), Invoke_RigDispatch_SetMetadata_030_Name_633_Prop, nullptr));
			MemoryHandles_633.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_SetMetadata_030_NameSpace_633_Prop, nullptr));
			MemoryHandles_633.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Cache), Invoke_RigDispatch_SetMetadata_030_Cache_633_Prop, nullptr));
			MemoryHandles_633.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_AimBoneMath_2_Result), Invoke_RigDispatch_SetMetadata_030_Value_633_Prop, nullptr));
			MemoryHandles_633.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Success), Invoke_RigDispatch_SetMetadata_030_Success_633_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_633;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_633(ExtendedExecuteContext.Factory, DispatchFn_633->Factory);
			(*DispatchFn_633->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_633, Predicates_633);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0119_True = [&]() -> ERigVMExecuteResult { 
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_618(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_618 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_618);
			if (!ensureMsgf(DispatchFn_618 && DispatchFn_618->Factory && DispatchFn_618->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_618_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_618_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_618_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_618;
			MemoryHandles_618.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_618_Prop, nullptr));
			MemoryHandles_618.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_618_Prop, nullptr));
			MemoryHandles_618.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_618_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_618;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_618(ExtendedExecuteContext.Factory, DispatchFn_618->Factory);
			(*DispatchFn_618->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_618, Predicates_618);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_CachedIndex));
		FRigVMFunction_MathTransformMakeAbsolute::StaticExecute(ExecuteContext, Literals::Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Local, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_Transform, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Global);
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0120_False = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_MathIntAdd::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_Add_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_622(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_622 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_622);
			if (!ensureMsgf(DispatchFn_622 && DispatchFn_622->Factory && DispatchFn_622->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_622_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_622_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_622_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_622;
			MemoryHandles_622.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_622_Prop, nullptr));
			MemoryHandles_622.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_Add_1_Result), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_622_Prop, nullptr));
			MemoryHandles_622.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_622_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_622;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_622(ExtendedExecuteContext.Factory, DispatchFn_622->Factory);
			(*DispatchFn_622->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_622, Predicates_622);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_CachedIndex));
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0121_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index);
		{ // Dispatch: Invoke_RigDispatch_GetMetadata_033
			static const FName DispatchName_640(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FTransform,Value:FTransform,Found:bool"));
			const FRigVMFunction* DispatchFn_640 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_640);
			if (!ensureMsgf(DispatchFn_640 && DispatchFn_640->Factory && DispatchFn_640->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FTransform,Value:FTransform,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Item_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Item));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Name_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Name));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_NameSpace_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Cache_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Cache));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Default_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Default));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Value_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Value));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Found_640_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles_640;
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element), Invoke_RigDispatch_GetMetadata_033_Item_640_Prop, nullptr));
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Literals::Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Name), Invoke_RigDispatch_GetMetadata_033_Name_640_Prop, nullptr));
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_GetMetadata_033_NameSpace_640_Prop, nullptr));
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Cache), Invoke_RigDispatch_GetMetadata_033_Cache_640_Prop, nullptr));
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Literals::AimAt_DebugLineItemSpace_WorldOffset), Invoke_RigDispatch_GetMetadata_033_Default_640_Prop, nullptr));
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Value), Invoke_RigDispatch_GetMetadata_033_Value_640_Prop, nullptr));
			MemoryHandles_640.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Found), Invoke_RigDispatch_GetMetadata_033_Found_640_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_640;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_640(ExtendedExecuteContext.Factory, DispatchFn_640->Factory);
			(*DispatchFn_640->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_640, Predicates_640);
		}
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Value, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Set_Transform_2_CachedIndex));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio, Work.Local_Chain_Dynamics_Interpolate_2_T);
		FRigVMFunction_MathDoubleLerp::StaticExecute(ExecuteContext, Blend_Start, Blend_End, Work.Local_Chain_Dynamics_Interpolate_2_T, Work.Local_Chain_Dynamics_Interpolate_2_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Interpolate_2_Result, Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Value);
		{ // Dispatch: Invoke_RigDispatch_SetMetadata_031
			static const FName DispatchName_645(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:float,Success:bool"));
			const FRigVMFunction* DispatchFn_645 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_645);
			if (!ensureMsgf(DispatchFn_645 && DispatchFn_645->Factory && DispatchFn_645->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:float,Success:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_SetMetadata_031_Item_645_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_031_Item));
			static const FProperty* Invoke_RigDispatch_SetMetadata_031_Name_645_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_031_Name));
			static const FProperty* Invoke_RigDispatch_SetMetadata_031_NameSpace_645_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_031_NameSpace));
			static const FProperty* Invoke_RigDispatch_SetMetadata_031_Cache_645_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_031_Cache));
			static const FProperty* Invoke_RigDispatch_SetMetadata_031_Value_645_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_031_Value));
			static const FProperty* Invoke_RigDispatch_SetMetadata_031_Success_645_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_SetMetadata_031_Success));
			TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_645;
			MemoryHandles_645.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element), Invoke_RigDispatch_SetMetadata_031_Item_645_Prop, nullptr));
			MemoryHandles_645.Add(FRigVMMemoryHandle((uint8*)&(Literals::Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Name), Invoke_RigDispatch_SetMetadata_031_Name_645_Prop, nullptr));
			MemoryHandles_645.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_SetMetadata_031_NameSpace_645_Prop, nullptr));
			MemoryHandles_645.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Cache), Invoke_RigDispatch_SetMetadata_031_Cache_645_Prop, nullptr));
			MemoryHandles_645.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Value), Invoke_RigDispatch_SetMetadata_031_Value_645_Prop, nullptr));
			MemoryHandles_645.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Success), Invoke_RigDispatch_SetMetadata_031_Success_645_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_645;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_645(ExtendedExecuteContext.Factory, DispatchFn_645->Factory);
			(*DispatchFn_645->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_645, Predicates_645);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0123_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		// {"BlockIndex":125,"LazyValueName":"True_669_1","NativeType":"int32","Operand":{"Direction":"Input","NativeType":"int32","Property":632,"Type":"Work"}}
		static const FProperty* Lazy_True_669_1_Property = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties, True_669_1));
		TRigVMNativizedLazyValue<int32> Lazy_True_669_1(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index, Lazy_True_669_1_Property);
		// {"BlockIndex":126,"LazyValueName":"False_669_2","NativeType":"int32","Operand":{"Direction":"Input","NativeType":"int32","Property":649,"Type":"Work"}}
		static const FProperty* Lazy_False_669_2_Property = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties, False_669_2));
		TRigVMNativizedLazyValue<int32> Lazy_False_669_2(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_Add_Result, Lazy_False_669_2_Property, 126, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0126_False();
		});
		ExtendedExecuteContext.BeginLoopSlice(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_GetTransform_1_CachedIndex));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Translation);
		{ // Dispatch: Invoke_RigDispatch_GetMetadata_033
			static const FName DispatchName_659(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FTransform,Value:FTransform,Found:bool"));
			const FRigVMFunction* DispatchFn_659 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_659);
			if (!ensureMsgf(DispatchFn_659 && DispatchFn_659->Factory && DispatchFn_659->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FTransform,Value:FTransform,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Item_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Item));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Name_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Name));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_NameSpace_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Cache_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Cache));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Default_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Default));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Value_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Value));
			static const FProperty* Invoke_RigDispatch_GetMetadata_033_Found_659_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_033_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles_659;
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element), Invoke_RigDispatch_GetMetadata_033_Item_659_Prop, nullptr));
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Literals::Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Name), Invoke_RigDispatch_GetMetadata_033_Name_659_Prop, nullptr));
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_GetMetadata_033_NameSpace_659_Prop, nullptr));
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Cache), Invoke_RigDispatch_GetMetadata_033_Cache_659_Prop, nullptr));
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Literals::AimAt_DebugLineItemSpace_WorldOffset), Invoke_RigDispatch_GetMetadata_033_Default_659_Prop, nullptr));
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Value), Invoke_RigDispatch_GetMetadata_033_Value_659_Prop, nullptr));
			MemoryHandles_659.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Found), Invoke_RigDispatch_GetMetadata_033_Found_659_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_659;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_659(ExtendedExecuteContext.Factory, DispatchFn_659->Factory);
			(*DispatchFn_659->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_659, Predicates_659);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Value), Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Rotation);
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Scale3D(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Value), Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Scale);
		FRigVMFunction_MathTransformMake::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Translation, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Rotation, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Scale, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_018
			static const FName DispatchName_663(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
			const FRigVMFunction* DispatchFn_663 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_663);
			if (!ensureMsgf(DispatchFn_663 && DispatchFn_663->Factory && DispatchFn_663->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Array_663_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Num_663_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_663;
			MemoryHandles_663.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetNum_018_Array_663_Prop, nullptr));
			MemoryHandles_663.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_018_Num_663_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_663;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_663(ExtendedExecuteContext.Factory, DispatchFn_663->Factory);
			(*DispatchFn_663->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_663, Predicates_663);
		}
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_Subtract_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
			static const FName DispatchName_665(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_665 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_665);
			if (!ensureMsgf(DispatchFn_665 && DispatchFn_665->Factory && DispatchFn_665->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_665_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_665_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_665_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_665;
			MemoryHandles_665.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_CoreEquals_008_A_665_Prop, nullptr));
			MemoryHandles_665.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_Subtract_1_Result), Invoke_RigVMDispatch_CoreEquals_008_B_665_Prop, nullptr));
			MemoryHandles_665.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_665_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_665;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_665(ExtendedExecuteContext.Factory, DispatchFn_665->Factory);
			(*DispatchFn_665->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_665, Predicates_665);
		}
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition);
		// Jump Forward: Nothing to do here
		{ // Dispatch: Invoke_RigVMDispatch_If_014
			static const FName DispatchName_669(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:int32,False:int32,Result:int32"));
			const FRigVMFunction* DispatchFn_669 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_669);
			if (!ensureMsgf(DispatchFn_669 && DispatchFn_669->Factory && DispatchFn_669->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:int32,False:int32,Result:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_If_014_Condition_669_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_If_014_Condition));
			static const FProperty* Invoke_RigVMDispatch_If_014_Result_669_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_If_014_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_669;
			MemoryHandles_669.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition), Invoke_RigVMDispatch_If_014_Condition_669_Prop, nullptr));
			MemoryHandles_669.Add(Lazy_True_669_1.GetMemoryHandle());
			MemoryHandles_669.Add(Lazy_False_669_2.GetMemoryHandle());
			MemoryHandles_669.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_If_014_Result_669_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_669;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_669(ExtendedExecuteContext.Factory, DispatchFn_669->Factory);
			(*DispatchFn_669->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_669, Predicates_669);
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_670(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_670 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_670);
			if (!ensureMsgf(DispatchFn_670 && DispatchFn_670->Factory && DispatchFn_670->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_670_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_670_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_670_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_670;
			MemoryHandles_670.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_670_Prop, nullptr));
			MemoryHandles_670.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_670_Prop, nullptr));
			MemoryHandles_670.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_670_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_670;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_670(ExtendedExecuteContext.Factory, DispatchFn_670->Factory);
			(*DispatchFn_670->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_670, Predicates_670);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element, Literals::Control_Stack_at_Position_SpawnControl_OffsetSpace, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_CachedIndex));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform), Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location);
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform), Resolve_PropertyPath_FVector_X(Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform), Resolve_PropertyPath_FVector_Y(Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform), Resolve_PropertyPath_FVector_Z(Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location));
		FRigVMFunction_MathTransformTransformVector::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Result, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Result);
		URigVMNativized::Copy(Strength, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Strength);
		URigVMNativized::Copy(Damping, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_CriticalDamping);
		FRigUnit_SpringInterpVectorV2::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Result, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Strength, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_CriticalDamping, Literals::ChainDynamics_SpringInterpVectorV2_Force, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Literals::ChainDynamics_SpringInterpVectorV2_Force, Literals::ChainDynamics_SpringInterpVectorV2_TargetVelocityAmount, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Velocity, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SimulatedResult), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SpringState));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A);
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Local_Chain_Dynamics_GetTransform_1_Transform), Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A);
		URigVMNativized::Copy(Strength, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength);
		URigVMNativized::Copy(Damping, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping);
		FRigUnit_SpringInterpQuaternionV2::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping, Literals::ChainDynamics_SpringInterpVectorV2_Force, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Literals::Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Current, Literals::ChainDynamics_SpringInterpVectorV2_TargetVelocityAmount, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Result, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState));
		{ // Dispatch: Invoke_RigDispatch_GetMetadata_034
			static const FName DispatchName_686(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:float,Value:float,Found:bool"));
			const FRigVMFunction* DispatchFn_686 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_686);
			if (!ensureMsgf(DispatchFn_686 && DispatchFn_686->Factory && DispatchFn_686->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:float,Value:float,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_Item_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_Item));
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_Name_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_Name));
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_NameSpace_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_Cache_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_Cache));
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_Default_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_Default));
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_Value_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_Value));
			static const FProperty* Invoke_RigDispatch_GetMetadata_034_Found_686_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigDispatch_GetMetadata_034_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles_686;
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element), Invoke_RigDispatch_GetMetadata_034_Item_686_Prop, nullptr));
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Literals::Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Name), Invoke_RigDispatch_GetMetadata_034_Name_686_Prop, nullptr));
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_GetMetadata_034_NameSpace_686_Prop, nullptr));
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Cache), Invoke_RigDispatch_GetMetadata_034_Cache_686_Prop, nullptr));
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Literals::SnapTransform_SetTransform_Weight), Invoke_RigDispatch_GetMetadata_034_Default_686_Prop, nullptr));
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Value), Invoke_RigDispatch_GetMetadata_034_Value_686_Prop, nullptr));
			MemoryHandles_686.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Found), Invoke_RigDispatch_GetMetadata_034_Found_686_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_686;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_686(ExtendedExecuteContext.Factory, DispatchFn_686->Factory);
			(*DispatchFn_686->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_686, Predicates_686);
		}
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Value, Work.Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_B);
		FRigVMFunction_MathDoubleMul::StaticExecute(ExecuteContext, Blend_Twist, Work.Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_B, Work.Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_Result, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_T);
		FRigVMFunction_MathQuaternionSlerp::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A, Work.Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Result, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_T, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_Result);
		FRigVMFunction_MathQuaternionRotateVector::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_Result, Literals::Local_Chain_Dynamics_Rotate_Vector_Vector, Work.Local_Chain_Dynamics_Aim_Spring_Rotate_Vector_1_2_1_Result);
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Aim_Spring_Rotate_Vector_1_2_1_Result, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO));
		FRigUnit_AimBoneMath::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO, Literals::SnapTransform_SetTransform_Weight, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Result, Literals::Local_Chain_Dynamics_AimBoneMath_2_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_bIsInitialized));
		FRigVMFunction_MathTransformLerp::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_GetTransform_1_Transform, Work.Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Result, Work.Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Value, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_1_1_Result);
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Local_Chain_Dynamics_Aim_Spring_Interpolate_1_1_Result, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Local_Chain_Dynamics_Set_Transform_1_CachedIndex));
		URigVMNativized::Copy(Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result, Resolve_PropertyPath_FTransform_Translation(Work.Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result), Resolve_PropertyPath_FTransform_Translation_X(Work.Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result), Resolve_PropertyPath_FTransform_Translation_Y(Work.Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Work.Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result), Resolve_PropertyPath_FTransform_Translation_Z(Work.Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO));
		FRigVMFunction_DebugTransformMutableNoSpace::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO, Literals::Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Mode, Literals::Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Color, Literals::SnapTransform_SetTransform_Weight, Literals::Piston_DebugTransformMutableItemSpace_1_Scale, Literals::AimAt_DebugLineItemSpace_WorldOffset, Draw_Debug, Literals::AimAt_DebugLineItemSpace_DebugDrawSettings);
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0126_False = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_MathIntAdd::StaticExecute(ExecuteContext, Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index, Literals::TwistBones_MathIntSub_B, Work.Local_Chain_Dynamics_Get_Next_Local_Transform_Add_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	while(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_609(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_609 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_609);
		if (!ensureMsgf(DispatchFn_609 && DispatchFn_609->Factory && DispatchFn_609->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_609_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_609_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_609_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_609_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_609_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_609_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_609;
		MemoryHandles_609.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_609_Prop, nullptr));
		MemoryHandles_609.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_609_Prop, nullptr));
		MemoryHandles_609.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_609_Prop, nullptr));
		MemoryHandles_609.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_609_Prop, nullptr));
		MemoryHandles_609.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_609_Prop, nullptr));
		MemoryHandles_609.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_609_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_609;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_609(ExtendedExecuteContext.Factory, DispatchFn_609->Factory);
		(*DispatchFn_609->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_609, Predicates_609);
	}
	if(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0117_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	while(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_637(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_637 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_637);
		if (!ensureMsgf(DispatchFn_637 && DispatchFn_637->Factory && DispatchFn_637->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_637_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_637_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_637_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_637_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_637_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_637_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_637;
		MemoryHandles_637.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_637_Prop, nullptr));
		MemoryHandles_637.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_637_Prop, nullptr));
		MemoryHandles_637.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_637_Prop, nullptr));
		MemoryHandles_637.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_637_Prop, nullptr));
		MemoryHandles_637.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_637_Prop, nullptr));
		MemoryHandles_637.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_637_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_637;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_637(ExtendedExecuteContext.Factory, DispatchFn_637->Factory);
		(*DispatchFn_637->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_637, Predicates_637);
	}
	if(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0121_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	while(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_650(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_650 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_650);
		if (!ensureMsgf(DispatchFn_650 && DispatchFn_650->Factory && DispatchFn_650->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_650_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_650_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_650_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_650_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_650_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_650_Prop = FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_650;
		MemoryHandles_650.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_650_Prop, nullptr));
		MemoryHandles_650.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_650_Prop, nullptr));
		MemoryHandles_650.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_650_Prop, nullptr));
		MemoryHandles_650.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_650_Prop, nullptr));
		MemoryHandles_650.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_650_Prop, nullptr));
		MemoryHandles_650.Add(FRigVMMemoryHandle((uint8*)&(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_650_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_650;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_650(ExtendedExecuteContext.Factory, DispatchFn_650->Factory);
		(*DispatchFn_650->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_650, Predicates_650);
	}
	if(Work.Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0123_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
}
