// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "SplineIK_523edc0b_8a005271_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SplineIK_523edc0b_8a005271_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for SplineIK_523edc0b_8a005271. Safe to call multiple times.
void SplineIK_523edc0b_8a005271_Literals::InitializeLiterals()
{
	if (bLiteralsInitialized) return;
	bLiteralsInitialized = true;

	SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings.bEnabled = false;
	SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings.Scale = 1.000000f;
	SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings.CurveColor = FLinearColor(1.000000f,1.000000f,0.000000f,1.000000f);
	SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings.SegmentsColor = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
	SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	SplineIK_AimBoneMath_DebugSettings.bEnabled = false;
	SplineIK_AimBoneMath_DebugSettings.Scale = 10.000000f;
	SplineIK_AimBoneMath_DebugSettings.WorldOffset = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
	SplineIK_AimBoneMath_Secondary.Weight = 0.000000f;
	SplineIK_AimBoneMath_Secondary.Axis = FVector(0.000000,0.000000,0.000000);
	SplineIK_AimBoneMath_Secondary.Target = FVector(0.000000,0.000000,0.000000);
	SplineIK_AimBoneMath_Secondary.Kind = EControlRigVectorKind::Location;
	SplineIK_AimBoneMath_Secondary.Space.Type = ERigElementType::Bone;
	SplineIK_AimBoneMath_Secondary.Space.Name = TEXT("");
	SplineIK_DebugTransformMutableItemSpace_2_Space.Type = ERigElementType::Bone;
	SplineIK_DebugTransformMutableItemSpace_2_Space.Name = TEXT("");
	SplineIK_ParentConstraint_Parents.SetNum(1);
	SplineIK_DrawControlRigSpline_1_Color = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
	SplineThrough4Points_ControlRigSplineFromPoints_Points.SetNum(4);
	SplineThrough4Points_ControlRigSplineFromPoints_Points[0] = FVector(0.000000,0.000000,0.000000);
	SplineThrough4Points_ControlRigSplineFromPoints_Points[1] = FVector(0.000000,0.000000,0.000000);
	SplineThrough4Points_ControlRigSplineFromPoints_Points[2] = FVector(0.000000,0.000000,0.000000);
	SplineThrough4Points_ControlRigSplineFromPoints_Points[3] = FVector(0.000000,0.000000,0.000000);
	LocalVariableDefault__SplineIK_aim_transforms.SetNum(1);
	LocalVariableDefault__SplineIK_aim_transforms[0] = FVector(0.000000,0.000000,0.000000);
	SplineIK_ParentConstraint_1_Filter.TranslationFilter.bX = false;
	SplineIK_ParentConstraint_1_Filter.TranslationFilter.bY = false;
	SplineIK_ParentConstraint_1_Filter.TranslationFilter.bZ = false;
	SplineIK_ParentConstraint_1_Filter.RotationFilter.bX = true;
	SplineIK_ParentConstraint_1_Filter.RotationFilter.bY = true;
	SplineIK_ParentConstraint_1_Filter.RotationFilter.bZ = true;
	SplineIK_ParentConstraint_1_Filter.ScaleFilter.bX = true;
	SplineIK_ParentConstraint_1_Filter.ScaleFilter.bY = true;
	SplineIK_ParentConstraint_1_Filter.ScaleFilter.bZ = true;
	SplineIK_ParentConstraint_Filter.TranslationFilter.bX = true;
	SplineIK_ParentConstraint_Filter.TranslationFilter.bY = true;
	SplineIK_ParentConstraint_Filter.TranslationFilter.bZ = true;
	SplineIK_ParentConstraint_Filter.RotationFilter.bX = true;
	SplineIK_ParentConstraint_Filter.RotationFilter.bY = true;
	SplineIK_ParentConstraint_Filter.RotationFilter.bZ = true;
	SplineIK_ParentConstraint_Filter.ScaleFilter.bX = true;
	SplineIK_ParentConstraint_Filter.ScaleFilter.bY = true;
	SplineIK_ParentConstraint_Filter.ScaleFilter.bZ = true;
	SplineIK_DebugTransformMutableItemSpace_2_DebugDrawSettings.DepthPriority = SDPG_Foreground;
	SplineIK_DebugTransformMutableItemSpace_2_DebugDrawSettings.Lifetime = -1.000000f;
	SplineIK_FitChainToSplineCurveItemArray_1_Maximum = 1.000000f;
	SplineIK_DrawControlRigSpline_1_Detail = 16;
	SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision = 12;
	SplineIK_DebugTransformMutableItemSpace_2_Thickness = 0.150000f;
	SplineIK_DebugTransformMutableItemSpace_2_Scale = 10.000000f;
	SplineIK_MathIntLess_B = 4;
	SplineIK_MathIntSub_B = 1;
	SplineThrough3Points_ArraySetAtIndex_2_Index = 2;
	SplineThrough3Points_If_False = 3.000000f;
	SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value = 3;
	SplineIK_ArrayGetAtIndex_2_Index = -1;
	SplineIK_ParentConstraint_AdvancedSettings.InterpolationType = EConstraintInterpType::Average;
	SplineIK_ParentConstraint_AdvancedSettings.RotationOrderForFilter = EEulerRotationOrder::XZY;
	SplineIK_FitChainToSplineCurveItemArray_Alignment = EControlRigCurveAlignment::Front;
	SplineFromItems_GetTransforms_GetTransform_Space = ERigVMTransformSpace::GlobalSpace;
	SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType = ERigVMAnimEasingType::Linear;
	SplineIK_FitChainToSplineCurveItemArray_1_Alignment = EControlRigCurveAlignment::Stretched;
	SplineIK_DebugTransformMutableItemSpace_2_Mode = ERigUnitDebugTransformMode::Axes;
	SplineThrough3Points_ControlRigSplineFromPoints_1_SplineMode = ESplineType::BSpline;
	SplineIK_GetTransformItemArray_bInitial = false;
	SplineFromItems_GetTransforms_GetTransform_bInitial = false;
}

