// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Color_Module_Controls_d3c16e96_6ff05409_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Color_Module_Controls_d3c16e96_6ff05409_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Color_Module_Controls_d3c16e96_6ff05409. Safe to call multiple times.
void Color_Module_Controls_d3c16e96_6ff05409_Literals::InitializeLiterals()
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

// Initializes work memory defaults for Color_Module_Controls_d3c16e96_6ff05409. Safe to call multiple times.
void FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Value = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Result = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	Color_Module_Controls_DISPATCH_RigVMDispatch_If_Result = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Value = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Result = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
	Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Condition = false;
	Color_Module_Controls_Less_2_Result = false;
	Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Condition = false;
	Color_Module_Controls_Greater_2_Result = false;
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Found = false;
	Color_Module_Controls_RigVMFunction_MathBoolOr_1_Result = false;
	Color_Module_Controls_Less_1_Result = false;
	Color_Module_Controls_DISPATCH_RigVMDispatch_If_Condition = false;
	Color_Module_Controls_RigVMFunction_MathBoolNot_Result = false;
	Color_Module_Controls_Greater_1_Result = false;
	Color_Module_Controls_RigVMFunction_MathBoolOr_Result = false;
	Color_Module_Controls_Less_Result = false;
	Color_Module_Controls_If_2_Result = false;
	Color_Module_Controls_Greater_Result = false;
	Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result = false;
	Color_Module_Controls_Get_Module_Metadata_4_1_Found = false;
	Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result = false;
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found = false;
	Color_Module_Controls_RigVMFunction_MathBoolOr_2_Result = false;
	Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Found = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(247);
	Frame.SliceOffsetsPerCallable.SetNumZeroed(9);
}

void FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Get_Module_Metadata_4_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigVMDispatch_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Greater_2_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Greater_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Greater_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Less_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Greater_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_RigVMFunction_MathBoolOr_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Less_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigVMDispatch_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_RigVMFunction_MathBoolNot_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Greater_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_RigVMFunction_MathBoolOr_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Less_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_If_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Greater_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_Get_Module_Metadata_4_1_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_RigVMFunction_MathBoolOr_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Found);
	ColorizeControls_72aa1e0e_9479917d_Work_929.GetUserDefinedDependencies(OutDependencies);
}

const FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Color_Module_Controls_d3c16e96_6ff05409::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Color Module Controls
FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_Execute()
{ 
	namespace Literals = Color_Module_Controls_d3c16e96_6ff05409_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0169_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0171_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0173_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0246_RunInstructions;
	RunBlock_0169_True = [&]() -> ERigVMExecuteResult { 
		{ // Dispatch: Invoke_RigDispatch_GetModuleMetadata_037
			static const FName DispatchName_898(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool"));
			const FRigVMFunction* DispatchFn_898 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_898);
			if (!ensureMsgf(DispatchFn_898 && DispatchFn_898->Factory && DispatchFn_898->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Name_898_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Name));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_NameSpace_898_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Default_898_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Default));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Value_898_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Value));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Found_898_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles_898;
			MemoryHandles_898.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Name), Invoke_RigDispatch_GetModuleMetadata_037_Name_898_Prop, nullptr));
			MemoryHandles_898.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace), Invoke_RigDispatch_GetModuleMetadata_037_NameSpace_898_Prop, nullptr));
			MemoryHandles_898.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default), Invoke_RigDispatch_GetModuleMetadata_037_Default_898_Prop, nullptr));
			MemoryHandles_898.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Value), Invoke_RigDispatch_GetModuleMetadata_037_Value_898_Prop, nullptr));
			MemoryHandles_898.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Found), Invoke_RigDispatch_GetModuleMetadata_037_Found_898_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_898;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_898(ExtendedExecuteContext.Factory, DispatchFn_898->Factory);
			(*DispatchFn_898->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_898, Predicates_898);
		}
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0171_True = [&]() -> ERigVMExecuteResult { 
		{ // Dispatch: Invoke_RigDispatch_GetModuleMetadata_037
			static const FName DispatchName_903(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool"));
			const FRigVMFunction* DispatchFn_903 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_903);
			if (!ensureMsgf(DispatchFn_903 && DispatchFn_903->Factory && DispatchFn_903->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Name_903_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Name));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_NameSpace_903_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Default_903_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Default));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Value_903_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Value));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Found_903_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles_903;
			MemoryHandles_903.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Name), Invoke_RigDispatch_GetModuleMetadata_037_Name_903_Prop, nullptr));
			MemoryHandles_903.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace), Invoke_RigDispatch_GetModuleMetadata_037_NameSpace_903_Prop, nullptr));
			MemoryHandles_903.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default), Invoke_RigDispatch_GetModuleMetadata_037_Default_903_Prop, nullptr));
			MemoryHandles_903.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Value), Invoke_RigDispatch_GetModuleMetadata_037_Value_903_Prop, nullptr));
			MemoryHandles_903.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Found), Invoke_RigDispatch_GetModuleMetadata_037_Found_903_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_903;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_903(ExtendedExecuteContext.Factory, DispatchFn_903->Factory);
			(*DispatchFn_903->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_903, Predicates_903);
		}
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0173_True = [&]() -> ERigVMExecuteResult { 
		{ // Dispatch: Invoke_RigDispatch_GetModuleMetadata_037
			static const FName DispatchName_908(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool"));
			const FRigVMFunction* DispatchFn_908 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_908);
			if (!ensureMsgf(DispatchFn_908 && DispatchFn_908->Factory && DispatchFn_908->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Name_908_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Name));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_NameSpace_908_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_NameSpace));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Default_908_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Default));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Value_908_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Value));
			static const FProperty* Invoke_RigDispatch_GetModuleMetadata_037_Found_908_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Found));
			TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles_908;
			MemoryHandles_908.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Name), Invoke_RigDispatch_GetModuleMetadata_037_Name_908_Prop, nullptr));
			MemoryHandles_908.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace), Invoke_RigDispatch_GetModuleMetadata_037_NameSpace_908_Prop, nullptr));
			MemoryHandles_908.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default), Invoke_RigDispatch_GetModuleMetadata_037_Default_908_Prop, nullptr));
			MemoryHandles_908.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value), Invoke_RigDispatch_GetModuleMetadata_037_Value_908_Prop, nullptr));
			MemoryHandles_908.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found), Invoke_RigDispatch_GetModuleMetadata_037_Found_908_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_908;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_908(ExtendedExecuteContext.Factory, DispatchFn_908->Factory);
			(*DispatchFn_908->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_908, Predicates_908);
		}
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0246_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[246].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		FRigVMFunction_MathBoolNot::StaticExecute(ExecuteContext, Override, Work.Color_Module_Controls_RigVMFunction_MathBoolNot_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	// {"BlockIndex":169,"LazyValueName":"True_899_1","NativeType":"FLinearColor","Operand":{"Direction":"Input","NativeType":"FLinearColor","Property":848,"Type":"Work"}}
	static const FProperty* Lazy_True_899_1_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties, True_899_1));
	TRigVMNativizedLazyValue<FLinearColor> Lazy_True_899_1(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Value, Lazy_True_899_1_Property, 169, [&]() -> ERigVMExecuteResult
	{
		return RunBlock_0169_True();
	});
	// {"BlockIndex":170,"LazyValueName":"False_899_2","NativeType":"FLinearColor","Operand":{"CallableArgumentName":"CenterColor","Direction":"Input","NativeType":"FLinearColor","Type":"Work"}}
	static const FProperty* Lazy_False_899_2_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties, False_899_2));
	TRigVMNativizedLazyValue<FLinearColor> Lazy_False_899_2(CenterColor, Lazy_False_899_2_Property);
	// {"BlockIndex":171,"LazyValueName":"True_904_1","NativeType":"FLinearColor","Operand":{"Direction":"Input","NativeType":"FLinearColor","Property":852,"Type":"Work"}}
	static const FProperty* Lazy_True_904_1_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties, True_904_1));
	TRigVMNativizedLazyValue<FLinearColor> Lazy_True_904_1(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Value, Lazy_True_904_1_Property, 171, [&]() -> ERigVMExecuteResult
	{
		return RunBlock_0171_True();
	});
	// {"BlockIndex":172,"LazyValueName":"False_904_2","NativeType":"FLinearColor","Operand":{"CallableArgumentName":"LeftColor","Direction":"Input","NativeType":"FLinearColor","Type":"Work"}}
	static const FProperty* Lazy_False_904_2_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties, False_904_2));
	TRigVMNativizedLazyValue<FLinearColor> Lazy_False_904_2(LeftColor, Lazy_False_904_2_Property);
	// {"BlockIndex":173,"LazyValueName":"True_909_1","NativeType":"FLinearColor","Operand":{"Direction":"Input","NativeType":"FLinearColor","Property":856,"Type":"Work"}}
	static const FProperty* Lazy_True_909_1_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties, True_909_1));
	TRigVMNativizedLazyValue<FLinearColor> Lazy_True_909_1(Work.Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value, Lazy_True_909_1_Property, 173, [&]() -> ERigVMExecuteResult
	{
		return RunBlock_0173_True();
	});
	// {"BlockIndex":174,"LazyValueName":"False_909_2","NativeType":"FLinearColor","Operand":{"CallableArgumentName":"RightColor","Direction":"Input","NativeType":"FLinearColor","Type":"Work"}}
	static const FProperty* Lazy_False_909_2_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_LazyProperties, False_909_2));
	TRigVMNativizedLazyValue<FLinearColor> Lazy_False_909_2(RightColor, Lazy_False_909_2_Property);
	if (RunBlock_0246_RunInstructions() != ERigVMExecuteResult::Succeeded) return;
	URigVMNativized::Copy(Work.Color_Module_Controls_RigVMFunction_MathBoolNot_Result, Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_Condition);
	// Jump Forward: Nothing to do here
	{ // Dispatch: Invoke_RigVMDispatch_If_016
		static const FName DispatchName_899(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor"));
		const FRigVMFunction* DispatchFn_899 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_899);
		if (!ensureMsgf(DispatchFn_899 && DispatchFn_899->Factory && DispatchFn_899->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_016_Condition_899_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_016_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_016_Result_899_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_016_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_899;
		MemoryHandles_899.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_Condition), Invoke_RigVMDispatch_If_016_Condition_899_Prop, nullptr));
		MemoryHandles_899.Add(Lazy_True_899_1.GetMemoryHandle());
		MemoryHandles_899.Add(Lazy_False_899_2.GetMemoryHandle());
		MemoryHandles_899.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_If_016_Result_899_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_899;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_899(ExtendedExecuteContext.Factory, DispatchFn_899->Factory);
		(*DispatchFn_899->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_899, Predicates_899);
	}
	if (RunBlock_0246_RunInstructions() != ERigVMExecuteResult::Succeeded) return;
	URigVMNativized::Copy(Work.Color_Module_Controls_RigVMFunction_MathBoolNot_Result, Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Condition);
	// Jump Forward: Nothing to do here
	{ // Dispatch: Invoke_RigVMDispatch_If_016
		static const FName DispatchName_904(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor"));
		const FRigVMFunction* DispatchFn_904 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_904);
		if (!ensureMsgf(DispatchFn_904 && DispatchFn_904->Factory && DispatchFn_904->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_016_Condition_904_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_016_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_016_Result_904_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_016_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_904;
		MemoryHandles_904.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Condition), Invoke_RigVMDispatch_If_016_Condition_904_Prop, nullptr));
		MemoryHandles_904.Add(Lazy_True_904_1.GetMemoryHandle());
		MemoryHandles_904.Add(Lazy_False_904_2.GetMemoryHandle());
		MemoryHandles_904.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Result), Invoke_RigVMDispatch_If_016_Result_904_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_904;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_904(ExtendedExecuteContext.Factory, DispatchFn_904->Factory);
		(*DispatchFn_904->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_904, Predicates_904);
	}
	if (RunBlock_0246_RunInstructions() != ERigVMExecuteResult::Succeeded) return;
	URigVMNativized::Copy(Work.Color_Module_Controls_RigVMFunction_MathBoolNot_Result, Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Condition);
	// Jump Forward: Nothing to do here
	{ // Dispatch: Invoke_RigVMDispatch_If_016
		static const FName DispatchName_909(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor"));
		const FRigVMFunction* DispatchFn_909 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_909);
		if (!ensureMsgf(DispatchFn_909 && DispatchFn_909->Factory && DispatchFn_909->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_016_Condition_909_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_016_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_016_Result_909_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_016_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_909;
		MemoryHandles_909.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Condition), Invoke_RigVMDispatch_If_016_Condition_909_Prop, nullptr));
		MemoryHandles_909.Add(Lazy_True_909_1.GetMemoryHandle());
		MemoryHandles_909.Add(Lazy_False_909_2.GetMemoryHandle());
		MemoryHandles_909.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Result), Invoke_RigVMDispatch_If_016_Result_909_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_909;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_909(ExtendedExecuteContext.Factory, DispatchFn_909->Factory);
		(*DispatchFn_909->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_909, Predicates_909);
	}
	{ // Dispatch: Invoke_RigDispatch_GetModuleMetadata_038
		static const FName DispatchName_910(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FVector,Value:FVector,Found:bool"));
		const FRigVMFunction* DispatchFn_910 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_910);
		if (!ensureMsgf(DispatchFn_910 && DispatchFn_910->Factory && DispatchFn_910->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FVector,Value:FVector,Found:bool' not found or invalid"))) return;
		static const FProperty* Invoke_RigDispatch_GetModuleMetadata_038_Name_910_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Name));
		static const FProperty* Invoke_RigDispatch_GetModuleMetadata_038_NameSpace_910_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_NameSpace));
		static const FProperty* Invoke_RigDispatch_GetModuleMetadata_038_Default_910_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Default));
		static const FProperty* Invoke_RigDispatch_GetModuleMetadata_038_Value_910_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Value));
		static const FProperty* Invoke_RigDispatch_GetModuleMetadata_038_Found_910_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Found));
		TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles_910;
		MemoryHandles_910.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_Get_Module_Metadata_4_1_Name), Invoke_RigDispatch_GetModuleMetadata_038_Name_910_Prop, nullptr));
		MemoryHandles_910.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace), Invoke_RigDispatch_GetModuleMetadata_038_NameSpace_910_Prop, nullptr));
		MemoryHandles_910.Add(FRigVMMemoryHandle((uint8*)&(Literals::Color_Module_Controls_Get_Module_Metadata_4_1_Default), Invoke_RigDispatch_GetModuleMetadata_038_Default_910_Prop, nullptr));
		MemoryHandles_910.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Invoke_RigDispatch_GetModuleMetadata_038_Value_910_Prop, nullptr));
		MemoryHandles_910.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Found), Invoke_RigDispatch_GetModuleMetadata_038_Found_910_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_910;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_910(ExtendedExecuteContext.Factory, DispatchFn_910->Factory);
		(*DispatchFn_910->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_910, Predicates_910);
	}
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Work.Color_Module_Controls_Greater_A);
	FRigVMFunction_MathDoubleGreater::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_A, Literals::Axis_to_Bool_Greater_B, Work.Color_Module_Controls_Greater_Result);
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Work.Color_Module_Controls_Greater_A);
	FRigVMFunction_MathDoubleLess::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_A, Literals::Axis_to_Bool_Greater_B, Work.Color_Module_Controls_Less_Result);
	FRigVMFunction_MathBoolOr::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_Result, Work.Color_Module_Controls_Less_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_Result);
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Work.Color_Module_Controls_Greater_1_A);
	FRigVMFunction_MathDoubleGreater::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_1_A, Literals::Axis_to_Bool_Greater_B, Work.Color_Module_Controls_Greater_1_Result);
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Work.Color_Module_Controls_Greater_1_A);
	FRigVMFunction_MathDoubleLess::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_1_A, Literals::Axis_to_Bool_Greater_B, Work.Color_Module_Controls_Less_1_Result);
	FRigVMFunction_MathBoolOr::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_1_Result, Work.Color_Module_Controls_Less_1_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_1_Result);
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Work.Color_Module_Controls_Greater_2_A);
	FRigVMFunction_MathDoubleGreater::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_2_A, Literals::Axis_to_Bool_Greater_B, Work.Color_Module_Controls_Greater_2_Result);
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Work.Color_Module_Controls_Get_Module_Metadata_4_1_Value), Work.Color_Module_Controls_Greater_2_A);
	FRigVMFunction_MathDoubleLess::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_2_A, Literals::Axis_to_Bool_Greater_B, Work.Color_Module_Controls_Less_2_Result);
	FRigVMFunction_MathBoolOr::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Greater_2_Result, Work.Color_Module_Controls_Less_2_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_2_Result);
	FRigVMFunction_MathBoolOr::StaticExecute(ExecuteContext, Work.Color_Module_Controls_Less_Result, Work.Color_Module_Controls_Less_1_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result);
	FRigVMFunction_MathBoolOr::StaticExecute(ExecuteContext, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result, Work.Color_Module_Controls_Less_2_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result);
	{ // Dispatch: Invoke_RigVMDispatch_If_015
		static const FName DispatchName_928(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:bool,False:bool,Result:bool"));
		const FRigVMFunction* DispatchFn_928 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_928);
		if (!ensureMsgf(DispatchFn_928 && DispatchFn_928->Factory && DispatchFn_928->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:bool,False:bool,Result:bool' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_015_True_928_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_015_True));
		static const FProperty* Invoke_RigVMDispatch_If_015_False_928_Property = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_015_False));
		static const FProperty* Invoke_RigVMDispatch_If_015_Condition_928_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_015_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_015_Result_928_Prop = FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Color_Module_Controls_d3c16e96_6ff05409_DispatchProperties, Invoke_RigVMDispatch_If_015_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_928;
		MemoryHandles_928.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result), Invoke_RigVMDispatch_If_015_Condition_928_Prop, nullptr));
		{
			TRigVMNativizedLazyValue<bool> LazyArg_928_1(Literals::ColorizeControls_GetTransform_2_bInitial, Invoke_RigVMDispatch_If_015_True_928_Property);
			MemoryHandles_928.Add(LazyArg_928_1.GetMemoryHandle());
		}
		{
			TRigVMNativizedLazyValue<bool> LazyArg_928_2(Literals::DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial, Invoke_RigVMDispatch_If_015_False_928_Property);
			MemoryHandles_928.Add(LazyArg_928_2.GetMemoryHandle());
		}
		MemoryHandles_928.Add(FRigVMMemoryHandle((uint8*)&(Work.Color_Module_Controls_If_2_Result), Invoke_RigVMDispatch_If_015_Result_928_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_928;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_928(ExtendedExecuteContext.Factory, DispatchFn_928->Factory);
		(*DispatchFn_928->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_928, Predicates_928);
	}
	FRigUnit_ColorizeControls_72aa1e0e_9479917d::StaticExecute(ExecuteContext, Controls, Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_Result, Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Result, Work.Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_1_Result, Work.Color_Module_Controls_RigVMFunction_MathBoolOr_2_Result, Work.Color_Module_Controls_If_2_Result, Literals::LocalVariableDefault__Clamp_Array_final_array, Work.ColorizeControls_72aa1e0e_9479917d_Work_929);
	// Jump Forward: Nothing to do here
}
