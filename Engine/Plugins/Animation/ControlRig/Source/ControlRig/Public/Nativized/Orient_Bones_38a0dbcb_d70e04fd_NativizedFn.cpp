// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Orient_Bones_38a0dbcb_d70e04fd_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Orient_Bones_38a0dbcb_d70e04fd_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Orient_Bones_38a0dbcb_d70e04fd. Safe to call multiple times.
void Orient_Bones_38a0dbcb_d70e04fd_Literals::InitializeLiterals()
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

// Initializes work memory defaults for Orient_Bones_38a0dbcb_d70e04fd. Safe to call multiple times.
void FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Orient_Bones_AimBoneMath_Secondary__IO.Weight = 1.000000f;
	Orient_Bones_AimBoneMath_Secondary__IO.Axis = FVector(0.000000,0.000000,1.000000);
	Orient_Bones_AimBoneMath_Secondary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Orient_Bones_AimBoneMath_Secondary__IO.Kind = EControlRigVectorKind::Direction;
	Orient_Bones_AimBoneMath_Secondary__IO.Space.Type = ERigElementType::Bone;
	Orient_Bones_AimBoneMath_Secondary__IO.Space.Name = TEXT("");
	Orient_Bones_AimBoneMath_Primary__IO.Weight = 1.000000f;
	Orient_Bones_AimBoneMath_Primary__IO.Axis = FVector(1.000000,0.000000,0.000000);
	Orient_Bones_AimBoneMath_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	Orient_Bones_AimBoneMath_Primary__IO.Kind = EControlRigVectorKind::Location;
	Orient_Bones_AimBoneMath_Primary__IO.Space.Type = ERigElementType::Bone;
	Orient_Bones_AimBoneMath_Primary__IO.Space.Name = TEXT("");
	Orient_Bones_GetTransform_1_CachedIndex.SetNum(1);
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Element.Name = TEXT("");
	Orient_Bones_GetTransform_CachedIndex.SetNum(1);
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element.Name = TEXT("");
	Orient_Bones_Set_Transform_CachedIndex.SetNum(1);
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element.Name = TEXT("");
	Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Value.Type = ERigElementType::Bone;
	Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Value.Name = TEXT("");
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element.Name = TEXT("");
	Orient_Bones_Set_Transform_1_CachedIndex.SetNum(1);
	Orient_Bones_AimBoneMath_bIsInitialized.SetNum(1);
	Orient_Bones_AimBoneMath_bIsInitialized[0] = false;
	Orient_Bones_AimBoneMath_SecondaryCachedSpace.SetNum(1);
	Orient_Bones_AimBoneMath_PrimaryCachedSpace.SetNum(1);
	Orient_Bones_GetTransform_4_1_1_1_CachedIndex.SetNum(1);
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_1_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_1_Element.Name = TEXT("");
	Orient_Bones_GetTransform_4_1_1_CachedIndex.SetNum(1);
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element.Name = TEXT("");
	Orient_Bones_HierarchyGetParent_1_CachedParent.SetNum(1);
	Orient_Bones_HierarchyGetParent_1_CachedChild.SetNum(1);
	Orient_Bones_HierarchyGetParent_1_Parent.Type = ERigElementType::Bone;
	Orient_Bones_HierarchyGetParent_1_Parent.Name = TEXT("");
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element.Name = TEXT("");
	Orient_Bones_HierarchyGetParent_CachedParent.SetNum(1);
	Orient_Bones_HierarchyGetParent_CachedChild.SetNum(1);
	Orient_Bones_HierarchyGetParent_Parent.Type = ERigElementType::Bone;
	Orient_Bones_HierarchyGetParent_Parent.Name = TEXT("");
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element.Type = ERigElementType::None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element.Name = TEXT("");
	Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Success = false;
	Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Found = false;
	Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_Result = false;
	Orient_Bones_DISPATCH_RigVMDispatch_If_Condition = false;
	Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_Result = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(248);
}

void FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_AimBoneMath_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_4_1_1_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_4_1_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_Interpolate_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_RigVMFunction_DebugTransformMutableNoSpace_Transform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_AimBoneMath_Secondary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_AimBoneMath_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Orient_Bones_Secondary_Target);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_If_True);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransformItemArray_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransformItemArray_Transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_Set_Transform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_Set_Transform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_AimBoneMath_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_AimBoneMath_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_AimBoneMath_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_4_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_GetTransform_4_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_HierarchyGetParent_1_CachedParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_HierarchyGetParent_1_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_HierarchyGetParent_1_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_HierarchyGetParent_CachedParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_HierarchyGetParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_HierarchyGetParent_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_Subtract_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_Add_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_Result);
}

const FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Orient Bones
FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_Execute()
{ 
	namespace Literals = Orient_Bones_38a0dbcb_d70e04fd_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0175_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0177_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0178_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0180_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0181_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0183_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0247_RunInstructions;
	RunBlock_0175_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Count, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Index);
		FRigUnit_HierarchyGetParent::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element, Literals::AimAt_DebugLineItemSpace_bEnabled, Work.Orient_Bones_HierarchyGetParent_Parent, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_HierarchyGetParent_CachedChild), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_HierarchyGetParent_CachedParent));
		{ // Dispatch: Invoke_RigDispatch_SetMetadata_029
			static const FName DispatchName_940(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FRigElementKey,Success:bool"));
			const FRigVMFunction* DispatchFn_940 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_940);
			if (!ensureMsgf(DispatchFn_940 && DispatchFn_940->Factory && DispatchFn_940->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FRigElementKey,Success:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_SetMetadata_029_Item_940_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Item));
			static const FProperty* Invoke_RigDispatch_SetMetadata_029_Name_940_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Name));
			static const FProperty* Invoke_RigDispatch_SetMetadata_029_NameSpace_940_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_NameSpace));
			static const FProperty* Invoke_RigDispatch_SetMetadata_029_Cache_940_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Cache));
			static const FProperty* Invoke_RigDispatch_SetMetadata_029_Value_940_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Value));
			static const FProperty* Invoke_RigDispatch_SetMetadata_029_Success_940_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Success));
			TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_940;
			MemoryHandles_940.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element), Invoke_RigDispatch_SetMetadata_029_Item_940_Prop, nullptr));
			MemoryHandles_940.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Name), Invoke_RigDispatch_SetMetadata_029_Name_940_Prop, nullptr));
			MemoryHandles_940.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_SetMetadata_029_NameSpace_940_Prop, nullptr));
			MemoryHandles_940.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Cache), Invoke_RigDispatch_SetMetadata_029_Cache_940_Prop, nullptr));
			MemoryHandles_940.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_HierarchyGetParent_Parent), Invoke_RigDispatch_SetMetadata_029_Value_940_Prop, nullptr));
			MemoryHandles_940.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Success), Invoke_RigDispatch_SetMetadata_029_Success_940_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_940;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_940(ExtendedExecuteContext.Factory, DispatchFn_940->Factory);
			(*DispatchFn_940->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_940, Predicates_940);
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_941(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_941 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_941);
			if (!ensureMsgf(DispatchFn_941 && DispatchFn_941->Factory && DispatchFn_941->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_941_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_941_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_941_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_941;
			MemoryHandles_941.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_941_Prop, nullptr));
			MemoryHandles_941.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_941_Prop, nullptr));
			MemoryHandles_941.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_941_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_941;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_941(ExtendedExecuteContext.Factory, DispatchFn_941->Factory);
			(*DispatchFn_941->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_941, Predicates_941);
		}
		FRigUnit_HierarchyGetParent::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element, Literals::AimAt_DebugLineItemSpace_bEnabled, Work.Orient_Bones_HierarchyGetParent_1_Parent, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_HierarchyGetParent_1_CachedChild), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_HierarchyGetParent_1_CachedParent));
		FRigUnit_SetDefaultParent::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element, Work.Orient_Bones_HierarchyGetParent_1_Parent);
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0177_True = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0247_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Orient_Bones_Interpolate_Result), Work.Orient_Bones_DISPATCH_RigVMDispatch_If_True);
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0178_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Count, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Index);
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Count, Literals::TwistBones_MathIntSub_B, Work.Orient_Bones_Subtract_Result);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
			static const FName DispatchName_965(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_965 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_965);
			if (!ensureMsgf(DispatchFn_965 && DispatchFn_965->Factory && DispatchFn_965->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_965_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_965_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_965_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_965;
			MemoryHandles_965.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Index), Invoke_RigVMDispatch_CoreEquals_008_A_965_Prop, nullptr));
			MemoryHandles_965.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_Subtract_Result), Invoke_RigVMDispatch_CoreEquals_008_B_965_Prop, nullptr));
			MemoryHandles_965.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_965_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_965;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_965(ExtendedExecuteContext.Factory, DispatchFn_965->Factory);
			(*DispatchFn_965->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_965, Predicates_965);
		}
		Work.Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
		while(Work.Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_Result, Work.Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun);
			if(Work.Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0180_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0181_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0180_True = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0181_False = [&]() -> ERigVMExecuteResult { 
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Orient_Bones_GetTransform_4_1_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_GetTransform_4_1_1_CachedIndex));
		URigVMNativized::Copy(Primary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.Orient_Bones_AimBoneMath_Primary__IO));
		FRigVMFunction_MathIntAdd::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Index, Literals::TwistBones_MathIntSub_B, Work.Orient_Bones_Add_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_973(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_973 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_973);
			if (!ensureMsgf(DispatchFn_973 && DispatchFn_973->Factory && DispatchFn_973->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_973_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_973_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_973_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_973;
			MemoryHandles_973.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_973_Prop, nullptr));
			MemoryHandles_973.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_Add_Result), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_973_Prop, nullptr));
			MemoryHandles_973.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_1_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_973_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_973;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_973(ExtendedExecuteContext.Factory, DispatchFn_973->Factory);
			(*DispatchFn_973->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_973, Predicates_973);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Orient_Bones_GetTransform_4_1_1_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_GetTransform_4_1_1_1_CachedIndex));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.Orient_Bones_GetTransform_4_1_1_1_Transform), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Orient_Bones_AimBoneMath_Primary__IO));
		URigVMNativized::Copy(Secondary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.Orient_Bones_AimBoneMath_Secondary__IO));
		URigVMNativized::Copy(Work.LocalVariable__Orient_Bones_Secondary_Target, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.Orient_Bones_AimBoneMath_Secondary__IO));
		URigVMNativized::Copy(Kind, Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(Work.Orient_Bones_AimBoneMath_Secondary__IO));
		FRigUnit_AimBoneMath::StaticExecute(ExecuteContext, Work.Orient_Bones_GetTransform_4_1_1_Transform, Work.Orient_Bones_AimBoneMath_Primary__IO, Work.Orient_Bones_AimBoneMath_Secondary__IO, Literals::SnapTransform_SetTransform_Weight, Work.Orient_Bones_AimBoneMath_Result, Literals::Local_Chain_Dynamics_AimBoneMath_2_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_AimBoneMath_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_AimBoneMath_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_AimBoneMath_bIsInitialized));
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element, Literals::AimAt_GetTransform_Space, Literals::AimAt_DebugLineItemSpace_bEnabled, Work.Orient_Bones_AimBoneMath_Result, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_Set_Transform_1_CachedIndex));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0183_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index);
		{ // Dispatch: Invoke_RigDispatch_GetMetadata_035
			static const FName DispatchName_988(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FRigElementKey,Value:FRigElementKey,Found:bool"));
			const FRigVMFunction* DispatchFn_988 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_988);
			if (!ensureMsgf(DispatchFn_988 && DispatchFn_988->Factory && DispatchFn_988->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FRigElementKey,Value:FRigElementKey,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_Item_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_Item));
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_Name_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_Name));
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_NameSpace_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_Cache_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_Cache));
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_Default_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_Default));
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_Value_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_Value));
			static const FProperty* Invoke_RigDispatch_GetMetadata_035_Found_988_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigDispatch_GetMetadata_035_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles_988;
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element), Invoke_RigDispatch_GetMetadata_035_Item_988_Prop, nullptr));
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Name), Invoke_RigDispatch_GetMetadata_035_Name_988_Prop, nullptr));
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_GetMetadata_035_NameSpace_988_Prop, nullptr));
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Cache), Invoke_RigDispatch_GetMetadata_035_Cache_988_Prop, nullptr));
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_SpawnControl_Parent), Invoke_RigDispatch_GetMetadata_035_Default_988_Prop, nullptr));
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Value), Invoke_RigDispatch_GetMetadata_035_Value_988_Prop, nullptr));
			MemoryHandles_988.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Found), Invoke_RigDispatch_GetMetadata_035_Found_988_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_988;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_988(ExtendedExecuteContext.Factory, DispatchFn_988->Factory);
			(*DispatchFn_988->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_988, Predicates_988);
		}
		FRigUnit_SetDefaultParent::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element, Work.Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Value);
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0247_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[247].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_998(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_998 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_998);
			if (!ensureMsgf(DispatchFn_998 && DispatchFn_998->Factory && DispatchFn_998->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_998_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_998_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_998_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_998;
			MemoryHandles_998.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_998_Prop, nullptr));
			MemoryHandles_998.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_998_Prop, nullptr));
			MemoryHandles_998.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_998_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_998;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_998(ExtendedExecuteContext.Factory, DispatchFn_998->Factory);
			(*DispatchFn_998->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_998, Predicates_998);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Orient_Bones_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_GetTransform_CachedIndex));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_1000(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_1000 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1000);
			if (!ensureMsgf(DispatchFn_1000 && DispatchFn_1000->Factory && DispatchFn_1000->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1000_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1000_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1000_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1000;
			MemoryHandles_1000.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1000_Prop, nullptr));
			MemoryHandles_1000.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1000_Prop, nullptr));
			MemoryHandles_1000.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1000_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1000;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1000(ExtendedExecuteContext.Factory, DispatchFn_1000->Factory);
			(*DispatchFn_1000->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1000, Predicates_1000);
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Element, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Orient_Bones_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_GetTransform_1_CachedIndex));
		FRigVMFunction_MathTransformLerp::StaticExecute(ExecuteContext, Work.Orient_Bones_GetTransform_Transform, Work.Orient_Bones_GetTransform_1_Transform, Literals::AimAt_DebugLineItemSpace_Thickness, Work.Orient_Bones_Interpolate_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	// {"BlockIndex":177,"LazyValueName":"True_955_1","NativeType":"FVector","Operand":{"Direction":"Input","NativeType":"FVector","Property":901,"Type":"Work"}}
	static const FProperty* Lazy_True_955_1_Property = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_LazyProperties, True_955_1));
	TRigVMNativizedLazyValue<FVector> Lazy_True_955_1(Work.Orient_Bones_DISPATCH_RigVMDispatch_If_True, Lazy_True_955_1_Property, 177, [&]() -> ERigVMExecuteResult
	{
		return RunBlock_0177_True();
	});
	URigVMNativized::Copy(Literals::ChainDynamics_SpringInterpVectorV2_Force, Work.LocalVariable__Orient_Bones_Secondary_Target);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	while(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_936(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_936 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_936);
		if (!ensureMsgf(DispatchFn_936 && DispatchFn_936->Factory && DispatchFn_936->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_936_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_936_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_936_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_936_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_936_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_936_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_936;
		MemoryHandles_936.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_936_Prop, nullptr));
		MemoryHandles_936.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_936_Prop, nullptr));
		MemoryHandles_936.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_936_Prop, nullptr));
		MemoryHandles_936.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_936_Prop, nullptr));
		MemoryHandles_936.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_936_Prop, nullptr));
		MemoryHandles_936.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_936_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_936;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_936(ExtendedExecuteContext.Factory, DispatchFn_936->Factory);
		(*DispatchFn_936->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_936, Predicates_936);
	}
	if(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0175_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	if (RunBlock_0247_RunInstructions() != ERigVMExecuteResult::Succeeded) return;
	URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.Orient_Bones_Interpolate_Result), Resolve_PropertyPath_FTransform_Rotation(Work.Orient_Bones_RigVMFunction_DebugTransformMutableNoSpace_Transform__IO));
	{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_018
		static const FName DispatchName_949(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
		const FRigVMFunction* DispatchFn_949 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_949);
		if (!ensureMsgf(DispatchFn_949 && DispatchFn_949->Factory && DispatchFn_949->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Array_949_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_018_Num_949_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Num));
		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_949;
		MemoryHandles_949.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetNum_018_Array_949_Prop, nullptr));
		MemoryHandles_949.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_018_Num_949_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_949;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_949(ExtendedExecuteContext.Factory, DispatchFn_949->Factory);
		(*DispatchFn_949->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_949, Predicates_949);
	}
	{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
		static const FName DispatchName_950(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
		const FRigVMFunction* DispatchFn_950 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_950);
		if (!ensureMsgf(DispatchFn_950 && DispatchFn_950->Factory && DispatchFn_950->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_950_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
		static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_950_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
		static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_950_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_950;
		MemoryHandles_950.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_CoreEquals_008_A_950_Prop, nullptr));
		MemoryHandles_950.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_B), Invoke_RigVMDispatch_CoreEquals_008_B_950_Prop, nullptr));
		MemoryHandles_950.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_950_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_950;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_950(ExtendedExecuteContext.Factory, DispatchFn_950->Factory);
		(*DispatchFn_950->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_950, Predicates_950);
	}
	URigVMNativized::Copy(Work.Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_Result, Work.Orient_Bones_DISPATCH_RigVMDispatch_If_Condition);
	// Jump Forward: Nothing to do here
	{ // Dispatch: Invoke_RigVMDispatch_If_017
		static const FName DispatchName_955(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FVector,False:FVector,Result:FVector"));
		const FRigVMFunction* DispatchFn_955 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_955);
		if (!ensureMsgf(DispatchFn_955 && DispatchFn_955->Factory && DispatchFn_955->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FVector,False:FVector,Result:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_017_False_955_Property = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_If_017_False));
		static const FProperty* Invoke_RigVMDispatch_If_017_Condition_955_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_If_017_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_017_Result_955_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_If_017_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_955;
		MemoryHandles_955.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_If_Condition), Invoke_RigVMDispatch_If_017_Condition_955_Prop, nullptr));
		MemoryHandles_955.Add(Lazy_True_955_1.GetMemoryHandle());
		{
			TRigVMNativizedLazyValue<FVector> LazyArg_955_2(Literals::ChainDynamics_SpringInterpVectorV2_Force, Invoke_RigVMDispatch_If_017_False_955_Property);
			MemoryHandles_955.Add(LazyArg_955_2.GetMemoryHandle());
		}
		MemoryHandles_955.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_If_017_Result_955_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_955;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_955(ExtendedExecuteContext.Factory, DispatchFn_955->Factory);
		(*DispatchFn_955->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_955, Predicates_955);
	}
	URigVMNativized::Copy(Work.Orient_Bones_DISPATCH_RigVMDispatch_If_Result, Resolve_PropertyPath_FTransform_Translation(Work.Orient_Bones_RigVMFunction_DebugTransformMutableNoSpace_Transform__IO));
	FRigVMFunction_DebugTransformMutableNoSpace::StaticExecute(ExecuteContext, Work.Orient_Bones_RigVMFunction_DebugTransformMutableNoSpace_Transform__IO, Literals::Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Mode, Literals::DrawItems_DebugTransformMutableItemSpace_Color, Literals::SnapTransform_SetTransform_Weight, Literals::TwistBones_DebugTransformMutableItemSpace_Scale, Literals::AimAt_DebugLineItemSpace_WorldOffset, Debug, Literals::AimAt_DebugLineItemSpace_DebugDrawSettings);
	URigVMNativized::Copy(Work.Orient_Bones_DISPATCH_RigVMDispatch_If_Result, Work.LocalVariable__Orient_Bones_Secondary_Target);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
	while(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_961(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_961 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_961);
		if (!ensureMsgf(DispatchFn_961 && DispatchFn_961->Factory && DispatchFn_961->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_961_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_961_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_961_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_961_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_961_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_961_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_961;
		MemoryHandles_961.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_961_Prop, nullptr));
		MemoryHandles_961.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_961_Prop, nullptr));
		MemoryHandles_961.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_961_Prop, nullptr));
		MemoryHandles_961.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_961_Prop, nullptr));
		MemoryHandles_961.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_961_Prop, nullptr));
		MemoryHandles_961.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_961_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_961;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_961(ExtendedExecuteContext.Factory, DispatchFn_961->Factory);
		(*DispatchFn_961->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_961, Predicates_961);
	}
	if(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0178_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	while(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_985(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_985 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_985);
		if (!ensureMsgf(DispatchFn_985 && DispatchFn_985->Factory && DispatchFn_985->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_985_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_985_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_985_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_985_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_985_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_985_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_985;
		MemoryHandles_985.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_985_Prop, nullptr));
		MemoryHandles_985.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_985_Prop, nullptr));
		MemoryHandles_985.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_985_Prop, nullptr));
		MemoryHandles_985.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_985_Prop, nullptr));
		MemoryHandles_985.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_985_Prop, nullptr));
		MemoryHandles_985.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_985_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_985;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_985(ExtendedExecuteContext.Factory, DispatchFn_985->Factory);
		(*DispatchFn_985->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_985, Predicates_985);
	}
	if(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0183_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
		static const FName DispatchName_992(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
		const FRigVMFunction* DispatchFn_992 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_992);
		if (!ensureMsgf(DispatchFn_992 && DispatchFn_992->Factory && DispatchFn_992->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_992_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_992_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_992_Prop = FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_992;
		MemoryHandles_992.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_992_Prop, nullptr));
		MemoryHandles_992.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_992_Prop, nullptr));
		MemoryHandles_992.Add(FRigVMMemoryHandle((uint8*)&(Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_992_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_992;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_992(ExtendedExecuteContext.Factory, DispatchFn_992->Factory);
		(*DispatchFn_992->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_992, Predicates_992);
	}
	FRigUnit_SetRotation::StaticExecute(ExecuteContext, Work.Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element, Literals::Control_Stack_at_Position_SpawnControl_OffsetSpace, Literals::AimAt_DebugLineItemSpace_bEnabled, Literals::Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Current, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_Set_Transform_CachedIndex));
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigUnit_GetTransformItemArray::StaticExecute(ExecuteContext, Bones, Literals::AimAt_GetTransform_Space, Literals::Add_Jiggle_RigUnit_SetTransform_bInitial, Work.Orient_Bones_GetTransformItemArray_Transforms, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Orient_Bones_GetTransformItemArray_CachedIndex));
	FRigVMFunction_DebugTransformArrayMutableNoSpace::StaticExecute(ExecuteContext, Work.Orient_Bones_GetTransformItemArray_Transforms, Literals::Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_ParentIndices, Literals::DrawItems_DebugTransformMutableItemSpace_Mode, Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default, Literals::SnapTransform_SetTransform_Weight, Literals::Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_Scale, Literals::AimAt_DebugLineItemSpace_WorldOffset, Debug, Literals::AimAt_DebugLineItemSpace_DebugDrawSettings);
	// Jump Forward: Nothing to do here
}