// Initializes work memory defaults for SplineIK_523edc0b_8a005271. Safe to call multiple times.
void FRigUnit_SplineIK_523edc0b_8a005271_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	SplineIK_AimBoneMath_Primary__IO.Weight = 1.000000f;
	SplineIK_AimBoneMath_Primary__IO.Axis = FVector(0.000000,1.000000,0.000000);
	SplineIK_AimBoneMath_Primary__IO.Target = FVector(1.000000,0.000000,0.000000);
	SplineIK_AimBoneMath_Primary__IO.Kind = EControlRigVectorKind::Location;
	SplineIK_AimBoneMath_Primary__IO.Space.Type = ERigElementType::Bone;
	SplineIK_AimBoneMath_Primary__IO.Space.Name = TEXT("");
	SplineIK_ParentConstraint_Parents__IO.SetNum(1);
	SplineIK_ArrayGetAtIndex_1_Element.Type = ERigElementType::None;
	SplineIK_ArrayGetAtIndex_1_Element.Name = TEXT("");
	SplineIK_ParentConstraint_1_Parents__IO.SetNum(1);
	SplineIK_GetTransform_1_CachedIndex.SetNum(1);
	SplineIK_ArrayGetAtIndex_2_Element.Type = ERigElementType::None;
	SplineIK_ArrayGetAtIndex_2_Element.Name = TEXT("");
	SplineIK_ParentConstraint_ChildCache.SetNum(1);
	SplineIK_AimBoneMath_PrimaryCachedSpace.SetNum(1);
	SplineIK_AimBoneMath_SecondaryCachedSpace.SetNum(1);
	SplineIK_ParentConstraint_1_ChildCache.SetNum(1);
	SplineIK_AimBoneMath_bIsInitialized.SetNum(1);
	SplineIK_AimBoneMath_bIsInitialized[0] = false;
	SplineIK_FitChainToSplineCurveItemArray_1_WorkData.SetNum(1);
	SplineIK_FitChainToSplineCurveItemArray_WorkData.SetNum(1);
	SplineIK_ArrayIterator_1_Element.Type = ERigElementType::None;
	SplineIK_ArrayIterator_1_Element.Name = TEXT("");
	SplineIK_GetTransform_CachedIndex.SetNum(1);
	SplineIK_SetTransform_CachedIndex.SetNum(1);
	SplineIK_ArrayIterator_2_Element.Type = ERigElementType::None;
	SplineIK_ArrayIterator_2_Element.Name = TEXT("");
	SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun = NAME_None;
	SplineIK_ArrayIterator_3_BlockToRun = NAME_None;
	SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun = NAME_None;
	SplineIK_Branch_RigVMUnitNode_BlockToRun = NAME_None;
	SplineIK_ArrayIterator_1_BlockToRun = NAME_None;
	SplineIK_Branch_1_RigVMUnitNode_BlockToRun = NAME_None;
	SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun = NAME_None;
	SplineIK_ArrayIterator_2_BlockToRun = NAME_None;
	SplineIK_MathIntLess_Result = false;
	Frame.LazyBranchExecuteState.SetNumZeroed(32);
}

