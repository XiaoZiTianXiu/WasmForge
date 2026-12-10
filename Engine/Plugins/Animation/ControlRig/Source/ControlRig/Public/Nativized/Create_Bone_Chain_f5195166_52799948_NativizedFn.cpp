// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Create_Bone_Chain_f5195166_52799948_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Create_Bone_Chain_f5195166_52799948_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Create_Bone_Chain_f5195166_52799948. Safe to call multiple times.
void Create_Bone_Chain_f5195166_52799948_Literals::InitializeLiterals()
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

// Initializes work memory defaults for Create_Bone_Chain_f5195166_52799948. Safe to call multiple times.
void FRigUnit_Create_Bone_Chain_f5195166_52799948_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Result.Type = ERigElementType::None;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Result.Name = TEXT("");
	Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_1_Element.Type = ERigElementType::None;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_1_Element.Name = TEXT("");
	Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Element.Type = ERigElementType::None;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Element.Name = TEXT("");
	Create_Bone_Chain_HierarchyAddBone_Item.Type = ERigElementType::Bone;
	Create_Bone_Chain_HierarchyAddBone_Item.Name = TEXT("");
	Create_Bone_Chain_Concat_1_Concat_3_Result = NAME_None;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	Create_Bone_Chain_DISPATCH_RigDispatch_FromString_Result = NAME_None;
	Create_Bone_Chain_Concat_1_Concat_1_Result = NAME_None;
	Create_Bone_Chain_Concat_Concat_3_Result = NAME_None;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Result = NAME_None;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
	Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	Create_Bone_Chain_Concat_Concat_Result = NAME_None;
	Create_Bone_Chain_Concat_Concat_1_Result = NAME_None;
	Create_Bone_Chain_Concat_Concat_2_Result = NAME_None;
	Create_Bone_Chain_Concat_1_Concat_2_Result = NAME_None;
	Create_Bone_Chain_Concat_1_Concat_Result = NAME_None;
	Create_Bone_Chain_EndsWith_Result = false;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Condition = false;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_CoreEquals_1_1_1_Result = false;
	Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Condition = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(250);
	Frame.SliceOffsetsPerCallable.SetNumZeroed(37);
}

void FRigUnit_Create_Bone_Chain_f5195166_52799948_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_RigVMFunction_StringPadInteger_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_HierarchyAddBone_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_1_Concat_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigDispatch_FromString_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_1_Concat_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_Concat_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_Concat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_Concat_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_Concat_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_1_Concat_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Concat_1_Concat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Subtract_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Add_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_Add_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_EndsWith_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_CoreEquals_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Condition);
	Orient_Bones_38a0dbcb_d70e04fd_Work_1042.GetUserDefinedDependencies(OutDependencies);
}

const FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Create_Bone_Chain_f5195166_52799948::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Create Bone Chain
FRigUnit_Create_Bone_Chain_f5195166_52799948_Execute()
{ 
	namespace Literals = Create_Bone_Chain_f5195166_52799948_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0185_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0187_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0188_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0189_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0192_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0193_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0194_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0248_RunInstructions;
	TFunction<ERigVMExecuteResult()> RunBlock_0249_RunInstructions;
	RunBlock_0185_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		// {"BlockIndex":187,"LazyValueName":"True_1021_1","NativeType":"FName","Operand":{"Direction":"Input","NativeType":"FName","Property":966,"Type":"Work"}}
		static const FProperty* Lazy_True_1021_1_Property = FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties, True_1021_1));
		TRigVMNativizedLazyValue<FName> Lazy_True_1021_1(Work.Create_Bone_Chain_Concat_1_Concat_3_Result, Lazy_True_1021_1_Property, 187, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0187_True();
		});
		// {"BlockIndex":188,"LazyValueName":"False_1021_2","NativeType":"FName","Operand":{"Direction":"Input","NativeType":"FName","Property":959,"Type":"Work"}}
		static const FProperty* Lazy_False_1021_2_Property = FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties, False_1021_2));
		TRigVMNativizedLazyValue<FName> Lazy_False_1021_2(Work.Create_Bone_Chain_Concat_Concat_3_Result, Lazy_False_1021_2_Property, 188, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0188_False();
		});
		ExtendedExecuteContext.BeginLoopSlice(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Count, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Index);
		if (const ERigVMExecuteResult BlockResult = RunBlock_0248_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigVMFunction_EndsWith::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_Concat_3_Result, Literals::Create_Bone_Chain_Concat_Concat_B, Work.Create_Bone_Chain_EndsWith_Result);
		URigVMNativized::Copy(Work.Create_Bone_Chain_EndsWith_Result, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Condition);
		// Jump Forward: Nothing to do here
		{ // Dispatch: Invoke_RigVMDispatch_If_012
			static const FName DispatchName_1021(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FName,False:FName,Result:FName"));
			const FRigVMFunction* DispatchFn_1021 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1021);
			if (!ensureMsgf(DispatchFn_1021 && DispatchFn_1021->Factory && DispatchFn_1021->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FName,False:FName,Result:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_If_012_Condition_1021_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_If_012_Condition));
			static const FProperty* Invoke_RigVMDispatch_If_012_Result_1021_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_If_012_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_1021;
			MemoryHandles_1021.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Condition), Invoke_RigVMDispatch_If_012_Condition_1021_Prop, nullptr));
			MemoryHandles_1021.Add(Lazy_True_1021_1.GetMemoryHandle());
			MemoryHandles_1021.Add(Lazy_False_1021_2.GetMemoryHandle());
			MemoryHandles_1021.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Result), Invoke_RigVMDispatch_If_012_Result_1021_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1021;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1021(ExtendedExecuteContext.Factory, DispatchFn_1021->Factory);
			(*DispatchFn_1021->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1021, Predicates_1021);
		}
		FRigUnit_HierarchyAddBone::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Element, Literals::AimAt_GetTransform_Space, Parent, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Result, Work.Create_Bone_Chain_HierarchyAddBone_Item);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_027
			static const FName DispatchName_1023(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32"));
			const FRigVMFunction* DispatchFn_1023 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1023);
			if (!ensureMsgf(DispatchFn_1023 && DispatchFn_1023->Factory && DispatchFn_1023->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_027_Array_1023_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_027_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_027_Element_1023_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_027_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_027_Index_1023_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_027_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1023;
			MemoryHandles_1023.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayAdd_027_Array_1023_Prop, nullptr));
			MemoryHandles_1023.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_HierarchyAddBone_Item), Invoke_RigVMDispatch_ArrayAdd_027_Element_1023_Prop, nullptr));
			MemoryHandles_1023.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_Add_Index), Invoke_RigVMDispatch_ArrayAdd_027_Index_1023_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1023;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1023(ExtendedExecuteContext.Factory, DispatchFn_1023->Factory);
			(*DispatchFn_1023->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1023, Predicates_1023);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0187_True = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Name, Literals::Create_Bone_Chain_Concat_Concat_B, Work.Create_Bone_Chain_Concat_1_Concat_Result);
		if (const ERigVMExecuteResult BlockResult = RunBlock_0249_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_1_Concat_Result, Work.Create_Bone_Chain_DISPATCH_RigDispatch_FromString_Result, Work.Create_Bone_Chain_Concat_1_Concat_1_Result);
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_1_Concat_1_Result, Literals::Add_Null_Above_Replace_New, Work.Create_Bone_Chain_Concat_1_Concat_2_Result);
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_1_Concat_2_Result, Literals::Create_Bone_Chain_Concat_1_Concat_3_B, Work.Create_Bone_Chain_Concat_1_Concat_3_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0188_False = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0248_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0189_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		// {"BlockIndex":191,"LazyValueName":"True_1035_1","NativeType":"FRigElementKey","Operand":{"CallableArgumentName":"Parent","Direction":"Input","NativeType":"FRigElementKey","Type":"Work"}}
		static const FProperty* Lazy_True_1035_1_Property = FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties, True_1035_1));
		TRigVMNativizedLazyValue<FRigElementKey> Lazy_True_1035_1(Parent, Lazy_True_1035_1_Property);
		// {"BlockIndex":192,"LazyValueName":"False_1035_2","NativeType":"FRigElementKey","Operand":{"Direction":"Input","NativeType":"FRigElementKey","Property":978,"Type":"Work"}}
		static const FProperty* Lazy_False_1035_2_Property = FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_LazyProperties, False_1035_2));
		TRigVMNativizedLazyValue<FRigElementKey> Lazy_False_1035_2(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_1_Element, Lazy_False_1035_2_Property, 192, [&]() -> ERigVMExecuteResult
		{ 
			return RunBlock_0192_False();
		});
		ExtendedExecuteContext.BeginLoopSlice(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Count, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_008
			static const FName DispatchName_1030(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_1030 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1030);
			if (!ensureMsgf(DispatchFn_1030 && DispatchFn_1030->Factory && DispatchFn_1030->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_A_1030_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_B_1030_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_008_Result_1030_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1030;
			MemoryHandles_1030.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Index), Invoke_RigVMDispatch_CoreEquals_008_A_1030_Prop, nullptr));
			MemoryHandles_1030.Add(FRigVMMemoryHandle((uint8*)&(Literals::Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Index), Invoke_RigVMDispatch_CoreEquals_008_B_1030_Prop, nullptr));
			MemoryHandles_1030.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_CoreEquals_1_1_1_Result), Invoke_RigVMDispatch_CoreEquals_008_Result_1030_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1030;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1030(ExtendedExecuteContext.Factory, DispatchFn_1030->Factory);
			(*DispatchFn_1030->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1030, Predicates_1030);
		}
		URigVMNativized::Copy(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_CoreEquals_1_1_1_Result, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Condition);
		// Jump Forward: Nothing to do here
		{ // Dispatch: Invoke_RigVMDispatch_If_011
			static const FName DispatchName_1035(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FRigElementKey,False:FRigElementKey,Result:FRigElementKey"));
			const FRigVMFunction* DispatchFn_1035 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1035);
			if (!ensureMsgf(DispatchFn_1035 && DispatchFn_1035->Factory && DispatchFn_1035->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FRigElementKey,False:FRigElementKey,Result:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_If_011_Condition_1035_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_If_011_Condition));
			static const FProperty* Invoke_RigVMDispatch_If_011_Result_1035_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_If_011_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_1035;
			MemoryHandles_1035.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Condition), Invoke_RigVMDispatch_If_011_Condition_1035_Prop, nullptr));
			MemoryHandles_1035.Add(Lazy_True_1035_1.GetMemoryHandle());
			MemoryHandles_1035.Add(Lazy_False_1035_2.GetMemoryHandle());
			MemoryHandles_1035.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Result), Invoke_RigVMDispatch_If_011_Result_1035_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1035;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1035(ExtendedExecuteContext.Factory, DispatchFn_1035->Factory);
			(*DispatchFn_1035->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1035, Predicates_1035);
		}
		FRigUnit_SetDefaultParent::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Element, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Result);
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0192_False = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Index, Literals::TwistBones_MathIntSub_B, Work.Create_Bone_Chain_Subtract_1_1_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_003
			static const FName DispatchName_1034(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_1034 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1034);
			if (!ensureMsgf(DispatchFn_1034 && DispatchFn_1034->Factory && DispatchFn_1034->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1034_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1034_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1034_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_1034;
			MemoryHandles_1034.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array_1034_Prop, nullptr));
			MemoryHandles_1034.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_Subtract_1_1_1_Result), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index_1034_Prop, nullptr));
			MemoryHandles_1034.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_1_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element_1034_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1034;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1034(ExtendedExecuteContext.Factory, DispatchFn_1034->Factory);
			(*DispatchFn_1034->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1034, Predicates_1034);
		}
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0193_True = [&]() -> ERigVMExecuteResult { 
		FRigUnit_Orient_Bones_38a0dbcb_d70e04fd::StaticExecute(ExecuteContext, Bones, Primary_Axis, Secondary_Axis, Debug, Kind, Work.Orient_Bones_38a0dbcb_d70e04fd_Work_1042);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0194_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0248_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[248].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Name, Literals::Create_Bone_Chain_Concat_Concat_B, Work.Create_Bone_Chain_Concat_Concat_Result);
		if (const ERigVMExecuteResult BlockResult = RunBlock_0249_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_Concat_Result, Work.Create_Bone_Chain_DISPATCH_RigDispatch_FromString_Result, Work.Create_Bone_Chain_Concat_Concat_1_Result);
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_Concat_1_Result, Literals::Create_Bone_Chain_Concat_Concat_B, Work.Create_Bone_Chain_Concat_Concat_2_Result);
		FRigVMFunction_NameConcat::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Concat_Concat_2_Result, Optional_Suffix, Work.Create_Bone_Chain_Concat_Concat_3_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0249_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[249].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		FRigVMFunction_MathIntAdd::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Index, Literals::TwistBones_MathIntSub_B, Work.Create_Bone_Chain_Add_1_Result);
		FRigVMFunction_StringPadInteger::StaticExecute(ExecuteContext, Work.Create_Bone_Chain_Add_1_Result, Literals::Create_Bone_Chain_RigVMFunction_StringPadInteger_Digits, Work.Create_Bone_Chain_RigVMFunction_StringPadInteger_Result);
		{ // Dispatch: Invoke_RigDispatch_FromString_039
			static const FName DispatchName_1053(TEXT("DISPATCH_RigDispatch_FromString::String:FString,Result:FName"));
			const FRigVMFunction* DispatchFn_1053 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1053);
			if (!ensureMsgf(DispatchFn_1053 && DispatchFn_1053->Factory && DispatchFn_1053->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_FromString::String:FString,Result:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigDispatch_FromString_039_String_1053_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigDispatch_FromString_039_String));
			static const FProperty* Invoke_RigDispatch_FromString_039_Result_1053_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigDispatch_FromString_039_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_1053;
			MemoryHandles_1053.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_RigVMFunction_StringPadInteger_Result), Invoke_RigDispatch_FromString_039_String_1053_Prop, nullptr));
			MemoryHandles_1053.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigDispatch_FromString_Result), Invoke_RigDispatch_FromString_039_Result_1053_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_1053;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1053(ExtendedExecuteContext.Factory, DispatchFn_1053->Factory);
			(*DispatchFn_1053->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1053, Predicates_1053);
		}
		return ERigVMExecuteResult::Succeeded;
	};
	URigVMNativized::Copy(Literals::LocalVariableDefault__Clamp_Array_final_array, Bones);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_022
		static const FName DispatchName_1006(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FRigElementKey>"));
		const FRigVMFunction* DispatchFn_1006 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1006);
		if (!ensureMsgf(DispatchFn_1006 && DispatchFn_1006->Factory && DispatchFn_1006->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FRigElementKey>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_022_Array_1006_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_022_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_1006;
		MemoryHandles_1006.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayReset_022_Array_1006_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1006;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1006(ExtendedExecuteContext.Factory, DispatchFn_1006->Factory);
		(*DispatchFn_1006->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1006, Predicates_1006);
	}
	Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	while(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_001
		static const FName DispatchName_1008(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FTransform>,Element:FTransform,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_1008 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1008);
		if (!ensureMsgf(DispatchFn_1008 && DispatchFn_1008->Factory && DispatchFn_1008->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FTransform>,Element:FTransform,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_001_Array_1008_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_001_Element_1008_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_001_Index_1008_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_001_Count_1008_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_001_Ratio_1008_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_001_BlockToRun_1008_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_1008;
		MemoryHandles_1008.Add(FRigVMMemoryHandle((uint8*)&(Transforms), Invoke_RigVMDispatch_ArrayIterator_001_Array_1008_Prop, nullptr));
		MemoryHandles_1008.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Element), Invoke_RigVMDispatch_ArrayIterator_001_Element_1008_Prop, nullptr));
		MemoryHandles_1008.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Index), Invoke_RigVMDispatch_ArrayIterator_001_Index_1008_Prop, nullptr));
		MemoryHandles_1008.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Count), Invoke_RigVMDispatch_ArrayIterator_001_Count_1008_Prop, nullptr));
		MemoryHandles_1008.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Ratio), Invoke_RigVMDispatch_ArrayIterator_001_Ratio_1008_Prop, nullptr));
		MemoryHandles_1008.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_001_BlockToRun_1008_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1008;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1008(ExtendedExecuteContext.Factory, DispatchFn_1008->Factory);
		(*DispatchFn_1008->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1008, Predicates_1008);
	}
	if(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0185_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
	while(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_1027(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_1027 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1027);
		if (!ensureMsgf(DispatchFn_1027 && DispatchFn_1027->Factory && DispatchFn_1027->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_1027_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_1027_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_1027_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_1027_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1027_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1027_Prop = FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Create_Bone_Chain_f5195166_52799948_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_1027;
		MemoryHandles_1027.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_000_Array_1027_Prop, nullptr));
		MemoryHandles_1027.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_1027_Prop, nullptr));
		MemoryHandles_1027.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_1027_Prop, nullptr));
		MemoryHandles_1027.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_1027_Prop, nullptr));
		MemoryHandles_1027.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_1027_Prop, nullptr));
		MemoryHandles_1027.Add(FRigVMMemoryHandle((uint8*)&(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_1027_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1027;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1027(ExtendedExecuteContext.Factory, DispatchFn_1027->Factory);
		(*DispatchFn_1027->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1027, Predicates_1027);
	}
	if(Work.Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0189_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	Work.Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	while(Work.Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Enable_Orient_Bones, Work.Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun);
	if(Work.Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun == FLazyName(TEXT("True")))
	{
		if (RunBlock_0193_True() != ERigVMExecuteResult::Succeeded) return;
	}
	if(Work.Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun == FLazyName(TEXT("False")))
	{
		if (RunBlock_0194_False() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	// Jump Forward: Nothing to do here
}
