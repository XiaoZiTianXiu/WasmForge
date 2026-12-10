// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "GetTransforms_c7ce343c_1dab0d31_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GetTransforms_c7ce343c_1dab0d31_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for GetTransforms_c7ce343c_1dab0d31. Safe to call multiple times.
void GetTransforms_c7ce343c_1dab0d31_Literals::InitializeLiterals()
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

// Initializes work memory defaults for GetTransforms_c7ce343c_1dab0d31. Safe to call multiple times.
void FRigUnit_GetTransforms_c7ce343c_1dab0d31_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	GetTransforms_ArrayIterator_3_Element.Type = ERigElementType::None;
	GetTransforms_ArrayIterator_3_Element.Name = TEXT("");
	GetTransforms_GetTransform_CachedIndex.SetNum(1);
	GetTransforms_ArrayIterator_3_BlockToRun = NAME_None;
	Frame.LazyBranchExecuteState.SetNumZeroed(74);
}

void FRigUnit_GetTransforms_c7ce343c_1dab0d31_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayIterator_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayIterator_3_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayIterator_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayIterator_3_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayAdd_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, GetTransforms_ArrayIterator_3_Count);
}

const FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FRigElementKey& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(*const_cast<FRigUnit_AimConstraint_WorldUp*>(&Value_0));
}

FRigElementKey& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0.Space;
	return Value_1;
}

const FRigElementKey& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FFilterOptionPerAxis& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_TranslationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.TranslationFilter;
	return Value_1;
}

const FFilterOptionPerAxis& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0)
{ 
	return Resolve_PropertyPath_FTransformFilter_RotationFilter(*const_cast<FTransformFilter*>(&Value_0));
}

FFilterOptionPerAxis& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0)
{ 
	FFilterOptionPerAxis& Value_1 = Value_0.RotationFilter;
	return Value_1;
}

const FQuat& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FName& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const float& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const FRigElementKey& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const float& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

float& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[1];
	float& Value_2 = Value_1.Weight;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const EControlRigVectorKind& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

EControlRigVectorKind& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0)
{ 
	EControlRigVectorKind& Value_1 = Value_0.Kind;
	return Value_1;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

double& FRigUnit_GetTransforms_c7ce343c_1dab0d31::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	double& Value_2 = Value_1.Z;
	return Value_2;
}

