// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "SplineThrough3Points_64e4e7de_9e9a108b_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SplineThrough3Points_64e4e7de_9e9a108b_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for SplineThrough3Points_64e4e7de_9e9a108b. Safe to call multiple times.
void SplineThrough3Points_64e4e7de_9e9a108b_Literals::InitializeLiterals()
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

// Initializes work memory defaults for SplineThrough3Points_64e4e7de_9e9a108b. Safe to call multiple times.
void FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	SplineThrough3Points_MathFloatDiv_3_B = 1.000000f;
	SplineThrough3Points_MathFloatDiv_B = 1.000000f;
	SplineThrough3Points_MathFloatDiv_2_1_B = 1.000000f;
	SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_A = 1.000000f;
	SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_A = 1.000000f;
	Frame.LazyBranchExecuteState.SetNumZeroed(34);
}

void FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathVectorSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathVectorScale_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorAdd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorScale_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorUnit_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorScale_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorAdd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathVectorScale_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorScale_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorSub_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathVectorAdd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorAdd_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorSub_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathVectorScale_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorSub_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorAdd_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorScale_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorSub_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorScale_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorAdd_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorScale_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorSub_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_RerouteNode_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatDiv_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAdd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathVectorDistance_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathFloatDiv_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathIntToFloat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatSub_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatSub_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_3_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatSub_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatMul_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_2_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatDiv_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatSub_1_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_MathFloatSub_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAbs_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_B);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatAdd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatDiv_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_A);
}