void FRigUnit_SplineIK_523edc0b_8a005271_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_AimBoneMath_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_AimBoneMath_Primary__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_PositionFromControlRigSpline_Position);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ControlRigSplineFromPoints_1_Spline);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__SplineIK_template_spline);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_MathTransformTransformVector_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ControlRigSplineFromPoints_Spline);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ClosestParameterFromControlRigSpline_Position);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ParentConstraint_Parents__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayGetAtIndex_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ParentConstraint_ParentCaches);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ParentConstraint_1_Parents__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ParentConstraint_1_ParentCaches);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayGetAtIndex_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ParentConstraint_ChildCache);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_AimBoneMath_PrimaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_AimBoneMath_SecondaryCachedSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ParentConstraint_1_ChildCache);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__SplineIK_aim_transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_AimBoneMath_bIsInitialized);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_FitChainToSplineCurveItemArray_1_WorkData);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_FitChainToSplineCurveItemArray_WorkData);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__SplineIK_offset_positions);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__SplineIK_template_transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_GetTransformItemArray_Transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_GetTransformItemArray_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_RigVMFunction_MathTransformArrayToSRT_Translations);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_RigVMFunction_MathTransformArrayToSRT_Rotations);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_RigVMFunction_MathTransformArrayToSRT_Scales);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_SetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_3_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_Branch_RigVMUnitNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_Branch_1_RigVMUnitNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_MathIntSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ClosestParameterFromControlRigSpline_U);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_3_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_3_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayIterator_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_1_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_ArrayGetNum_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_MathIntEquals_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineIK_MathIntLess_Result);
}