// /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:GetTransforms
FRigUnit_GetTransforms_c7ce343c_1dab0d31_Execute()
{ 
	namespace Literals = GetTransforms_c7ce343c_1dab0d31_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0073_ExecuteContext;
	RunBlock_0073_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.GetTransforms_ArrayIterator_3_Count, Work.GetTransforms_ArrayIterator_3_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.GetTransforms_ArrayIterator_3_Element, Literals::AimAt_GetTransform_Space, Literals::AimAt_GetTransform_bInitial, Work.GetTransforms_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.GetTransforms_GetTransform_CachedIndex));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_024
			static const FName DispatchName_434(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32"));
			const FRigVMFunction* DispatchFn_434 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_434);
			if (!ensureMsgf(DispatchFn_434 && DispatchFn_434->Factory && DispatchFn_434->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_024_Array_434_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_024_Element_434_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_024_Index_434_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_434;
			MemoryHandles_434.Add(FRigVMMemoryHandle((uint8*)&(transforms), Invoke_RigVMDispatch_ArrayAdd_024_Array_434_Prop, nullptr));
			MemoryHandles_434.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_GetTransform_Transform), Invoke_RigVMDispatch_ArrayAdd_024_Element_434_Prop, nullptr));
			MemoryHandles_434.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_Index), Invoke_RigVMDispatch_ArrayAdd_024_Index_434_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_434;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_434(ExtendedExecuteContext.Factory, DispatchFn_434->Factory);
			(*DispatchFn_434->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_434, Predicates_434);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.GetTransforms_GetTransform_Transform), Work.GetTransforms_ArrayAdd_1_Element);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_025
			static const FName DispatchName_436(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32"));
			const FRigVMFunction* DispatchFn_436 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_436);
			if (!ensureMsgf(DispatchFn_436 && DispatchFn_436->Factory && DispatchFn_436->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_025_Array_436_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_025_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_025_Element_436_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_025_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_025_Index_436_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_025_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_436;
			MemoryHandles_436.Add(FRigVMMemoryHandle((uint8*)&(rotations), Invoke_RigVMDispatch_ArrayAdd_025_Array_436_Prop, nullptr));
			MemoryHandles_436.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_1_Element), Invoke_RigVMDispatch_ArrayAdd_025_Element_436_Prop, nullptr));
			MemoryHandles_436.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_1_Index), Invoke_RigVMDispatch_ArrayAdd_025_Index_436_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_436;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_436(ExtendedExecuteContext.Factory, DispatchFn_436->Factory);
			(*DispatchFn_436->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_436, Predicates_436);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.GetTransforms_GetTransform_Transform), Work.GetTransforms_ArrayAdd_3_Element);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_026
			static const FName DispatchName_438(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32"));
			const FRigVMFunction* DispatchFn_438 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_438);
			if (!ensureMsgf(DispatchFn_438 && DispatchFn_438->Factory && DispatchFn_438->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_026_Array_438_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_026_Element_438_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_026_Index_438_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_438;
			MemoryHandles_438.Add(FRigVMMemoryHandle((uint8*)&(positions), Invoke_RigVMDispatch_ArrayAdd_026_Array_438_Prop, nullptr));
			MemoryHandles_438.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_3_Element), Invoke_RigVMDispatch_ArrayAdd_026_Element_438_Prop, nullptr));
			MemoryHandles_438.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_3_Index), Invoke_RigVMDispatch_ArrayAdd_026_Index_438_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_438;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_438(ExtendedExecuteContext.Factory, DispatchFn_438->Factory);
			(*DispatchFn_438->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_438, Predicates_438);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Scale3D(Work.GetTransforms_GetTransform_Transform), Work.GetTransforms_ArrayAdd_2_Element);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_026
			static const FName DispatchName_440(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32"));
			const FRigVMFunction* DispatchFn_440 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_440);
			if (!ensureMsgf(DispatchFn_440 && DispatchFn_440->Factory && DispatchFn_440->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_026_Array_440_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_026_Element_440_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_026_Index_440_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_440;
			MemoryHandles_440.Add(FRigVMMemoryHandle((uint8*)&(scales), Invoke_RigVMDispatch_ArrayAdd_026_Array_440_Prop, nullptr));
			MemoryHandles_440.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_2_Element), Invoke_RigVMDispatch_ArrayAdd_026_Element_440_Prop, nullptr));
			MemoryHandles_440.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayAdd_2_Index), Invoke_RigVMDispatch_ArrayAdd_026_Index_440_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_440;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_440(ExtendedExecuteContext.Factory, DispatchFn_440->Factory);
			(*DispatchFn_440->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_440, Predicates_440);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	URigVMNativized::Copy(Literals::LocalVariableDefault__GetTransforms_transformArray, transforms);
	URigVMNativized::Copy(Literals::LocalVariableDefault__GetTransforms_posArray, positions);
	URigVMNativized::Copy(Literals::LocalVariableDefault__GetTransforms_rotArray, rotations);
	URigVMNativized::Copy(Literals::LocalVariableDefault__GetTransforms_posArray, scales);
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_019
		static const FName DispatchName_425(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>"));
		const FRigVMFunction* DispatchFn_425 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_425);
		if (!ensureMsgf(DispatchFn_425 && DispatchFn_425->Factory && DispatchFn_425->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_019_Array_425_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_019_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_425;
		MemoryHandles_425.Add(FRigVMMemoryHandle((uint8*)&(transforms), Invoke_RigVMDispatch_ArrayReset_019_Array_425_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_425;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_425(ExtendedExecuteContext.Factory, DispatchFn_425->Factory);
		(*DispatchFn_425->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_425, Predicates_425);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_020
		static const FName DispatchName_426(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>"));
		const FRigVMFunction* DispatchFn_426 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_426);
		if (!ensureMsgf(DispatchFn_426 && DispatchFn_426->Factory && DispatchFn_426->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_020_Array_426_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_020_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_426;
		MemoryHandles_426.Add(FRigVMMemoryHandle((uint8*)&(positions), Invoke_RigVMDispatch_ArrayReset_020_Array_426_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_426;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_426(ExtendedExecuteContext.Factory, DispatchFn_426->Factory);
		(*DispatchFn_426->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_426, Predicates_426);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_021
		static const FName DispatchName_427(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>"));
		const FRigVMFunction* DispatchFn_427 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_427);
		if (!ensureMsgf(DispatchFn_427 && DispatchFn_427->Factory && DispatchFn_427->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_021_Array_427_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_021_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_427;
		MemoryHandles_427.Add(FRigVMMemoryHandle((uint8*)&(rotations), Invoke_RigVMDispatch_ArrayReset_021_Array_427_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_427;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_427(ExtendedExecuteContext.Factory, DispatchFn_427->Factory);
		(*DispatchFn_427->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_427, Predicates_427);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_020
		static const FName DispatchName_428(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>"));
		const FRigVMFunction* DispatchFn_428 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_428);
		if (!ensureMsgf(DispatchFn_428 && DispatchFn_428->Factory && DispatchFn_428->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_020_Array_428_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_020_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_428;
		MemoryHandles_428.Add(FRigVMMemoryHandle((uint8*)&(scales), Invoke_RigVMDispatch_ArrayReset_020_Array_428_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_428;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_428(ExtendedExecuteContext.Factory, DispatchFn_428->Factory);
		(*DispatchFn_428->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_428, Predicates_428);
	}
	Work.GetTransforms_ArrayIterator_3_BlockToRun = NAME_None;
	while(Work.GetTransforms_ArrayIterator_3_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_000
		static const FName DispatchName_430(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_430 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_430);
		if (!ensureMsgf(DispatchFn_430 && DispatchFn_430->Factory && DispatchFn_430->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Array_430_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Element_430_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Index_430_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Count_430_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_Ratio_430_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_430_Prop = FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_GetTransforms_c7ce343c_1dab0d31_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_430;
		MemoryHandles_430.Add(FRigVMMemoryHandle((uint8*)&(Items), Invoke_RigVMDispatch_ArrayIterator_000_Array_430_Prop, nullptr));
		MemoryHandles_430.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayIterator_3_Element), Invoke_RigVMDispatch_ArrayIterator_000_Element_430_Prop, nullptr));
		MemoryHandles_430.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayIterator_3_Index), Invoke_RigVMDispatch_ArrayIterator_000_Index_430_Prop, nullptr));
		MemoryHandles_430.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayIterator_3_Count), Invoke_RigVMDispatch_ArrayIterator_000_Count_430_Prop, nullptr));
		MemoryHandles_430.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayIterator_3_Ratio), Invoke_RigVMDispatch_ArrayIterator_000_Ratio_430_Prop, nullptr));
		MemoryHandles_430.Add(FRigVMMemoryHandle((uint8*)&(Work.GetTransforms_ArrayIterator_3_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun_430_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_430;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_430(ExtendedExecuteContext.Factory, DispatchFn_430->Factory);
		(*DispatchFn_430->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_430, Predicates_430);
	}
	if(Work.GetTransforms_ArrayIterator_3_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0073_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
}