const FQuat& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FRigElementKey& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__0(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__0(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__0(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[0];
	return Value_1;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	return Value_1;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__1_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	return Value_1;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__2_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__3(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__3(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b::Resolve_PropertyPath_TArray_FVector__3(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[3];
	return Value_1;
}

// /ControlRigSpline/SplineFunctionLibrary/SplineFunctionLibrary.SplineFunctionLibrary_C:SplineThrough3Points
FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_Execute()
{ 
	namespace Literals = SplineThrough3Points_64e4e7de_9e9a108b_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0029_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0033_RunInstructions;
	RunBlock_0029_True = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0033_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigVMFunction_MathVectorDistance::StaticExecute(ExecuteContext, Point_1, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_Result, Work.SplineThrough3Points_MathVectorDistance_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0033_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[33].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		URigVMNativized::Copy(t, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_B);
		FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_B, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_Result);
		FRigVMFunction_MathIntToFloat::StaticExecute(ExecuteContext, Literals::SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Result);
		FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_Result);
		URigVMNativized::Copy(t, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_A);
		FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_A, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_Result);
		FRigVMFunction_MathFloatAdd::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatAdd_Result);
		FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatAdd_Result, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatDiv_Result);
		FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Point_0, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatDiv_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorScale_Result);
		FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatDiv_Result, Work.SplineThrough3Points_Get_A_and_C_MathFloatSub_Result);
		FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Point_2, Work.SplineThrough3Points_Get_A_and_C_MathFloatSub_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorScale_1_Result);
		FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_MathVectorScale_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorScale_1_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_Result);
		return ERigVMExecuteResult::Succeeded;
	};
	// {"BlockIndex":29,"LazyValueName":"True_171_1","NativeType":"float","Operand":{"Direction":"Input","NativeType":"float","Property":132,"Type":"Work"}}
	static const FProperty* Lazy_True_171_1_Property = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_LazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_LazyProperties, True_171_1));
	TRigVMNativizedLazyValue<float> Lazy_True_171_1(Work.SplineThrough3Points_MathVectorDistance_Result, Lazy_True_171_1_Property, 29, [&]() -> ERigVMExecuteResult
	{
		return RunBlock_0029_True();
	});
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineIK_aim_transforms, Control_Points);
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetNum_011
		static const FName DispatchName_149(TEXT("DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32"));
		const FRigVMFunction* DispatchFn_149 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_149);
		if (!ensureMsgf(DispatchFn_149 && DispatchFn_149->Factory && DispatchFn_149->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Array_149_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Num_149_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Num));
		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_149;
		MemoryHandles_149.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetNum_011_Array_149_Prop, nullptr));
		MemoryHandles_149.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineIK_MathIntLess_B), Invoke_RigVMDispatch_ArraySetNum_011_Num_149_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_149;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_149(ExtendedExecuteContext.Factory, DispatchFn_149->Factory);
		(*DispatchFn_149->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_149, Predicates_149);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_150(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_150 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_150);
		if (!ensureMsgf(DispatchFn_150 && DispatchFn_150->Factory && DispatchFn_150->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_150_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_150_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_150_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_150;
		MemoryHandles_150.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_150_Prop, nullptr));
		MemoryHandles_150.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_ArraySetAtIndex_Index), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_150_Prop, nullptr));
		MemoryHandles_150.Add(FRigVMMemoryHandle((uint8*)&(Point_0), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_150_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_150;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_150(ExtendedExecuteContext.Factory, DispatchFn_150->Factory);
		(*DispatchFn_150->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_150, Predicates_150);
	}
	if (RunBlock_0033_RunInstructions() != ERigVMExecuteResult::Succeeded) return;
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Point_1, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorSub_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_B);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_B, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_Result);
	FRigVMFunction_MathIntToFloat::StaticExecute(ExecuteContext, Literals::SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathIntToFloat_Result);
	FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathIntToFloat_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_1_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_A);
	FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_A, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathIntToFloat_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_Result);
	FRigVMFunction_MathFloatAdd::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_1_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAdd_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAdd_Result, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_1_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAdd_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatDiv_Result);
	FRigVMFunction_MathFloatAbs::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatDiv_Result, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAbs_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAbs_Result, Work.SplineThrough3Points_Get_A_and_C_MathFloatDiv_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_MathVectorSub_Result, Work.SplineThrough3Points_Get_A_and_C_MathFloatDiv_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorScale_2_Result);
	FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Point_1, Work.SplineThrough3Points_Get_A_and_C_MathVectorScale_2_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Point_2, Point_0, Work.SplineThrough3Points_MathVectorSub_Result);
	FRigVMFunction_MathVectorUnit::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorSub_Result, Work.SplineThrough3Points_MathVectorUnit_Result);
	// Jump Forward: Nothing to do here
	{ // Dispatch: Invoke_RigVMDispatch_If_016
		static const FName DispatchName_171(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:float,False:float,Result:float"));
		const FRigVMFunction* DispatchFn_171 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_171);
		if (!ensureMsgf(DispatchFn_171 && DispatchFn_171->Factory && DispatchFn_171->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:float,False:float,Result:float' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_If_016_False_171_Property = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_If_016_False));
		static const FProperty* Invoke_RigVMDispatch_If_016_Condition_171_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_If_016_Condition));
		static const FProperty* Invoke_RigVMDispatch_If_016_Result_171_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_If_016_Result));
		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles_171;
		MemoryHandles_171.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_If_Condition), Invoke_RigVMDispatch_If_016_Condition_171_Prop, nullptr));
		MemoryHandles_171.Add(Lazy_True_171_1.GetMemoryHandle());
		{
			TRigVMNativizedLazyValue<float> LazyArg_171_2(Literals::SplineThrough3Points_If_False, Invoke_RigVMDispatch_If_016_False_171_Property);
			MemoryHandles_171.Add(LazyArg_171_2.GetMemoryHandle());
		}
		MemoryHandles_171.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineThrough3Points_If_Result), Invoke_RigVMDispatch_If_016_Result_171_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_171;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_171(ExtendedExecuteContext.Factory, DispatchFn_171->Factory);
		(*DispatchFn_171->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_171, Predicates_171);
	}
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorUnit_Result, Work.SplineThrough3Points_If_Result, Work.SplineThrough3Points_MathVectorScale_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Point_1, Work.SplineThrough3Points_MathVectorScale_1_Result, Work.SplineThrough3Points_MathVectorSub_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorSub_1_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result, Work.SplineThrough3Points_MathVectorSub_2_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_MathFloatSub_1_B);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatSub_1_B, Work.SplineThrough3Points_MathFloatSub_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatSub_1_Result, Work.SplineThrough3Points_MathFloatDiv_2_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorSub_2_Result, Work.SplineThrough3Points_MathFloatDiv_2_Result, Work.SplineThrough3Points_MathVectorScale_2_Result);
	FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result, Work.SplineThrough3Points_MathVectorScale_2_Result, Work.SplineThrough3Points_MathVectorAdd_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorAdd_1_Result, Point_0, Work.SplineThrough3Points_MathVectorSub_3_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_MathFloatDiv_3_B);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatDiv_3_B, Work.SplineThrough3Points_MathFloatDiv_3_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorSub_3_Result, Work.SplineThrough3Points_MathFloatDiv_3_Result, Work.SplineThrough3Points_MathVectorScale_3_Result);
	FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Point_0, Work.SplineThrough3Points_MathVectorScale_3_Result, Work.SplineThrough3Points_MathVectorAdd_2_Result);
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_185(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_185 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_185);
		if (!ensureMsgf(DispatchFn_185 && DispatchFn_185->Factory && DispatchFn_185->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_185_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_185_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_185_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_185;
		MemoryHandles_185.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_185_Prop, nullptr));
		MemoryHandles_185.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineIK_MathIntSub_B), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_185_Prop, nullptr));
		MemoryHandles_185.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineThrough3Points_MathVectorAdd_2_Result), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_185_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_185;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_185(ExtendedExecuteContext.Factory, DispatchFn_185->Factory);
		(*DispatchFn_185->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_185, Predicates_185);
	}
	URigVMNativized::Copy(t, Work.SplineThrough3Points_MathFloatSub_B);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatSub_B, Work.SplineThrough3Points_MathFloatSub_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough3Points_If_Result, Work.SplineThrough3Points_MathFloatSub_Result, Work.SplineThrough3Points_MathFloatMul_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_MathFloatDiv_B);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathFloatMul_Result, Work.SplineThrough3Points_MathFloatDiv_B, Work.SplineThrough3Points_MathFloatDiv_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorUnit_Result, Work.SplineThrough3Points_MathFloatDiv_Result, Work.SplineThrough3Points_MathVectorScale_1_1_Result);
	FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Point_1, Work.SplineThrough3Points_MathVectorScale_1_1_Result, Work.SplineThrough3Points_MathVectorAdd_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorAdd_Result, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result, Work.SplineThrough3Points_MathVectorSub_2_1_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_MathFloatDiv_2_1_B);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatDiv_2_1_B, Work.SplineThrough3Points_MathFloatDiv_2_1_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorSub_2_1_Result, Work.SplineThrough3Points_MathFloatDiv_2_1_Result, Work.SplineThrough3Points_MathVectorScale_2_1_Result);
	FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Work.SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result, Work.SplineThrough3Points_MathVectorScale_2_1_Result, Work.SplineThrough3Points_MathVectorAdd_1_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorAdd_1_1_Result, Point_2, Work.SplineThrough3Points_MathVectorSub_4_Result);
	URigVMNativized::Copy(t, Work.SplineThrough3Points_MathFloatSub_1_1_B);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatSub_1_1_B, Work.SplineThrough3Points_MathFloatSub_1_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough3Points_MathFloatSub_1_1_Result, Work.SplineThrough3Points_MathFloatDiv_2_2_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough3Points_MathVectorSub_4_Result, Work.SplineThrough3Points_MathFloatDiv_2_2_Result, Work.SplineThrough3Points_MathVectorScale_4_Result);
	FRigVMFunction_MathVectorAdd::StaticExecute(ExecuteContext, Point_2, Work.SplineThrough3Points_MathVectorScale_4_Result, Work.SplineThrough3Points_MathVectorAdd_2_1_Result);
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_204(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_204 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_204);
		if (!ensureMsgf(DispatchFn_204 && DispatchFn_204->Factory && DispatchFn_204->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_204_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_204_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_204_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_204;
		MemoryHandles_204.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_204_Prop, nullptr));
		MemoryHandles_204.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_ArraySetAtIndex_2_Index), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_204_Prop, nullptr));
		MemoryHandles_204.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineThrough3Points_MathVectorAdd_2_1_Result), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_204_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_204;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_204(ExtendedExecuteContext.Factory, DispatchFn_204->Factory);
		(*DispatchFn_204->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_204, Predicates_204);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_205(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_205 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_205);
		if (!ensureMsgf(DispatchFn_205 && DispatchFn_205->Factory && DispatchFn_205->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_205_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_205_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_205_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_205;
		MemoryHandles_205.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_205_Prop, nullptr));
		MemoryHandles_205.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_205_Prop, nullptr));
		MemoryHandles_205.Add(FRigVMMemoryHandle((uint8*)&(Point_2), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_205_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_205;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_205(ExtendedExecuteContext.Factory, DispatchFn_205->Factory);
		(*DispatchFn_205->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_205, Predicates_205);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayMake_017
		static const FName DispatchName_206(TEXT("DISPATCH_RigVMDispatch_ArrayMake::Values:TArray<FVector>,Array:TArray<FVector>"));
		const FRigVMFunction* DispatchFn_206 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_206);
		if (!ensureMsgf(DispatchFn_206 && DispatchFn_206->Factory && DispatchFn_206->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayMake::Values:TArray<FVector>,Array:TArray<FVector>' not found or invalid"))) return;
		static const FArrayProperty* Invoke_RigVMDispatch_ArrayMake_017_Values_206_Property = CastFieldChecked<FArrayProperty>(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArrayMake_017_Values)));
		static const FProperty* Invoke_RigVMDispatch_ArrayMake_017_Array_206_Prop = FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties, Invoke_RigVMDispatch_ArrayMake_017_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles_206;
		MemoryHandles_206.Add(FRigVMMemoryHandle((uint8*)&(Point_0), Invoke_RigVMDispatch_ArrayMake_017_Values_206_Property->Inner, nullptr));
		MemoryHandles_206.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineThrough3Points_MathVectorAdd_2_Result), Invoke_RigVMDispatch_ArrayMake_017_Values_206_Property->Inner, nullptr));
		MemoryHandles_206.Add(FRigVMMemoryHandle((uint8*)&(const_cast<FVector&>(Work.SplineThrough3Points_MathVectorAdd_2_1_Result)), Invoke_RigVMDispatch_ArrayMake_017_Values_206_Property->Inner, nullptr));
		MemoryHandles_206.Add(FRigVMMemoryHandle((uint8*)&(const_cast<FVector&>(Point_2)), Invoke_RigVMDispatch_ArrayMake_017_Values_206_Property->Inner, nullptr));
		MemoryHandles_206.Add(FRigVMMemoryHandle((uint8*)&(const_cast<TArray<FVector>&>(Work.SplineThrough3Points_RerouteNode_Array)), Invoke_RigVMDispatch_ArrayMake_017_Array_206_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_206;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_206(ExtendedExecuteContext.Factory, DispatchFn_206->Factory);
		(*DispatchFn_206->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_206, Predicates_206);
	}
	FRigUnit_ControlRigSplineFromPoints::StaticExecute(ExecuteContext, Work.SplineThrough3Points_RerouteNode_Array, Literals::SplineThrough3Points_ControlRigSplineFromPoints_1_SplineMode, Literals::SplineIK_GetTransformItemArray_bInitial, Literals::SplineIK_DrawControlRigSpline_1_Detail, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Spline);
	// Jump Forward: Nothing to do here
}
