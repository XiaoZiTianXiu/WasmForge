// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "SplineThrough4Points_bf40ae79_a31de868_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SplineThrough4Points_bf40ae79_a31de868_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for SplineThrough4Points_bf40ae79_a31de868. Safe to call multiple times.
void SplineThrough4Points_bf40ae79_a31de868_Literals::InitializeLiterals()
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

// Initializes work memory defaults for SplineThrough4Points_bf40ae79_a31de868. Safe to call multiple times.
void FRigUnit_SplineThrough4Points_bf40ae79_a31de868_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	SplineThrough4Points_ControlRigSplineFromPoints_Points__IO.SetNum(4);
	SplineThrough4Points_ControlRigSplineFromPoints_Points__IO[0] = FVector(0.000000,0.000000,0.000000);
	SplineThrough4Points_ControlRigSplineFromPoints_Points__IO[1] = FVector(0.000000,0.000000,0.000000);
	SplineThrough4Points_ControlRigSplineFromPoints_Points__IO[2] = FVector(0.000000,0.000000,0.000000);
	SplineThrough4Points_ControlRigSplineFromPoints_Points__IO[3] = FVector(0.000000,0.000000,0.000000);
}

void FRigUnit_SplineThrough4Points_bf40ae79_a31de868_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorSub_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorScale_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathVectorScale_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorScale_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorSub_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorScale_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathVectorSub_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathVectorScale_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorScale_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathVectorSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathVectorScale_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorSub_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathVectorScale_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_ControlRigSplineFromPoints_Points__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorDistance_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorDistance_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathFloatAdd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathVectorDistance_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathFloatAdd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathFloatDiv_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b0t1_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b0t1_MathFloatPow_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b3t1_MathFloatPow_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_MathFloatDiv_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b0t2_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b0t2_MathFloatPow_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b3t2_MathFloatPow_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t1_MathFloatMul_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t1_MathFloatMul_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t1_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t1_MathFloatMul_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t1_MathFloatMul_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t1_MathFloatMul_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t2_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t2_MathFloatMul_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t2_MathFloatMul_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b1t2_MathFloatMul_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathFloatDiv_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathFloatMul_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t2_MathFloatMul_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t1_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t1_MathFloatMul_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t2_MathFloatMul_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t2_MathFloatSub_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_b2t2_MathFloatMul_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathFloatDiv_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathFloatDiv_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathFloatDiv_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineThrough4Points_Solve_MathFloatSub_1_Result);
}

