// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "Control_Stack_at_Item_9ba18fc2_dee584a8_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Control_Stack_at_Item_9ba18fc2_dee584a8_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for Control_Stack_at_Item_9ba18fc2_dee584a8. Safe to call multiple times.
void Control_Stack_at_Item_9ba18fc2_dee584a8_Literals::InitializeLiterals()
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

// Initializes work memory defaults for Control_Stack_at_Item_9ba18fc2_dee584a8. Safe to call multiple times.
void FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	Control_Stack_at_Item_GetTransform_1_CachedIndex.SetNum(1);
	Control_Stack_at_Item_If_False = NAME_None;
	Control_Stack_at_Item_If_Result = NAME_None;
	Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Success = false;
	Control_Stack_at_Item_If_Condition = false;
	Control_Stack_at_Item_DISPATCH_RigDispatch_CoreNotEquals_Result = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(117);
	Frame.SliceOffsetsPerCallable.SetNumZeroed(23);
}

void FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_If_False);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Item_DISPATCH_RigDispatch_CoreNotEquals_Result);
	Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_591.GetUserDefinedDependencies(OutDependencies);
}

const FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Control Stack at Item
FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_Execute()
{ 
	namespace Literals = Control_Stack_at_Item_9ba18fc2_dee584a8_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0116_False;
	RunBlock_0116_False = [&]() -> ERigVMExecuteResult { 
		URigVMNativized::Copy(Resolve_PropertyPath_FRigElementKey_Name(Item), Work.Control_Stack_at_Item_If_False);
		return ERigVMExecuteResult::Succeeded;
	};
	// {"BlockIndex":115,"LazyValueName":"True_590_1","NativeType":"FName","Operand":{"CallableArgumentName":"Name","Direction":"Input","NativeType":"FName","Type":"Work"}}
	static const FProperty* Lazy_True_590_1_Property = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_LazyProperties, True_590_1));
	TRigVMNativizedLazyValue<FName> Lazy_True_590_1(Name, Lazy_True_590_1_Property);
	// {"BlockIndex":116,"LazyValueName":"False_590_2","NativeType":"FName","Operand":{"Direction":"Input","NativeType":"FName","Property":556,"Type":"Work"}}
	static const FProperty* Lazy_False_590_2_Property = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_LazyProperties, False_590_2));
	TRigVMNativizedLazyValue<FName> Lazy_False_590_2(Work.Control_Stack_at_Item_If_False, Lazy_False_590_2_Property, 116, [&]() -> ERigVMExecuteResult
	{
		return RunBlock_0116_False();
	});
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	FRigUnit_GetTransform::StaticExecute(ExecuteContext, Item, Literals::AimAt_GetTransform_Space, Literals::ColorizeControls_GetTransform_2_bInitial, Work.Control_Stack_at_Item_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.Control_Stack_at_Item_GetTransform_1_CachedIndex));
	{ // Dispatch: Invoke_RigVMDispatch_CoreNotEquals_032
		static const FName DispatchName_586(TEXT("DISPATCH_RigVMDispatch_CoreNotEquals::A:FName,B:FName,Result:bool"));
		const FRigVMFunction* DispatchFn_586 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_586);
		if (!ensureMsgf(DispatchFn_586 && DispatchFn_586->Factory && DispatchFn_586->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreNotEquals::A:FName,B:FName,Result:bool' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_CoreNotEquals_032_A_586_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigVMDispatch_CoreNotEquals_032_A));
		static const FProperty* Invoke_RigVMDispatch_CoreNotEquals_032_B_586_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigVMDispatch_CoreNotEquals_032_B));
		static const FProperty* Invoke_RigVMDispatch_CoreNotEquals_032_Result_586_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigVMDispatch_CoreNotEquals_032_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_586;
		MemoryHandles_586.Add(FRigVMMemoryHandle((uint8*)&(Name), Invoke_RigVMDispatch_CoreNotEquals_032_A_586_Prop, nullptr));
		MemoryHandles_586.Add(FRigVMMemoryHandle((uint8*)&(Literals::Add_Null_Above_Replace_New), Invoke_RigVMDispatch_CoreNotEquals_032_B_586_Prop, nullptr));
		MemoryHandles_586.Add(FRigVMMemoryHandle((uint8*)&(Work.Control_Stack_at_Item_DISPATCH_RigDispatch_CoreNotEquals_Result), Invoke_RigVMDispatch_CoreNotEquals_032_Result_586_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_586;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_586(ExtendedExecuteContext.Factory, DispatchFn_586->Factory);
		(*DispatchFn_586->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_586, Predicates_586);
	}
	URigVMNativized::Copy(Work.Control_Stack_at_Item_DISPATCH_RigDispatch_CoreNotEquals_Result, Work.Control_Stack_at_Item_If_Condition);
	// Jump Forward: Nothing to do here
	{ // Dispatch: Invoke_RigVMDispatch_If_012
		static const FName DispatchName_590(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FName,False:FName,Result:FName"));
		const FRigVMFunction* DispatchFn_590 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_590);
		if (!ensureMsgf(DispatchFn_590 && DispatchFn_590->Factory && DispatchFn_590->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FName,False:FName,Result:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_012_Condition_590_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigVMDispatch_If_012_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_012_Result_590_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigVMDispatch_If_012_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_590;
		MemoryHandles_590.Add(FRigVMMemoryHandle((uint8*)&(Work.Control_Stack_at_Item_If_Condition), Invoke_RigVMDispatch_If_012_Condition_590_Prop, nullptr));
		MemoryHandles_590.Add(Lazy_True_590_1.GetMemoryHandle());
		MemoryHandles_590.Add(Lazy_False_590_2.GetMemoryHandle());
		MemoryHandles_590.Add(FRigVMMemoryHandle((uint8*)&(Work.Control_Stack_at_Item_If_Result), Invoke_RigVMDispatch_If_012_Result_590_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_590;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_590(ExtendedExecuteContext.Factory, DispatchFn_590->Factory);
		(*DispatchFn_590->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_590, Predicates_590);
	}
	FRigUnit_Control_Stack_at_Position_c073e5b5_d7bcefe2::StaticExecute(ExecuteContext, Work.Control_Stack_at_Item_GetTransform_1_Transform, Parent, Work.Control_Stack_at_Item_If_Result, Settings, Add_Null, Add_Bottom_Null, Add_Secondary_Control, Secondary_Settings, Control, Null, Secondary, Bottom_Null, Control_Suffix, Null_Suffix, Zero_Controls, Orient_to_World, Tag_Controls, Work.Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_591);
	{ // Dispatch: Invoke_RigDispatch_SetMetadata_029
		static const FName DispatchName_592(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FRigElementKey,Success:bool"));
		const FRigVMFunction* DispatchFn_592 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_592);
		if (!ensureMsgf(DispatchFn_592 && DispatchFn_592->Factory && DispatchFn_592->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FRigElementKey,Success:bool' not found or invalid"))) return;
		static const FProperty* Invoke_RigDispatch_SetMetadata_029_Item_592_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Item));
		static const FProperty* Invoke_RigDispatch_SetMetadata_029_Name_592_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Name));
		static const FProperty* Invoke_RigDispatch_SetMetadata_029_NameSpace_592_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_NameSpace));
		static const FProperty* Invoke_RigDispatch_SetMetadata_029_Cache_592_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Cache));
		static const FProperty* Invoke_RigDispatch_SetMetadata_029_Value_592_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Value));
		static const FProperty* Invoke_RigDispatch_SetMetadata_029_Success_592_Prop = FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_Control_Stack_at_Item_9ba18fc2_dee584a8_DispatchProperties, Invoke_RigDispatch_SetMetadata_029_Success));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_592;
		MemoryHandles_592.Add(FRigVMMemoryHandle((uint8*)&(Control), Invoke_RigDispatch_SetMetadata_029_Item_592_Prop, nullptr));
		MemoryHandles_592.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Name), Invoke_RigDispatch_SetMetadata_029_Name_592_Prop, nullptr));
		MemoryHandles_592.Add(FRigVMMemoryHandle((uint8*)&(Literals::Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace), Invoke_RigDispatch_SetMetadata_029_NameSpace_592_Prop, nullptr));
		MemoryHandles_592.Add(FRigVMMemoryHandle((uint8*)&(Work.Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Cache), Invoke_RigDispatch_SetMetadata_029_Cache_592_Prop, nullptr));
		MemoryHandles_592.Add(FRigVMMemoryHandle((uint8*)&(Item), Invoke_RigDispatch_SetMetadata_029_Value_592_Prop, nullptr));
		MemoryHandles_592.Add(FRigVMMemoryHandle((uint8*)&(Work.Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Success), Invoke_RigDispatch_SetMetadata_029_Success_592_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_592;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_592(ExtendedExecuteContext.Factory, DispatchFn_592->Factory);
		(*DispatchFn_592->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_592, Predicates_592);
	}
}