const FQuat& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FRigElementKey& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__0(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__0(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__0(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[0];
	return Value_1;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	return Value_1;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__1_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	return Value_1;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__2_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__3(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__3(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineIK_523edc0b_8a005271::Resolve_PropertyPath_TArray_FVector__3(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[3];
	return Value_1;
}

// /ControlRigSpline/SplineFunctionLibrary/SplineFunctionLibrary.SplineFunctionLibrary_C:SplineIK
FRigUnit_SplineIK_523edc0b_8a005271_Execute()
{ 
	namespace Literals = SplineIK_523edc0b_8a005271_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0002_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0003_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0005_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0007_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0008_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0010_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0011_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0013_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0015_ExecuteContext;
	TFunction<ERigVMExecuteResult()> RunBlock_0017_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0018_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0020_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0021_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0030_RunInstructions;
	TFunction<ERigVMExecuteResult()> RunBlock_0031_RunInstructions;
	RunBlock_0002_True = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0003_False = [&]() -> ERigVMExecuteResult { 
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		FRigUnit_GetTransformItemArray::StaticExecute(ExecuteContext, Controls, Literals::SplineFromItems_GetTransforms_GetTransform_Space, Literals::SplineIK_GetTransformItemArray_bInitial, Work.SplineIK_GetTransformItemArray_Transforms, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_GetTransformItemArray_CachedIndex));
		FRigVMFunction_MathTransformArrayToSRT::StaticExecute(ExecuteContext, Work.SplineIK_GetTransformItemArray_Transforms, Work.SplineIK_RigVMFunction_MathTransformArrayToSRT_Translations, Work.SplineIK_RigVMFunction_MathTransformArrayToSRT_Rotations, Work.SplineIK_RigVMFunction_MathTransformArrayToSRT_Scales);
		FRigUnit_ControlRigSplineFromPoints::StaticExecute(ExecuteContext, Work.SplineIK_RigVMFunction_MathTransformArrayToSRT_Translations, Spline_Mode, Literals::SplineIK_GetTransformItemArray_bInitial, Samples_Per_Segment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Work.SplineIK_ControlRigSplineFromPoints_1_Spline);
		URigVMNativized::Copy(Work.SplineIK_ControlRigSplineFromPoints_1_Spline, Work.LocalVariable__SplineIK_template_spline);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayClone_4531
			static const FName DispatchName_35(TEXT("DISPATCH_RigVMDispatch_ArrayClone::Array:TArray<bool>,Clone:TArray<bool>"));
			const FRigVMFunction* DispatchFn_35 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_35);
			if (!ensureMsgf(DispatchFn_35 && DispatchFn_35->Factory && DispatchFn_35->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayClone::Array:TArray<bool>,Clone:TArray<bool>' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayClone_4531_Array_35_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayClone_4531_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayClone_4531_Clone_35_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayClone_4531_Clone));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_35;
			MemoryHandles_35.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_GetTransformItemArray_Transforms), Invoke_RigVMDispatch_ArrayClone_4531_Array_35_Prop, nullptr));
			MemoryHandles_35.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_template_transforms), Invoke_RigVMDispatch_ArrayClone_4531_Clone_35_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_35;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_35(ExtendedExecuteContext.Factory, DispatchFn_35->Factory);
			(*DispatchFn_35->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_35, Predicates_35);
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_009
			static const FName DispatchName_37(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FTransform>,Num:int32"));
			const FRigVMFunction* DispatchFn_37 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_37);
			if (!ensureMsgf(DispatchFn_37 && DispatchFn_37->Factory && DispatchFn_37->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FTransform>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_009_Array_37_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_009_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_009_Num_37_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_009_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_37;
			MemoryHandles_37.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_template_transforms), Invoke_RigVMDispatch_ArrayGetNum_009_Array_37_Prop, nullptr));
			MemoryHandles_37.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_1_Num), Invoke_RigVMDispatch_ArrayGetNum_009_Num_37_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_37;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_37(ExtendedExecuteContext.Factory, DispatchFn_37->Factory);
			(*DispatchFn_37->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_37, Predicates_37);
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArraySetNum_011
			static const FName DispatchName_38(TEXT("DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32"));
			const FRigVMFunction* DispatchFn_38 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_38);
			if (!ensureMsgf(DispatchFn_38 && DispatchFn_38->Factory && DispatchFn_38->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Array_38_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Array));
			static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Num_38_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_38;
			MemoryHandles_38.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_offset_positions), Invoke_RigVMDispatch_ArraySetNum_011_Array_38_Prop, nullptr));
			MemoryHandles_38.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_1_Num), Invoke_RigVMDispatch_ArraySetNum_011_Num_38_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_38;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_38(ExtendedExecuteContext.Factory, DispatchFn_38->Factory);
			(*DispatchFn_38->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_38, Predicates_38);
		}
		Work.SplineIK_ArrayIterator_3_BlockToRun = NAME_None;
		while(Work.SplineIK_ArrayIterator_3_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_004
				static const FName DispatchName_40(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FTransform>,Element:FTransform,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_40 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_40);
				if (!ensureMsgf(DispatchFn_40 && DispatchFn_40->Factory && DispatchFn_40->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FTransform>,Element:FTransform,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_004_Array_40_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_004_Element_40_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_004_Index_40_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_004_Count_40_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_004_Ratio_40_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_004_BlockToRun_40_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_40;
				MemoryHandles_40.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_template_transforms), Invoke_RigVMDispatch_ArrayIterator_004_Array_40_Prop, nullptr));
				MemoryHandles_40.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_3_Element), Invoke_RigVMDispatch_ArrayIterator_004_Element_40_Prop, nullptr));
				MemoryHandles_40.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_3_Index), Invoke_RigVMDispatch_ArrayIterator_004_Index_40_Prop, nullptr));
				MemoryHandles_40.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_3_Count), Invoke_RigVMDispatch_ArrayIterator_004_Count_40_Prop, nullptr));
				MemoryHandles_40.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_3_Ratio), Invoke_RigVMDispatch_ArrayIterator_004_Ratio_40_Prop, nullptr));
				MemoryHandles_40.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_3_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_004_BlockToRun_40_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_40;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_40(ExtendedExecuteContext.Factory, DispatchFn_40->Factory);
				(*DispatchFn_40->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_40, Predicates_40);
			}
			if(Work.SplineIK_ArrayIterator_3_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0005_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		Work.SplineIK_Branch_RigVMUnitNode_BlockToRun = NAME_None;
		while(Work.SplineIK_Branch_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Stretch, Work.SplineIK_Branch_RigVMUnitNode_BlockToRun);
			if(Work.SplineIK_Branch_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0007_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.SplineIK_Branch_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0008_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		FRigUnit_ControlRigSplineFromPoints::StaticExecute(ExecuteContext, Work.LocalVariable__SplineIK_offset_positions, Spline_Mode, Literals::SplineIK_GetTransformItemArray_bInitial, Samples_Per_Segment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Work.SplineIK_ControlRigSplineFromPoints_Spline);
		URigVMNativized::Copy(Work.SplineIK_ControlRigSplineFromPoints_Spline, Output_Spline);
		Work.SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun = NAME_None;
		while(Work.SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, debug, Work.SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun);
			if(Work.SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0010_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0011_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_008
			static const FName DispatchName_68(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
			const FRigVMFunction* DispatchFn_68 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_68);
			if (!ensureMsgf(DispatchFn_68 && DispatchFn_68->Factory && DispatchFn_68->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_008_Array_68_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_008_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_008_Num_68_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_008_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_68;
			MemoryHandles_68.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetNum_008_Array_68_Prop, nullptr));
			MemoryHandles_68.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_008_Num_68_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_68;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_68(ExtendedExecuteContext.Factory, DispatchFn_68->Factory);
			(*DispatchFn_68->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_68, Predicates_68);
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArraySetNum_011
			static const FName DispatchName_69(TEXT("DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32"));
			const FRigVMFunction* DispatchFn_69 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_69);
			if (!ensureMsgf(DispatchFn_69 && DispatchFn_69->Factory && DispatchFn_69->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Array_69_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Array));
			static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Num_69_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Num));
			TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_69;
			MemoryHandles_69.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_aim_transforms), Invoke_RigVMDispatch_ArraySetNum_011_Array_69_Prop, nullptr));
			MemoryHandles_69.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_Num), Invoke_RigVMDispatch_ArraySetNum_011_Num_69_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_69;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_69(ExtendedExecuteContext.Factory, DispatchFn_69->Factory);
			(*DispatchFn_69->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_69, Predicates_69);
		}
		Work.SplineIK_ArrayIterator_1_BlockToRun = NAME_None;
		while(Work.SplineIK_ArrayIterator_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_003
				static const FName DispatchName_71(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_71 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_71);
				if (!ensureMsgf(DispatchFn_71 && DispatchFn_71->Factory && DispatchFn_71->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Array_71_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Element_71_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Index_71_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Count_71_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Ratio_71_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun_71_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_71;
				MemoryHandles_71.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_003_Array_71_Prop, nullptr));
				MemoryHandles_71.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_1_Element), Invoke_RigVMDispatch_ArrayIterator_003_Element_71_Prop, nullptr));
				MemoryHandles_71.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_1_Index), Invoke_RigVMDispatch_ArrayIterator_003_Index_71_Prop, nullptr));
				MemoryHandles_71.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_1_Count), Invoke_RigVMDispatch_ArrayIterator_003_Count_71_Prop, nullptr));
				MemoryHandles_71.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_1_Ratio), Invoke_RigVMDispatch_ArrayIterator_003_Ratio_71_Prop, nullptr));
				MemoryHandles_71.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_1_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun_71_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_71;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_71(ExtendedExecuteContext.Factory, DispatchFn_71->Factory);
				(*DispatchFn_71->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_71, Predicates_71);
			}
			if(Work.SplineIK_ArrayIterator_1_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0013_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		Work.SplineIK_ArrayIterator_2_BlockToRun = NAME_None;
		while(Work.SplineIK_ArrayIterator_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_003
				static const FName DispatchName_84(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
				const FRigVMFunction* DispatchFn_84 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_84);
				if (!ensureMsgf(DispatchFn_84 && DispatchFn_84->Factory && DispatchFn_84->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return ERigVMExecuteResult::Failed;
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Array_84_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Array));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Element_84_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Element));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Index_84_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Index));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Count_84_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Count));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Ratio_84_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Ratio));
				static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun_84_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun));
				TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_84;
				MemoryHandles_84.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayIterator_003_Array_84_Prop, nullptr));
				MemoryHandles_84.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_Element), Invoke_RigVMDispatch_ArrayIterator_003_Element_84_Prop, nullptr));
				MemoryHandles_84.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_Index), Invoke_RigVMDispatch_ArrayIterator_003_Index_84_Prop, nullptr));
				MemoryHandles_84.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_Count), Invoke_RigVMDispatch_ArrayIterator_003_Count_84_Prop, nullptr));
				MemoryHandles_84.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_Ratio), Invoke_RigVMDispatch_ArrayIterator_003_Ratio_84_Prop, nullptr));
				MemoryHandles_84.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun_84_Prop, nullptr));
				FRigVMPredicateBranchArray Predicates_84;
				TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_84(ExtendedExecuteContext.Factory, DispatchFn_84->Factory);
				(*DispatchFn_84->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_84, Predicates_84);
			}
			if(Work.SplineIK_ArrayIterator_2_BlockToRun == FLazyName(TEXT("ExecuteContext")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0015_ExecuteContext(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		Work.SplineIK_Branch_1_RigVMUnitNode_BlockToRun = NAME_None;
		while(Work.SplineIK_Branch_1_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Stretch, Work.SplineIK_Branch_1_RigVMUnitNode_BlockToRun);
			if(Work.SplineIK_Branch_1_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0020_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.SplineIK_Branch_1_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0021_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0005_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.SplineIK_ArrayIterator_3_Count, Work.SplineIK_ArrayIterator_3_Index);
		FRigVMFunction_MathTransformTransformVector::StaticExecute(ExecuteContext, Work.SplineIK_ArrayIterator_3_Element, Secondary_Spline_Direction, Work.SplineIK_MathTransformTransformVector_1_Result);
		{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
			static const FName DispatchName_44(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
			const FRigVMFunction* DispatchFn_44 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_44);
			if (!ensureMsgf(DispatchFn_44 && DispatchFn_44->Factory && DispatchFn_44->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_44_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
			static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_44_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
			static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_44_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_44;
			MemoryHandles_44.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_offset_positions), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_44_Prop, nullptr));
			MemoryHandles_44.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_3_Index), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_44_Prop, nullptr));
			MemoryHandles_44.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_MathTransformTransformVector_1_Result), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_44_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_44;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_44(ExtendedExecuteContext.Factory, DispatchFn_44->Factory);
			(*DispatchFn_44->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_44, Predicates_44);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0007_True = [&]() -> ERigVMExecuteResult { 
		FRigUnit_FitChainToSplineCurveItemArray::StaticExecute(ExecuteContext, Bones, Work.LocalVariable__SplineIK_template_spline, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Alignment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision, Primary_Axis, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SecondaryAxis, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SecondaryAxis, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Rotations, Literals::SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_FitChainToSplineCurveItemArray_1_WorkData));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0008_False = [&]() -> ERigVMExecuteResult { 
		FRigUnit_FitChainToSplineCurveItemArray::StaticExecute(ExecuteContext, Bones, Work.LocalVariable__SplineIK_template_spline, Literals::SplineIK_FitChainToSplineCurveItemArray_Alignment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision, Primary_Axis, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SecondaryAxis, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SecondaryAxis, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Rotations, Literals::SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_FitChainToSplineCurveItemArray_WorkData));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0010_True = [&]() -> ERigVMExecuteResult { 
		FRigUnit_DrawControlRigSpline::StaticExecute(ExecuteContext, Output_Spline, Literals::SplineIK_DrawControlRigSpline_1_Color, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_DrawControlRigSpline_1_Detail);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0011_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0013_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.SplineIK_ArrayIterator_1_Count, Work.SplineIK_ArrayIterator_1_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.SplineIK_ArrayIterator_1_Element, Literals::SplineFromItems_GetTransforms_GetTransform_Space, Literals::SplineIK_GetTransformItemArray_bInitial, Work.SplineIK_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_GetTransform_CachedIndex));
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.SplineIK_GetTransform_Transform), Work.SplineIK_ClosestParameterFromControlRigSpline_Position);
		FRigUnit_ClosestParameterFromControlRigSpline::StaticExecute(ExecuteContext, Output_Spline, Work.SplineIK_ClosestParameterFromControlRigSpline_Position, Work.SplineIK_ClosestParameterFromControlRigSpline_U);
		FRigUnit_PositionFromControlRigSpline::StaticExecute(ExecuteContext, Output_Spline, Work.SplineIK_ClosestParameterFromControlRigSpline_U, Work.SplineIK_PositionFromControlRigSpline_Position);
		{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
			static const FName DispatchName_78(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
			const FRigVMFunction* DispatchFn_78 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_78);
			if (!ensureMsgf(DispatchFn_78 && DispatchFn_78->Factory && DispatchFn_78->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_78_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
			static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_78_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
			static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_78_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_78;
			MemoryHandles_78.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_aim_transforms), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_78_Prop, nullptr));
			MemoryHandles_78.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_1_Index), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_78_Prop, nullptr));
			MemoryHandles_78.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_PositionFromControlRigSpline_Position), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_78_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_78;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_78(ExtendedExecuteContext.Factory, DispatchFn_78->Factory);
			(*DispatchFn_78->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_78, Predicates_78);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0015_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.SplineIK_ArrayIterator_2_Count, Work.SplineIK_ArrayIterator_2_Index);
		if (const ERigVMExecuteResult BlockResult = RunBlock_0030_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigVMFunction_MathIntSub::StaticExecute(ExecuteContext, Work.SplineIK_ArrayIterator_2_Count, Literals::SplineIK_MathIntSub_B, Work.SplineIK_MathIntSub_Result);
		{ // Dispatch: Invoke_RigVMDispatch_CoreEquals_013
			static const FName DispatchName_89(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
			const FRigVMFunction* DispatchFn_89 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_89);
			if (!ensureMsgf(DispatchFn_89 && DispatchFn_89->Factory && DispatchFn_89->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_013_A_89_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_013_A));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_013_B_89_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_013_B));
			static const FProperty* Invoke_RigVMDispatch_CoreEquals_013_Result_89_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_CoreEquals_013_Result));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_89;
			MemoryHandles_89.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_Index), Invoke_RigVMDispatch_CoreEquals_013_A_89_Prop, nullptr));
			MemoryHandles_89.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_MathIntSub_Result), Invoke_RigVMDispatch_CoreEquals_013_B_89_Prop, nullptr));
			MemoryHandles_89.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_MathIntEquals_Result), Invoke_RigVMDispatch_CoreEquals_013_Result_89_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_89;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_89(ExtendedExecuteContext.Factory, DispatchFn_89->Factory);
			(*DispatchFn_89->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_89, Predicates_89);
		}
		FRigUnit_SetTransform::StaticExecute(ExecuteContext, Work.SplineIK_ArrayIterator_2_Element, Literals::SplineFromItems_GetTransforms_GetTransform_Space, Literals::SplineIK_GetTransformItemArray_bInitial, Work.SplineIK_AimBoneMath_Result, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineIK_MathIntEquals_Result, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_SetTransform_CachedIndex));
		Work.SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun = NAME_None;
		while(Work.SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
		{
			FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, debug, Work.SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun);
			if(Work.SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0017_True(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
			if(Work.SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
			{ 
				if (const ERigVMExecuteResult BlockResult = RunBlock_0018_False(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
			}
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0017_True = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0030_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigUnit_DebugTransformMutableItemSpace::StaticExecute(ExecuteContext, Work.SplineIK_AimBoneMath_Result, Literals::SplineIK_DebugTransformMutableItemSpace_2_Mode, Literals::SplineIK_DrawControlRigSpline_1_Color, Literals::SplineIK_DebugTransformMutableItemSpace_2_Thickness, Literals::SplineIK_DebugTransformMutableItemSpace_2_Scale, Literals::SplineIK_DebugTransformMutableItemSpace_2_Space, Literals::SplineIK_DebugTransformMutableItemSpace_2_WorldOffset, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_DebugTransformMutableItemSpace_2_DebugDrawSettings);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0018_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0020_True = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0031_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		if (const ERigVMExecuteResult BlockResult = RunBlock_0031_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		URigVMNativized::Copy(Literals::SplineIK_ParentConstraint_Parents, Work.SplineIK_ParentConstraint_Parents__IO);
		URigVMNativized::Copy(Work.SplineIK_ArrayGetAtIndex_1_Element, Resolve_PropertyPath_TArray_FConstraintParent__0_Item(Work.SplineIK_ParentConstraint_Parents__IO));
		FRigUnit_ParentConstraint::StaticExecute(ExecuteContext, Work.SplineIK_ArrayGetAtIndex_2_Element, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_ParentConstraint_Filter, Work.SplineIK_ParentConstraint_Parents__IO, Literals::SplineIK_ParentConstraint_AdvancedSettings, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_ParentConstraint_ChildCache), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_ParentConstraint_ParentCaches));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0021_False = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0031_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		if (const ERigVMExecuteResult BlockResult = RunBlock_0031_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		URigVMNativized::Copy(Literals::SplineIK_ParentConstraint_Parents, Work.SplineIK_ParentConstraint_1_Parents__IO);
		URigVMNativized::Copy(Work.SplineIK_ArrayGetAtIndex_1_Element, Resolve_PropertyPath_TArray_FConstraintParent__0_Item(Work.SplineIK_ParentConstraint_1_Parents__IO));
		FRigUnit_ParentConstraint::StaticExecute(ExecuteContext, Work.SplineIK_ArrayGetAtIndex_2_Element, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_ParentConstraint_1_Filter, Work.SplineIK_ParentConstraint_1_Parents__IO, Literals::SplineIK_ParentConstraint_AdvancedSettings, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_ParentConstraint_1_ChildCache), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_ParentConstraint_1_ParentCaches));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0030_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[30].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.SplineIK_ArrayIterator_2_Element, Literals::SplineFromItems_GetTransforms_GetTransform_Space, Literals::SplineIK_GetTransformItemArray_bInitial, Work.SplineIK_GetTransform_1_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_GetTransform_1_CachedIndex));
		URigVMNativized::Copy(Up_Axis, Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(Work.SplineIK_AimBoneMath_Primary__IO));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_014
			static const FName DispatchName_121(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
			const FRigVMFunction* DispatchFn_121 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_121);
			if (!ensureMsgf(DispatchFn_121 && DispatchFn_121->Factory && DispatchFn_121->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_014_Array_121_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_014_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_014_Index_121_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_014_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_014_Element_121_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_014_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_121;
			MemoryHandles_121.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__SplineIK_aim_transforms), Invoke_RigVMDispatch_ArrayGetAtIndex_014_Array_121_Prop, nullptr));
			MemoryHandles_121.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayIterator_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_014_Index_121_Prop, nullptr));
			MemoryHandles_121.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_014_Element_121_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_121;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_121(ExtendedExecuteContext.Factory, DispatchFn_121->Factory);
			(*DispatchFn_121->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_121, Predicates_121);
		}
		URigVMNativized::Copy(Work.SplineIK_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element, Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(Work.SplineIK_AimBoneMath_Primary__IO));
		FRigUnit_AimBoneMath::StaticExecute(ExecuteContext, Work.SplineIK_GetTransform_1_Transform, Work.SplineIK_AimBoneMath_Primary__IO, Literals::SplineIK_AimBoneMath_Secondary, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineIK_AimBoneMath_Result, Literals::SplineIK_AimBoneMath_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_AimBoneMath_PrimaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_AimBoneMath_SecondaryCachedSpace), URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineIK_AimBoneMath_bIsInitialized));
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0031_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[31].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_015
			static const FName DispatchName_124(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_124 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_124);
			if (!ensureMsgf(DispatchFn_124 && DispatchFn_124->Factory && DispatchFn_124->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array_124_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index_124_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element_124_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_124;
			MemoryHandles_124.Add(FRigVMMemoryHandle((uint8*)&(Bones), Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array_124_Prop, nullptr));
			MemoryHandles_124.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineIK_ArrayGetAtIndex_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index_124_Prop, nullptr));
			MemoryHandles_124.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayGetAtIndex_2_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element_124_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_124;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_124(ExtendedExecuteContext.Factory, DispatchFn_124->Factory);
			(*DispatchFn_124->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_124, Predicates_124);
		}
		{ // Dispatch: Invoke_RigVMDispatch_ArrayGetAtIndex_015
			static const FName DispatchName_125(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
			const FRigVMFunction* DispatchFn_125 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_125);
			if (!ensureMsgf(DispatchFn_125 && DispatchFn_125->Factory && DispatchFn_125->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array_125_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index_125_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index));
			static const FProperty* Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element_125_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_125;
			MemoryHandles_125.Add(FRigVMMemoryHandle((uint8*)&(Controls), Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array_125_Prop, nullptr));
			MemoryHandles_125.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineIK_ArrayGetAtIndex_2_Index), Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index_125_Prop, nullptr));
			MemoryHandles_125.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayGetAtIndex_1_Element), Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element_125_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_125;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_125(ExtendedExecuteContext.Factory, DispatchFn_125->Factory);
			(*DispatchFn_125->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_125, Predicates_125);
		}
		return ERigVMExecuteResult::Succeeded;
	};
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineIK_aim_transforms, Work.LocalVariable__SplineIK_aim_transforms);
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineIK_offset_positions, Work.LocalVariable__SplineIK_offset_positions);
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineIK_local_spline, Output_Spline);
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineIK_local_spline, Work.LocalVariable__SplineIK_template_spline);
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineIK_template_transforms, Work.LocalVariable__SplineIK_template_transforms);
	{ // Dispatch: Invoke_RigVMDispatch_ArrayGetNum_008
		static const FName DispatchName_24(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
		const FRigVMFunction* DispatchFn_24 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_24);
		if (!ensureMsgf(DispatchFn_24 && DispatchFn_24->Factory && DispatchFn_24->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_008_Array_24_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_008_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayGetNum_008_Num_24_Prop = FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineIK_523edc0b_8a005271_DispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_008_Num));
		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_24;
		MemoryHandles_24.Add(FRigVMMemoryHandle((uint8*)&(Controls), Invoke_RigVMDispatch_ArrayGetNum_008_Array_24_Prop, nullptr));
		MemoryHandles_24.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineIK_ArrayGetNum_Num), Invoke_RigVMDispatch_ArrayGetNum_008_Num_24_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_24;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_24(ExtendedExecuteContext.Factory, DispatchFn_24->Factory);
		(*DispatchFn_24->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_24, Predicates_24);
	}
	FRigVMFunction_MathIntLess::StaticExecute(ExecuteContext, Work.SplineIK_ArrayGetNum_Num, Literals::SplineIK_MathIntLess_B, Work.SplineIK_MathIntLess_Result);
	Work.SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun = NAME_None;
	while(Work.SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Work.SplineIK_MathIntLess_Result, Work.SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun);
	if(Work.SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
	{
		if (RunBlock_0002_True() != ERigVMExecuteResult::Succeeded) return;
	}
	if(Work.SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
	{
		if (RunBlock_0003_False() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	// Jump Forward: Nothing to do here
}