const FQuat& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FRigElementKey& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__0(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__0(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__0(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[0];
	return Value_1;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	return Value_1;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__1_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	return Value_1;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__2_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__3(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__3(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineThrough4Points_bf40ae79_a31de868::Resolve_PropertyPath_TArray_FVector__3(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[3];
	return Value_1;
}

// /ControlRigSpline/SplineFunctionLibrary/SplineFunctionLibrary.SplineFunctionLibrary_C:SplineThrough4Points
FRigUnit_SplineThrough4Points_bf40ae79_a31de868_Execute()
{ 
	namespace Literals = SplineThrough4Points_bf40ae79_a31de868_Literals;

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
	URigVMNativized::Copy(Literals::LocalVariableDefault__SplineThrough4Points_Outputs, Control_Points);
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetNum_011
		static const FName DispatchName_222(TEXT("DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32"));
		const FRigVMFunction* DispatchFn_222 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_222);
		if (!ensureMsgf(DispatchFn_222 && DispatchFn_222->Factory && DispatchFn_222->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Array_222_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetNum_011_Num_222_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Num));
		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles_222;
		MemoryHandles_222.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetNum_011_Array_222_Prop, nullptr));
		MemoryHandles_222.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineIK_MathIntLess_B), Invoke_RigVMDispatch_ArraySetNum_011_Num_222_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_222;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_222(ExtendedExecuteContext.Factory, DispatchFn_222->Factory);
		(*DispatchFn_222->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_222, Predicates_222);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_223(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_223 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_223);
		if (!ensureMsgf(DispatchFn_223 && DispatchFn_223->Factory && DispatchFn_223->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_223_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_223_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_223_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_223;
		MemoryHandles_223.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_223_Prop, nullptr));
		MemoryHandles_223.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_ArraySetAtIndex_Index), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_223_Prop, nullptr));
		MemoryHandles_223.Add(FRigVMMemoryHandle((uint8*)&(Point_0), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_223_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_223;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_223(ExtendedExecuteContext.Factory, DispatchFn_223->Factory);
		(*DispatchFn_223->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_223, Predicates_223);
	}
	FRigVMFunction_MathVectorDistance::StaticExecute(ExecuteContext, Point_1, Point_0, Work.SplineThrough4Points_MathVectorDistance_Result);
	FRigVMFunction_MathVectorDistance::StaticExecute(ExecuteContext, Point_1, Point_2, Work.SplineThrough4Points_MathVectorDistance_1_Result);
	FRigVMFunction_MathFloatAdd::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorDistance_Result, Work.SplineThrough4Points_MathVectorDistance_1_Result, Work.SplineThrough4Points_MathFloatAdd_Result);
	FRigVMFunction_MathVectorDistance::StaticExecute(ExecuteContext, Point_2, Point_3, Work.SplineThrough4Points_MathVectorDistance_2_Result);
	FRigVMFunction_MathFloatAdd::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatAdd_Result, Work.SplineThrough4Points_MathVectorDistance_2_Result, Work.SplineThrough4Points_MathFloatAdd_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorDistance_Result, Work.SplineThrough4Points_MathFloatAdd_1_Result, Work.SplineThrough4Points_MathFloatDiv_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_MathFloatDiv_Result, Work.SplineThrough4Points_b0t1_MathFloatSub_Result);
	FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b0t1_MathFloatSub_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b0t1_MathFloatPow_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Point_0, Work.SplineThrough4Points_b0t1_MathFloatPow_Result, Work.SplineThrough4Points_MathVectorScale_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Point_1, Work.SplineThrough4Points_MathVectorScale_Result, Work.SplineThrough4Points_MathVectorSub_1_Result);
	FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatDiv_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b3t1_MathFloatPow_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Point_3, Work.SplineThrough4Points_b3t1_MathFloatPow_Result, Work.SplineThrough4Points_MathVectorScale_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorSub_1_Result, Work.SplineThrough4Points_MathVectorScale_1_Result, Work.SplineThrough4Points_MathVectorSub_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatAdd_Result, Work.SplineThrough4Points_MathFloatAdd_1_Result, Work.SplineThrough4Points_MathFloatDiv_1_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_MathFloatDiv_1_Result, Work.SplineThrough4Points_b0t2_MathFloatSub_Result);
	FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b0t2_MathFloatSub_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b0t2_MathFloatPow_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Point_0, Work.SplineThrough4Points_b0t2_MathFloatPow_Result, Work.SplineThrough4Points_MathVectorScale_2_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Point_2, Work.SplineThrough4Points_MathVectorScale_2_Result, Work.SplineThrough4Points_MathVectorSub_1_3_Result);
	FRigVMFunction_MathFloatPow::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatDiv_1_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b3t2_MathFloatPow_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Point_3, Work.SplineThrough4Points_b3t2_MathFloatPow_Result, Work.SplineThrough4Points_MathVectorScale_1_1_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorSub_1_3_Result, Work.SplineThrough4Points_MathVectorScale_1_1_Result, Work.SplineThrough4Points_MathVectorSub_4_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_MathFloatDiv_Result, Work.SplineThrough4Points_b1t1_MathFloatSub_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b1t1_MathFloatSub_Result, Work.SplineThrough4Points_b1t1_MathFloatSub_Result, Work.SplineThrough4Points_b1t1_MathFloatMul_2_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatDiv_Result, Work.SplineThrough4Points_b1t1_MathFloatMul_2_Result, Work.SplineThrough4Points_b1t1_MathFloatMul_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b1t1_MathFloatMul_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b1t1_MathFloatMul_1_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_MathFloatDiv_1_Result, Work.SplineThrough4Points_b1t2_MathFloatSub_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b1t2_MathFloatSub_Result, Work.SplineThrough4Points_b1t2_MathFloatSub_Result, Work.SplineThrough4Points_b1t2_MathFloatMul_2_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatDiv_1_Result, Work.SplineThrough4Points_b1t2_MathFloatMul_2_Result, Work.SplineThrough4Points_b1t2_MathFloatMul_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b1t2_MathFloatMul_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b1t2_MathFloatMul_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b1t1_MathFloatMul_1_Result, Work.SplineThrough4Points_b1t2_MathFloatMul_1_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorSub_4_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_Result, Work.SplineThrough4Points_Solve_MathVectorScale_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorSub_Result, Work.SplineThrough4Points_Solve_MathVectorScale_Result, Work.SplineThrough4Points_Solve_MathVectorSub_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_MathFloatDiv_Result, Work.SplineThrough4Points_b2t1_MathFloatSub_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatDiv_Result, Work.SplineThrough4Points_MathFloatDiv_Result, Work.SplineThrough4Points_b2t1_MathFloatMul_2_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b2t1_MathFloatSub_Result, Work.SplineThrough4Points_b2t1_MathFloatMul_2_Result, Work.SplineThrough4Points_b2t1_MathFloatMul_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b2t1_MathFloatMul_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b2t1_MathFloatMul_1_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_MathFloatDiv_1_Result, Work.SplineThrough4Points_b2t2_MathFloatSub_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathFloatDiv_1_Result, Work.SplineThrough4Points_MathFloatDiv_1_Result, Work.SplineThrough4Points_b2t2_MathFloatMul_2_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b2t2_MathFloatSub_Result, Work.SplineThrough4Points_b2t2_MathFloatMul_2_Result, Work.SplineThrough4Points_b2t2_MathFloatMul_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b2t2_MathFloatMul_Result, Literals::SplineThrough3Points_If_False, Work.SplineThrough4Points_b2t2_MathFloatMul_1_Result);
	FRigVMFunction_MathFloatMul::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b1t1_MathFloatMul_1_Result, Work.SplineThrough4Points_b2t2_MathFloatMul_1_Result, Work.SplineThrough4Points_Solve_MathFloatMul_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Work.SplineThrough4Points_Solve_MathFloatMul_1_Result, Work.SplineThrough4Points_b1t2_MathFloatMul_1_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_1_Result);
	FRigVMFunction_MathFloatSub::StaticExecute(ExecuteContext, Work.SplineThrough4Points_b2t1_MathFloatMul_1_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_1_Result, Work.SplineThrough4Points_Solve_MathFloatSub_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_Solve_MathFloatSub_1_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_4_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough4Points_Solve_MathVectorSub_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_4_Result, Work.SplineThrough4Points_Solve_MathVectorScale_1_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough4Points_Solve_MathVectorScale_1_Result, Work.SplineThrough4Points_b2t1_MathFloatMul_1_Result, Work.SplineThrough4Points_Solve_MathVectorScale_2_Result);
	FRigVMFunction_MathVectorSub::StaticExecute(ExecuteContext, Work.SplineThrough4Points_MathVectorSub_Result, Work.SplineThrough4Points_Solve_MathVectorScale_2_Result, Work.SplineThrough4Points_Solve_MathVectorSub_1_Result);
	FRigVMFunction_MathFloatDiv::StaticExecute(ExecuteContext, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Work.SplineThrough4Points_b1t1_MathFloatMul_1_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_3_Result);
	FRigVMFunction_MathVectorScale::StaticExecute(ExecuteContext, Work.SplineThrough4Points_Solve_MathVectorSub_1_Result, Work.SplineThrough4Points_Solve_MathFloatDiv_3_Result, Work.SplineThrough4Points_Solve_MathVectorScale_3_Result);
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_273(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_273 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_273);
		if (!ensureMsgf(DispatchFn_273 && DispatchFn_273->Factory && DispatchFn_273->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_273_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_273_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_273_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_273;
		MemoryHandles_273.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_273_Prop, nullptr));
		MemoryHandles_273.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineIK_MathIntSub_B), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_273_Prop, nullptr));
		MemoryHandles_273.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineThrough4Points_Solve_MathVectorScale_3_Result), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_273_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_273;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_273(ExtendedExecuteContext.Factory, DispatchFn_273->Factory);
		(*DispatchFn_273->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_273, Predicates_273);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_274(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_274 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_274);
		if (!ensureMsgf(DispatchFn_274 && DispatchFn_274->Factory && DispatchFn_274->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_274_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_274_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_274_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_274;
		MemoryHandles_274.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_274_Prop, nullptr));
		MemoryHandles_274.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_ArraySetAtIndex_2_Index), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_274_Prop, nullptr));
		MemoryHandles_274.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineThrough4Points_Solve_MathVectorScale_1_Result), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_274_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_274;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_274(ExtendedExecuteContext.Factory, DispatchFn_274->Factory);
		(*DispatchFn_274->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_274, Predicates_274);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArraySetAtIndex_012
		static const FName DispatchName_275(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* DispatchFn_275 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_275);
		if (!ensureMsgf(DispatchFn_275 && DispatchFn_275->Factory && DispatchFn_275->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_275_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_275_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_275_Prop = FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineThrough4Points_bf40ae79_a31de868_DispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));
		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_275;
		MemoryHandles_275.Add(FRigVMMemoryHandle((uint8*)&(Control_Points), Invoke_RigVMDispatch_ArraySetAtIndex_012_Array_275_Prop, nullptr));
		MemoryHandles_275.Add(FRigVMMemoryHandle((uint8*)&(Literals::SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value), Invoke_RigVMDispatch_ArraySetAtIndex_012_Index_275_Prop, nullptr));
		MemoryHandles_275.Add(FRigVMMemoryHandle((uint8*)&(Point_3), Invoke_RigVMDispatch_ArraySetAtIndex_012_Element_275_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_275;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_275(ExtendedExecuteContext.Factory, DispatchFn_275->Factory);
		(*DispatchFn_275->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_275, Predicates_275);
	}
	URigVMNativized::Copy(Literals::SplineThrough4Points_ControlRigSplineFromPoints_Points, Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO);
	URigVMNativized::Copy(Point_0, Resolve_PropertyPath_TArray_FVector__0(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Work.SplineThrough4Points_Solve_MathVectorScale_3_Result, Resolve_PropertyPath_TArray_FVector__1(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Work.SplineThrough4Points_Solve_MathVectorScale_3_Result), Resolve_PropertyPath_TArray_FVector__1_X(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Work.SplineThrough4Points_Solve_MathVectorScale_3_Result), Resolve_PropertyPath_TArray_FVector__1_Y(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Work.SplineThrough4Points_Solve_MathVectorScale_3_Result), Resolve_PropertyPath_TArray_FVector__1_Z(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Work.SplineThrough4Points_Solve_MathVectorScale_1_Result, Resolve_PropertyPath_TArray_FVector__2(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_X(Work.SplineThrough4Points_Solve_MathVectorScale_1_Result), Resolve_PropertyPath_TArray_FVector__2_X(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Y(Work.SplineThrough4Points_Solve_MathVectorScale_1_Result), Resolve_PropertyPath_TArray_FVector__2_Y(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Resolve_PropertyPath_FVector_Z(Work.SplineThrough4Points_Solve_MathVectorScale_1_Result), Resolve_PropertyPath_TArray_FVector__2_Z(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	URigVMNativized::Copy(Point_3, Resolve_PropertyPath_TArray_FVector__3(Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO));
	FRigUnit_ControlRigSplineFromPoints::StaticExecute(ExecuteContext, Work.SplineThrough4Points_ControlRigSplineFromPoints_Points__IO, Literals::SplineThrough3Points_ControlRigSplineFromPoints_1_SplineMode, Literals::SplineIK_GetTransformItemArray_bInitial, Literals::SplineIK_DrawControlRigSpline_1_Detail, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Spline);
}
