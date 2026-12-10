// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "IKThreeBone_v2_93723fcc_f0aec607_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKThreeBone_v2_93723fcc_f0aec607_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for IKThreeBone_v2_93723fcc_f0aec607. Safe to call multiple times.
void IKThreeBone_v2_93723fcc_f0aec607_Literals::InitializeLiterals()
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

// Initializes work memory defaults for IKThreeBone_v2_93723fcc_f0aec607. Safe to call multiple times.
void FRigUnit_IKThreeBone_v2_93723fcc_f0aec607_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO.Weight = 1.000000f;
	IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO.Axis = FVector(0.000000,0.000000,1.000000);
	IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO.Target = FVector(1.000000,0.000000,0.000000);
	IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO.Kind = EControlRigVectorKind::Location;
	IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO.Space.Type = ERigElementType::Bone;
	IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO.Space.Name = TEXT("");
	IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO.Weight = 1.000000f;
	IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO.Axis = FVector(0.000000,1.000000,0.000000);
	IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO.Kind = EControlRigVectorKind::Location;
	IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO.Space.Type = ERigElementType::Bone;
	IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO.Space.Name = TEXT("");
	IKThreeBone_v2_AimItem_1_1_1_1_bIsInitialized.SetNum(1);
	IKThreeBone_v2_AimItem_1_1_1_1_bIsInitialized[0] = false;
	IKThreeBone_v2_AimItem_1_1_1_1_SecondaryCachedSpace.SetNum(1);
	IKThreeBone_v2_AimItem_1_1_1_1_PrimaryCachedSpace.SetNum(1);
	IKThreeBone_v2_AimItem_1_1_1_1_CachedItem.SetNum(1);
	IKThreeBone_v2_ProjectTransformToNewParent_CachedNewParent.SetNum(1);
	IKThreeBone_v2_ProjectTransformToNewParent_CachedOldParent.SetNum(1);
	IKThreeBone_v2_ProjectTransformToNewParent_CachedChild.SetNum(1);
	IKThreeBone_v2_SetTransform_CachedIndex.SetNum(1);
	IKThreeBone_v2_ProjectTransformToNewParent_1_CachedNewParent.SetNum(1);
	IKThreeBone_v2_ProjectTransformToNewParent_1_CachedChild.SetNum(1);
	IKThreeBone_v2_HierarchyGetParent_CachedChild.SetNum(1);
	IKThreeBone_v2_HierarchyGetParent_Parent.Type = ERigElementType::Bone;
	IKThreeBone_v2_HierarchyGetParent_Parent.Name = TEXT("");
	IKThreeBone_v2_ItemExists_CachedIndex.SetNum(1);
	IKThreeBone_v2_CCDIKItemArray_1_WorkData.SetNum(1);
	IKThreeBone_v2_GetTransform_CachedIndex.SetNum(1);
	IKThreeBone_v2_ProjectTransformToNewParent_1_CachedOldParent.SetNum(1);
	IKThreeBone_v2_HierarchyGetParent_CachedParent.SetNum(1);
	IKThreeBone_v2_Branch_BlockToRun = NAME_None;
	IKThreeBone_v2_ItemExists_Exists = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(217);
	Frame.SliceOffsetsPerCallable.SetNumZeroed(15);
}

void FRigUnit_IKThreeBone_v2_93723fcc_f0aec607_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_AimItem_1_1_1_1_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_AimItem_1_1_1_1_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_AimItem_1_1_1_1_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_AimItem_1_1_1_1_CachedItem);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_CachedNewParent);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_CachedOldParent);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_SetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_1_CachedNewParent);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_1_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_HierarchyGetParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_HierarchyGetParent_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ItemExists_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_CCDIKItemArray_1_WorkData);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_CollectionChainArray_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ProjectTransformToNewParent_1_CachedOldParent);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_HierarchyGetParent_CachedParent);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_Branch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, IKThreeBone_v2_ItemExists_Exists);
	IKTwoBone_614de3b2_04c66c22_Work_1163.GetUserDefinedDependencies(OutDependencies);
}

const FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_IKThreeBone_v2_93723fcc_f0aec607::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:IKThreeBone v2
FRigUnit_IKThreeBone_v2_93723fcc_f0aec607_Execute()
{ 
	namespace Literals = IKThreeBone_v2_93723fcc_f0aec607_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0215_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0216_False;
	RunBlock_0215_True = [&]() -> ERigVMExecuteResult { 
		FRigUnit_HierarchyGetParent::StaticExecute(ExecuteContext, Thigh_Ctrl_Optional, Literals::AimAt_DebugLineItemSpace_bEnabled, Work.IKThreeBone_v2_HierarchyGetParent_Parent, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_HierarchyGetParent_CachedChild), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_HierarchyGetParent_CachedParent));
		FRigUnit_ProjectTransformToNewParent::StaticExecute(ExecuteContext, Work.IKThreeBone_v2_HierarchyGetParent_Parent, Literals::AimAt_DebugLineItemSpace_bEnabled, Bone_A, Literals::AimAt_DebugLineItemSpace_bEnabled, Bone_A, Literals::AimAt_GetTransform_bInitial, Work.IKThreeBone_v2_ProjectTransformToNewParent_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ProjectTransformToNewParent_1_CachedChild), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ProjectTransformToNewParent_1_CachedOldParent), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ProjectTransformToNewParent_1_CachedNewParent));
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.IKThreeBone_v2_HierarchyGetParent_Parent, Literals::AimAt_GetTransform_Space, Literals::AimAt_GetTransform_bInitial, Work.IKThreeBone_v2_ProjectTransformToNewParent_1_Transform, Literals::SnapTransform_SetTransform_Weight, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_SetTransform_CachedIndex));
		URigVMNativized::Copy(Primary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO));
		FRigUnit_ProjectTransformToNewParent::StaticExecute(ExecuteContext, Bone_B, Literals::AimAt_DebugLineItemSpace_bEnabled, Thigh_Ctrl_Optional, Literals::AimAt_DebugLineItemSpace_bEnabled, Thigh_Ctrl_Optional, Literals::AimAt_GetTransform_bInitial, Work.IKThreeBone_v2_ProjectTransformToNewParent_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ProjectTransformToNewParent_CachedChild), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ProjectTransformToNewParent_CachedOldParent), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ProjectTransformToNewParent_CachedNewParent));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.IKThreeBone_v2_ProjectTransformToNewParent_Transform), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO));
		URigVMNativized::Copy(Secondary_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.IKThreeBone_v2_ProjectTransformToNewParent_Transform), Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO));
		FRigUnit_AimItem::StaticExecute(ExecuteContext, Bone_A, Work.IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO, Work.IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO, Literals::SnapTransform_SetTransform_Weight, Literals::IKThreeBone_v2_AimItem_1_1_1_1_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_AimItem_1_1_1_1_CachedItem), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_AimItem_1_1_1_1_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_AimItem_1_1_1_1_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_AimItem_1_1_1_1_bIsInitialized));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0216_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	FRigUnit_CollectionChainArray::StaticExecute(ExecuteContext, Bone_A, Bone_D, Literals::AimAt_GetTransform_bInitial, Work.IKThreeBone_v2_CollectionChainArray_Items);
	FRigUnit_GetTransform::StaticExecute(ExecuteContext, Foot_Ctrl, Literals::AimAt_GetTransform_Space, Literals::AimAt_GetTransform_bInitial, Work.IKThreeBone_v2_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_GetTransform_CachedIndex));
	FRigUnit_CCDIKItemArray::StaticExecute(ExecuteContext, Work.IKThreeBone_v2_CollectionChainArray_Items, Work.IKThreeBone_v2_GetTransform_Transform, Literals::SnapTransform_SetTransform_Weight, Literals::SnapTransform_SetTransform_Weight, Literals::ChainDynamics_CCDIKItemArray_MaxIterations, Literals::AimAt_DebugLineItemSpace_bEnabled, Literals::ChainDynamics_CCDIKItemArray_BaseRotationLimit, Literals::ChainDynamics_CCDIKItemArray_RotationLimits, Literals::AimAt_DebugLineItemSpace_bEnabled, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_CCDIKItemArray_1_WorkData));
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigUnit_ItemExists::StaticExecute(ExecuteContext, Thigh_Ctrl_Optional, Work.IKThreeBone_v2_ItemExists_Exists, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.IKThreeBone_v2_ItemExists_CachedIndex));
	Work.IKThreeBone_v2_Branch_BlockToRun = NAME_None;
	while(Work.IKThreeBone_v2_Branch_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Work.IKThreeBone_v2_ItemExists_Exists, Work.IKThreeBone_v2_Branch_BlockToRun);
	if(Work.IKThreeBone_v2_Branch_BlockToRun == FLazyName(TEXT("True")))
	{
		if (RunBlock_0215_True() != ERigVMExecuteResult::Succeeded) return;
	}
	if(Work.IKThreeBone_v2_Branch_BlockToRun == FLazyName(TEXT("False")))
	{
		if (RunBlock_0216_False() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigUnit_IKTwoBone_614de3b2_04c66c22::StaticExecute(ExecuteContext, Primary_Axis, Secondary_Axis, Pole_Vector_Node, Bone_B, Bone_C, Bone_D, Foot_Ctrl, Enable_Stretch, Literals::IKThreeBone_IKTwoBone_1_Stretch_Start_Ratio, Stretch_Maximum_Ratio, Literals::IKThreeBone_IKTwoBone_1_Line_Thickness, scale, Literals::AimAt_GetTransform_bInitial, Work.IKTwoBone_614de3b2_04c66c22_Work_1163);
	URigVMNativized::Copy(Literals::IKThreeBone_Return_Pose, Pose);
}
