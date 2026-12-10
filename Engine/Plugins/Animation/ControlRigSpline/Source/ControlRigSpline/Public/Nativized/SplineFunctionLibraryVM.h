// Copyright Epic Games, Inc. All Rights Reserved.
 
// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.

#pragma once
 
#include <RigVMCore/RigVMCore.h>
#include <RigVMModule.h>
#include <Units/Hierarchy/RigUnit_GetTransform.h>
#include <ControlRigSplineUnits.h>
#include <RigVMFunctions/Math/RigVMFunction_MathInt.h>
#include <RigVMFunctions/RigVMFunction_ControlFlow.h>
#include <RigVMFunctions/Execution/RigVMFunction_Sequence.h>
#include <RigVMFunctions/Math/RigVMFunction_MathTransform.h>
#include <Units/Hierarchy/RigUnit_SetTransform.h>
#include <Units/Debug/RigUnit_DebugTransform.h>
#include <Units/Highlevel/Hierarchy/RigUnit_TransformConstraint.h>
#include <Units/Highlevel/Hierarchy/RigUnit_AimBone.h>
#include <RigVMFunctions/Math/RigVMFunction_MathVector.h>
#include <RigVMFunctions/Math/RigVMFunction_MathFloat.h>
#include <Units/Execution/RigUnit_BeginExecution.h>
#include "SplineFromItems_d163cee4_d4b2dc1e_NativizedFn.h"
#include "SplineIK_523edc0b_8a005271_NativizedFn.h"
#include "AttachChainToSpline_074a52dc_ec1b1f75_NativizedFn.h"
#include "SplineThrough3Points_64e4e7de_9e9a108b_NativizedFn.h"
#include "SplineThrough4Points_bf40ae79_a31de868_NativizedFn.h"

#include "SplineFunctionLibraryVM.generated.h"
 
#define UE_API CONTROLRIGSPLINE_API

USTRUCT()
struct FSplineFunctionLibrary_FCachedRigElement_Array
{
	GENERATED_BODY()
	RIGVMNATIVIZED_ARRAYTYPE_BODY(FCachedRigElement)

	UPROPERTY()
	TArray<FCachedRigElement> Array;
};

USTRUCT()
struct FSplineFunctionLibraryVM_LiteralMemory : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FSplineFunctionLibraryVM_LiteralMemory() = default;

	FRigUnit_FitChainToCurve_DebugSettings SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings;
	FRigUnit_AimBone_DebugSettings SplineIK_AimBoneMath_DebugSettings;
	FTransform SplineIK_DebugTransformMutableItemSpace_2_WorldOffset = FTransform::Identity;
	FRigUnit_AimItem_Target SplineIK_AimBoneMath_Secondary;
	FVector SplineIK_FitChainToSplineCurveItemArray_1_SecondaryAxis = FVector::ZeroVector;
	FControlRigSpline LocalVariableDefault__SplineIK_local_spline;
	TArray<FVector> LocalVariableDefault__SplineIK_offset_positions;
	FRigElementKey SplineIK_DebugTransformMutableItemSpace_2_Space;
	TArray<FVector> LocalVariableDefault__SplineThrough4Points_Outputs;
	TArray<FConstraintParent> SplineIK_ParentConstraint_Parents;
	TArray<FTransform> LocalVariableDefault__SplineIK_template_transforms;
	FLinearColor SplineIK_DrawControlRigSpline_1_Color = FLinearColor(ForceInitToZero);
	TArray<FVector> SplineThrough4Points_ControlRigSplineFromPoints_Points;
	TArray<FVector> LocalVariableDefault__SplineIK_aim_transforms;
	TArray<FRigUnit_FitChainToCurve_Rotation> SplineIK_FitChainToSplineCurveItemArray_1_Rotations;
	FTransformFilter SplineIK_ParentConstraint_1_Filter;
	FTransformFilter SplineIK_ParentConstraint_Filter;
	FRigVMDebugDrawSettings SplineIK_DebugTransformMutableItemSpace_2_DebugDrawSettings;
	float SplineIK_FitChainToSplineCurveItemArray_1_Maximum = 0.f;
	int32 SplineIK_DrawControlRigSpline_1_Detail = 0;
	float SplineFromItems_ControlRigSplineFromPoints_1_Compression = 0.f;
	int32 SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision = 0;
	float SplineIK_ControlRigSplineFromPoints_1_Compression = 0.f;
	float SplineIK_DebugTransformMutableItemSpace_2_Thickness = 0.f;
	float SplineIK_DebugTransformMutableItemSpace_2_Scale = 0.f;
	int32 SplineIK_MathIntLess_B = 0;
	int32 SplineIK_MathIntSub_B = 0;
	int32 SplineThrough3Points_ArraySetAtIndex_Index = 0;
	int32 SplineThrough3Points_ArraySetAtIndex_2_Index = 0;
	float SplineThrough3Points_If_False = 0.f;
	int32 SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value = 0;
	int32 SplineIK_ArrayGetAtIndex_2_Index = 0;
	FRigUnit_ParentConstraint_AdvancedSettings SplineIK_ParentConstraint_AdvancedSettings;
	EControlRigCurveAlignment SplineIK_FitChainToSplineCurveItemArray_Alignment = (EControlRigCurveAlignment)0;
	ERigVMTransformSpace SplineFromItems_GetTransforms_GetTransform_Space = (ERigVMTransformSpace)0;
	ERigVMAnimEasingType SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType = (ERigVMAnimEasingType)0;
	bool SplineThrough3Points_If_Condition = true;
	bool SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren = true;
	EControlRigCurveAlignment SplineIK_FitChainToSplineCurveItemArray_1_Alignment = (EControlRigCurveAlignment)0;
	ERigUnitDebugTransformMode SplineIK_DebugTransformMutableItemSpace_2_Mode = (ERigUnitDebugTransformMode)0;
	ESplineType SplineThrough3Points_ControlRigSplineFromPoints_1_SplineMode = (ESplineType)0;
	bool SplineIK_GetTransformItemArray_bInitial = true;
	bool SplineFromItems_GetTransforms_GetTransform_bInitial = true;

	virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

USTRUCT()
struct FSplineFunctionLibraryVM_WorkMemory : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FSplineFunctionLibraryVM_WorkMemory() = default;

	FTransform SplineIK_ArrayIterator_3_Element = FTransform::Identity;
	FTransform SplineIK_GetTransform_Transform = FTransform::Identity;
	FTransform SplineIK_GetTransform_1_Transform = FTransform::Identity;
	FTransform SplineIK_AimBoneMath_Result = FTransform::Identity;
	FTransform SplineFromItems_GetTransforms_GetTransform_Transform = FTransform::Identity;
	FRigUnit_AimItem_Target SplineIK_AimBoneMath_Primary__IO;
	FQuat SplineFromItems_GetTransforms_ArrayAdd_1_Element = FQuat::Identity;
	FControlRigSpline SplineFromItems_Return_Spline;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorSub_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorSub_1_3_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector SplineIK_PositionFromControlRigSpline_Position = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorSub_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_Result = FVector::ZeroVector;
	FControlRigSpline AttachChainToSpline_Return_Spline;
	FVector SplineThrough4Points_Solve_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector SplineIK_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorScale_1_1_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_Entry_Point_3 = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_1_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorUnit_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorSub_1_Result = FVector::ZeroVector;
	FVector AttachChainToSpline_Entry_Primary_Axis = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_3_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Entry_Point_2 = FVector::ZeroVector;
	FControlRigSpline SplineIK_ControlRigSplineFromPoints_1_Spline;
	FControlRigSpline SplineThrough3Points_Return_Spline;
	FVector SplineThrough4Points_Solve_MathVectorSub_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_1_Result = FVector::ZeroVector;
	FControlRigSpline LocalVariable__SplineIK_template_spline;
	FVector AttachChainToSpline_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector AttachChainToSpline_Entry_Pole_Vector_Position = FVector::ZeroVector;
	FVector SplineThrough4Points_Solve_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_3_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorScale_Result = FVector::ZeroVector;
	FControlRigSpline SplineIK_Return_Output_Spline;
	FVector SplineThrough3Points_Entry_Point_0 = FVector::ZeroVector;
	FVector SplineIK_Entry_Primary_Axis = FVector::ZeroVector;
	FVector SplineFromItems_GetTransforms_ArrayAdd_2_Element = FVector::ZeroVector;
	FVector SplineIK_Entry_Up_Axis = FVector::ZeroVector;
	FVector SplineThrough4Points_Entry_Point_2 = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorAdd_Result = FVector::ZeroVector;
	FVector SplineIK_Entry_Secondary_Spline_Direction = FVector::ZeroVector;
	FControlRigSpline SplineThrough4Points_Return_Spline;
	FVector SplineThrough4Points_Entry_Point_1 = FVector::ZeroVector;
	FVector SplineThrough4Points_Entry_Point_0 = FVector::ZeroVector;
	FVector SplineIK_MathTransformTransformVector_1_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_Solve_MathVectorSub_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_2_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_Solve_MathVectorScale_Result = FVector::ZeroVector;
	FControlRigSpline SplineIK_ControlRigSplineFromPoints_Spline;
	FVector SplineThrough3Points_MathVectorSub_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorScale_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_2_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_MathVectorSub_4_Result = FVector::ZeroVector;
	FVector SplineFromItems_GetTransforms_ArrayAdd_3_Element = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_2_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_4_Result = FVector::ZeroVector;
	FVector SplineThrough4Points_Solve_MathVectorScale_3_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_Result = FVector::ZeroVector;
	FVector SplineIK_ClosestParameterFromControlRigSpline_Position = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_4_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Entry_Point_1 = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_1_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_2_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_2_1_Result = FVector::ZeroVector;
	TArray<FConstraintParent> SplineIK_ParentConstraint_Parents__IO;
	FRigElementKey SplineIK_ArrayGetAtIndex_1_Element;
	TArray<FVector> LocalVariable__GetTransforms_scaleArray;
	TArray<FSplineFunctionLibrary_FCachedRigElement_Array> SplineIK_ParentConstraint_ParentCaches;
	TArray<FConstraintParent> SplineIK_ParentConstraint_1_Parents__IO;
	TArray<FSplineFunctionLibrary_FCachedRigElement_Array> SplineIK_ParentConstraint_1_ParentCaches;
	TArray<FCachedRigElement> SplineIK_GetTransform_1_CachedIndex;
	TArray<FVector> SplineThrough4Points_Return_Control_Points;
	FRigElementKey SplineIK_ArrayGetAtIndex_2_Element;
	TArray<FCachedRigElement> SplineIK_ParentConstraint_ChildCache;
	TArray<FCachedRigElement> SplineIK_AimBoneMath_PrimaryCachedSpace;
	TArray<FCachedRigElement> SplineIK_AimBoneMath_SecondaryCachedSpace;
	TArray<FCachedRigElement> SplineIK_ParentConstraint_1_ChildCache;
	TArray<FVector> LocalVariable__SplineIK_aim_transforms;
	TArray<FTransform> SplineFromItems_Return_Transforms;
	TArray<FRigElementKey> SplineIK_Entry_Controls;
	TArray<bool> SplineIK_AimBoneMath_bIsInitialized;
	TArray<FVector> AttachChainToSpline_Entry_Points;
	TArray<FRigUnit_FitChainToCurve_WorkData> SplineIK_FitChainToSplineCurveItemArray_1_WorkData;
	TArray<FRigElementKey> AttachChainToSpline_Entry_Items;
	TArray<FRigUnit_FitChainToCurve_WorkData> SplineIK_FitChainToSplineCurveItemArray_WorkData;
	TArray<FVector> LocalVariable__SplineIK_offset_positions;
	TArray<FRigElementKey> SplineIK_Entry_Bones;
	TArray<FTransform> LocalVariable__SplineIK_template_transforms;
	TArray<FRigUnit_FitChainToCurve_WorkData> AttachChainToSpline_FitChainToSplineCurveItemArray_WorkData;
	FRigElementKey SplineIK_ArrayIterator_1_Element;
	TArray<FRigUnit_FitChainToCurve_WorkData> AttachChainToSpline_FitChainToSplineCurveItemArray_1_WorkData;
	TArray<FVector> SplineThrough3Points_RerouteNode_Array;
	TArray<FVector> SplineThrough4Points_ControlRigSplineFromPoints_Points__IO;
	TArray<FVector> LocalVariable__GetTransforms_posArray;
	TArray<FCachedRigElement> SplineIK_GetTransform_CachedIndex;
	TArray<FTransform> SplineIK_GetTransformItemArray_Transforms;
	TArray<FSplineFunctionLibrary_FCachedRigElement_Array> SplineIK_GetTransformItemArray_CachedIndex;
	TArray<FCachedRigElement> SplineFromItems_GetTransforms_GetTransform_CachedIndex;
	TArray<FVector> SplineIK_RigVMFunction_MathTransformArrayToSRT_Translations;
	TArray<FQuat> SplineIK_RigVMFunction_MathTransformArrayToSRT_Rotations;
	TArray<FVector> SplineIK_RigVMFunction_MathTransformArrayToSRT_Scales;
	TArray<FCachedRigElement> SplineIK_SetTransform_CachedIndex;
	TArray<FQuat> LocalVariable__GetTransforms_rotArray;
	FRigElementKey SplineIK_ArrayIterator_2_Element;
	TArray<FVector> SplineThrough3Points_Return_Control_Points;
	TArray<FRigElementKey> SplineFromItems_Entry_Items;
	FRigElementKey SplineFromItems_GetTransforms_ArrayIterator_3_Element;
	FName SplineIK_BranchNode_3_RigVMUnitNode_BlockToRun = NAME_None;
	FName SplineIK_ArrayIterator_3_BlockToRun = NAME_None;
	FName SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun = NAME_None;
	FName SplineIK_BranchNode_2_RigVMUnitNode_BlockToRun = NAME_None;
	FName SplineIK_Branch_RigVMUnitNode_BlockToRun = NAME_None;
	FName SplineIK_ArrayIterator_1_BlockToRun = NAME_None;
	FName SplineIK_Branch_1_RigVMUnitNode_BlockToRun = NAME_None;
	FName SplineIK_BranchNode_4_RigVMUnitNode_BlockToRun = NAME_None;
	FName AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun = NAME_None;
	FName SplineIK_ArrayIterator_2_BlockToRun = NAME_None;
	FName AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun = NAME_None;
	double SplineThrough3Points_Entry_t = 0.0;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatDiv_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_1_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAdd_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_Result = 0.f;
	float SplineThrough3Points_MathVectorDistance_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_MathFloatDiv_Result = 0.f;
	float SplineThrough3Points_If_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_1_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathIntToFloat_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_Result = 0.f;
	float SplineThrough3Points_MathFloatSub_1_B = 0.f;
	float SplineThrough3Points_MathFloatSub_1_Result = 0.f;
	float SplineThrough3Points_MathFloatDiv_2_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatSub_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_2_2_Result = 0.f;
	int32 SplineFromItems_GetTransforms_ArrayIterator_3_Count = 0;
	float SplineThrough3Points_MathFloatDiv_3_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_3_Result = 0.f;
	int32 SplineFromItems_GetTransforms_ArrayIterator_3_Index = 0;
	int32 AttachChainToSpline_Entry_Samples_Per_Segment = 0;
	float SplineThrough3Points_MathFloatSub_B = 0.f;
	float SplineThrough3Points_MathFloatSub_Result = 0.f;
	float SplineThrough3Points_MathFloatMul_Result = 0.f;
	float SplineThrough3Points_MathFloatDiv_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_Result = 0.f;
	int32 SplineFromItems_Entry_Samples_Per_Segment = 0;
	int32 SplineIK_MathIntSub_Result = 0;
	float SplineIK_ArrayIterator_2_Ratio = 0.f;
	float SplineThrough3Points_MathFloatDiv_2_1_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_2_1_Result = 0.f;
	int32 SplineIK_ArrayIterator_2_Count = 0;
	int32 SplineIK_ArrayIterator_2_Index = 0;
	float SplineIK_ClosestParameterFromControlRigSpline_U = 0.f;
	float SplineThrough3Points_MathFloatSub_1_1_B = 0.f;
	float SplineThrough3Points_MathFloatSub_1_1_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAbs_Result = 0.f;
	float SplineIK_ArrayIterator_1_Ratio = 0.f;
	int32 SplineIK_ArrayIterator_1_Count = 0;
	int32 SplineIK_ArrayIterator_1_Index = 0;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_B = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_A = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatAdd_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatDiv_Result = 0.f;
	int32 SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	float SplineThrough3Points_Get_A_and_C_MathFloatSub_Result = 0.f;
	float SplineIK_ArrayIterator_3_Ratio = 0.f;
	int32 SplineIK_ArrayIterator_3_Count = 0;
	int32 SplineIK_ArrayIterator_3_Index = 0;
	int32 SplineIK_DISPATCH_RigVMDispatch_ArrayGetNum_1_Num = 0;
	int32 SplineIK_ArrayGetNum_Num = 0;
	int32 SplineIK_Entry_Samples_Per_Segment = 0;
	int32 SplineFromItems_GetTransforms_ArrayAdd_2_Index = 0;
	float SplineThrough4Points_MathVectorDistance_Result = 0.f;
	float SplineThrough4Points_MathVectorDistance_1_Result = 0.f;
	float SplineThrough4Points_MathFloatAdd_Result = 0.f;
	float SplineThrough4Points_MathVectorDistance_2_Result = 0.f;
	float SplineThrough4Points_MathFloatAdd_1_Result = 0.f;
	float SplineThrough4Points_MathFloatDiv_Result = 0.f;
	float SplineThrough4Points_b0t1_MathFloatSub_Result = 0.f;
	float SplineThrough4Points_b0t1_MathFloatPow_Result = 0.f;
	int32 SplineFromItems_GetTransforms_ArrayAdd_3_Index = 0;
	int32 SplineFromItems_GetTransforms_ArrayAdd_1_Index = 0;
	float SplineThrough4Points_b3t1_MathFloatPow_Result = 0.f;
	int32 SplineFromItems_GetTransforms_ArrayAdd_Index = 0;
	float SplineFromItems_GetTransforms_ArrayIterator_3_Ratio = 0.f;
	float SplineThrough4Points_MathFloatDiv_1_Result = 0.f;
	float SplineThrough4Points_b0t2_MathFloatSub_Result = 0.f;
	float SplineThrough4Points_b0t2_MathFloatPow_Result = 0.f;
	float AttachChainToSpline_Entry_Draw_Spline_Thickness = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_A = 0.f;
	float SplineThrough4Points_b3t2_MathFloatPow_Result = 0.f;
	float SplineThrough4Points_b2t1_MathFloatMul_Result = 0.f;
	float SplineThrough4Points_b2t1_MathFloatMul_1_Result = 0.f;
	float SplineThrough4Points_b1t1_MathFloatSub_Result = 0.f;
	float SplineThrough4Points_b1t1_MathFloatMul_2_Result = 0.f;
	float SplineThrough4Points_b1t1_MathFloatMul_Result = 0.f;
	float SplineThrough4Points_b1t1_MathFloatMul_1_Result = 0.f;
	float SplineThrough4Points_b1t2_MathFloatSub_Result = 0.f;
	float SplineThrough4Points_b1t2_MathFloatMul_2_Result = 0.f;
	float SplineThrough4Points_b1t2_MathFloatMul_Result = 0.f;
	float SplineThrough4Points_b1t2_MathFloatMul_1_Result = 0.f;
	float SplineThrough4Points_Solve_MathFloatDiv_Result = 0.f;
	float SplineThrough4Points_Solve_MathFloatMul_1_Result = 0.f;
	float SplineThrough4Points_b2t2_MathFloatMul_1_Result = 0.f;
	float SplineThrough4Points_b2t1_MathFloatSub_Result = 0.f;
	float SplineThrough4Points_b2t1_MathFloatMul_2_Result = 0.f;
	float SplineThrough4Points_b2t2_MathFloatMul_Result = 0.f;
	float SplineThrough4Points_b2t2_MathFloatSub_Result = 0.f;
	float SplineThrough4Points_b2t2_MathFloatMul_2_Result = 0.f;
	float SplineThrough4Points_Solve_MathFloatDiv_4_Result = 0.f;
	float SplineThrough4Points_Solve_MathFloatDiv_3_Result = 0.f;
	float SplineThrough4Points_Solve_MathFloatDiv_1_Result = 0.f;
	float SplineThrough4Points_Solve_MathFloatSub_1_Result = 0.f;
	bool AttachChainToSpline_Entry_Draw_Spline = true;
	bool AttachChainToSpline_Entry_Stretch = true;
	ESplineType SplineFromItems_Entry_Spline_Mode = (ESplineType)0;
	bool SplineIK_MathIntEquals_Result = true;
	bool SplineIK_MathIntLess_Result = true;
	ESplineType SplineIK_Entry_Spline_Mode = (ESplineType)0;
	ESplineType AttachChainToSpline_Entry_Spline_Mode = (ESplineType)0;
	bool SplineIK_Entry_Stretch = true;
	bool SplineIK_Entry_debug = true;

	virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

USTRUCT()
struct FSplineFunctionLibraryVM_DispatchProperties
{
	GENERATED_BODY()
 
	FSplineFunctionLibraryVM_DispatchProperties() = default;
 
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayReset_000_Array;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayReset_001_Array;
	UPROPERTY()
	TArray<FQuat> Invoke_RigVMDispatch_ArrayReset_002_Array;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayIterator_003_Array;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayIterator_003_Element;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_003_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_003_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_003_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun = NAME_None;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayAdd_005_Array;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_ArrayAdd_005_Element = FTransform::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_005_Index = 0;
	UPROPERTY()
	TArray<FQuat> Invoke_RigVMDispatch_ArrayAdd_006_Array;
	UPROPERTY()
	FQuat Invoke_RigVMDispatch_ArrayAdd_006_Element = FQuat::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_006_Index = 0;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayAdd_007_Array;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_ArrayAdd_007_Element = FVector::ZeroVector;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_007_Index = 0;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayGetNum_008_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetNum_008_Num = 0;
	UPROPERTY()
	TArray<bool> Invoke_RigVMDispatch_ArrayClone_010_Array;
	UPROPERTY()
	TArray<bool> Invoke_RigVMDispatch_ArrayClone_010_Clone;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayGetNum_009_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetNum_009_Num = 0;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArraySetNum_011_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArraySetNum_011_Num = 0;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayIterator_004_Array;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_ArrayIterator_004_Element = FTransform::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_004_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_004_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_004_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_004_BlockToRun = NAME_None;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArraySetAtIndex_012_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArraySetAtIndex_012_Index = 0;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_ArraySetAtIndex_012_Element = FVector::ZeroVector;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_CoreEquals_013_A = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_CoreEquals_013_B = 0;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_013_Result = true;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayGetAtIndex_014_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_014_Index = 0;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_ArrayGetAtIndex_014_Element = FVector::ZeroVector;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index = 0;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_016_Condition = true;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_016_True = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_016_False = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_016_Result = 0.f;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayMake_017_Values;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayMake_017_Array;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayClone_4531_Array;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayClone_4531_Clone;
};

USTRUCT()
struct FSplineFunctionLibraryVM_LazyProperties
{
	GENERATED_BODY()
 
	FSplineFunctionLibraryVM_LazyProperties() = default;
 
	UPROPERTY()
	float True_171_1 = 0.f;
};

UCLASS()
class USplineFunctionLibraryVM final : public URigVMNativized
{
	GENERATED_BODY()
public:

	typedef FSplineFunctionLibraryVM_LiteralMemory FLiteral;
	typedef FSplineFunctionLibraryVM_WorkMemory FWork;
	typedef FSplineFunctionLibraryVM_DispatchProperties FDispatchProperties;
	typedef FSplineFunctionLibraryVM_LazyProperties FLazyProperties;

	UE_API USplineFunctionLibraryVM();
	UE_API virtual ~USplineFunctionLibraryVM() override;
 
	virtual uint32 GetVMHash() const override { return 3024488838; }

	UE_API virtual const TArray<FName>& GetEntryNames() const override;
 	UE_API virtual void SetExternalVariablesInstanceData(FRigVMExtendedExecuteContext& InExecuteContext, const TArray<FRigVMExternalVariable>& InExternalVariables, bool bAllowNullMemory = false) override;
 	UE_API virtual bool InitializeInstance(FRigVMExtendedExecuteContext& InExecuteContext, bool bCopyMemory = true) override;
	UE_API virtual ERigVMExecuteResult ExecuteVM(FRigVMExtendedExecuteContext& InExecuteContext, const FName& InEntryName) override;

protected:
	class FVariables : public FRigVMNativizedVMVariables
	{
	public:
	};

	struct FContext : FRigVMNativizedContext
	{
		FContext(FRigVMExtendedExecuteContext& InExecuteContext, FControlRigExecuteContext& InPublicContext)
		: FRigVMNativizedContext(InExecuteContext, InPublicContext)
		, PublicContext(InPublicContext)
		{
		}

		FControlRigExecuteContext& PublicContext;
		const FLiteral* Literal = nullptr;
		FWork* Work = nullptr;
		FVariables* Variables = nullptr;
	};
 
	struct FVariableInfo
	{
	};
 
	struct FEntryName
	{
		static inline FLazyName Forwards_Solve = FLazyName(TEXT("Forwards Solve"));
	};
 
	struct FBlockName
	{
		static inline FLazyName ExecuteContext = FLazyName(TEXT("ExecuteContext"));
		static inline FLazyName Completed = FLazyName(TEXT("Completed"));
		static inline FLazyName True = FLazyName(TEXT("True"));
		static inline FLazyName False = FLazyName(TEXT("False"));
		static inline FLazyName RunInstructions = FLazyName(TEXT("RunInstructions"));
 	};
 
	bool Invoke_RigVMDispatch_ArrayReset_000(
		FContext& Context,
		const TArray<FTransform>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_000_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayReset_001(
		FContext& Context,
		const TArray<FVector>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_001_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayReset_002(
		FContext& Context,
		const TArray<FQuat>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_002_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayIterator_003(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const FRigElementKey& Element,
		const int32& Index,
		const int32& Count,
		const float& Ratio,
		const FName& BlockToRun
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Index));
		static const FProperty* Count_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Count));
		static const FProperty* Ratio_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Ratio));
		static const FProperty* BlockToRun_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun));

		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Count, Count_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Ratio, Ratio_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&BlockToRun, BlockToRun_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_005(
		FContext& Context,
		const TArray<FTransform>& Array,
		const FTransform& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_005_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_005_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_005_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_006(
		FContext& Context,
		const TArray<FQuat>& Array,
		const FQuat& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_006_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_006_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_006_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_007(
		FContext& Context,
		const TArray<FVector>& Array,
		const FVector& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayGetNum_008(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const int32& Num
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_008_Array));
		static const FProperty* Num_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_008_Num));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Num, Num_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayClone_010(
		FContext& Context,
		const TArray<bool>& Array,
		const TArray<bool>& Clone
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayClone::Array:TArray<bool>,Clone:TArray<bool>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayClone::Array:TArray<bool>,Clone:TArray<bool>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayClone_010_Array));
		static const FProperty* Clone_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayClone_010_Clone));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Clone, Clone_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayGetNum_009(
		FContext& Context,
		const TArray<FTransform>& Array,
		const int32& Num
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FTransform>,Num:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FTransform>,Num:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_009_Array));
		static const FProperty* Num_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_009_Num));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Num, Num_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArraySetNum_011(
		FContext& Context,
		const TArray<FVector>& Array,
		const int32& Num
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetNum::Array:TArray<FVector>,Num:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Array));
		static const FProperty* Num_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArraySetNum_011_Num));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Num, Num_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayIterator_004(
		FContext& Context,
		const TArray<FTransform>& Array,
		const FTransform& Element,
		const int32& Index,
		const int32& Count,
		const float& Ratio,
		const FName& BlockToRun
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FTransform>,Element:FTransform,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FTransform>,Element:FTransform,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Index));
		static const FProperty* Count_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Count));
		static const FProperty* Ratio_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_Ratio));
		static const FProperty* BlockToRun_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_004_BlockToRun));

		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Count, Count_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Ratio, Ratio_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&BlockToRun, BlockToRun_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArraySetAtIndex_012(
		FContext& Context,
		const TArray<FVector>& Array,
		const int32& Index,
		const FVector& Element
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArraySetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Array));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Index));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArraySetAtIndex_012_Element));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_CoreEquals_013(
		FContext& Context,
		const int32& A,
		const int32& B,
		const bool& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* A_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_013_A));
		static const FProperty* B_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_013_B));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_013_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&A, A_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&B, B_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayGetAtIndex_014(
		FContext& Context,
		const TArray<FVector>& Array,
		const int32& Index,
		const FVector& Element
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FVector>,Index:int32,Element:FVector' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_014_Array));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_014_Index));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_014_Element));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayGetAtIndex_015(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const int32& Index,
		const FRigElementKey& Element
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Array));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Index));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_015_Element));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_016(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<float>& True,
		const TRigVMNativizedLazyValue<float>& False,
		const float& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:float,False:float,Result:float"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:float,False:float,Result:float' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_016_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_016_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<4>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Condition, Condition_Property, nullptr));
		MemoryHandles.Add(True.GetMemoryHandle());
		MemoryHandles.Add(False.GetMemoryHandle());
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayMake_017(
		FContext& Context,
		const TArray<FVector>& Values,
		const TArray<FVector>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayMake::Values:TArray<FVector>,Array:TArray<FVector>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayMake::Values:TArray<FVector>,Array:TArray<FVector>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FArrayProperty* Values_Property = CastFieldChecked<FArrayProperty>(FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayMake_017_Values)));
		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayMake_017_Array));

		TArray<FRigVMMemoryHandle> MemoryHandles;
		MemoryHandles.Reserve(Values.Num() + 1);
		for(const FVector& Values_Element : Values)
		{
			MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Values_Element, Values_Property->Inner, nullptr));
		}
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayClone_4531(
		FContext& Context,
		const TArray<FTransform>& Array,
		const TArray<FTransform>& Clone
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayClone::Array:TArray<bool>,Clone:TArray<bool>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayClone::Array:TArray<bool>,Clone:TArray<bool>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayClone_4531_Array));
		static const FProperty* Clone_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayClone_4531_Clone));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Clone, Clone_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	UE_API static const FQuat& Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0);
	UE_API static FQuat& Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0);
	UE_API static const FRigElementKey& Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0);
	UE_API static FRigElementKey& Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_TArray_FVector__0(const TArray<FVector>& Value_0);
	UE_API static FVector& Resolve_PropertyPath_TArray_FVector__0(TArray<FVector>& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_TArray_FVector__1(const TArray<FVector>& Value_0);
	UE_API static FVector& Resolve_PropertyPath_TArray_FVector__1(TArray<FVector>& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_X(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_X(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_TArray_FVector__1_X(const TArray<FVector>& Value_0);
	UE_API static double& Resolve_PropertyPath_TArray_FVector__1_X(TArray<FVector>& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_Y(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_Y(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_TArray_FVector__1_Y(const TArray<FVector>& Value_0);
	UE_API static double& Resolve_PropertyPath_TArray_FVector__1_Y(TArray<FVector>& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_Z(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_Z(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_TArray_FVector__1_Z(const TArray<FVector>& Value_0);
	UE_API static double& Resolve_PropertyPath_TArray_FVector__1_Z(TArray<FVector>& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_TArray_FVector__2(const TArray<FVector>& Value_0);
	UE_API static FVector& Resolve_PropertyPath_TArray_FVector__2(TArray<FVector>& Value_0);
	UE_API static const double& Resolve_PropertyPath_TArray_FVector__2_X(const TArray<FVector>& Value_0);
	UE_API static double& Resolve_PropertyPath_TArray_FVector__2_X(TArray<FVector>& Value_0);
	UE_API static const double& Resolve_PropertyPath_TArray_FVector__2_Y(const TArray<FVector>& Value_0);
	UE_API static double& Resolve_PropertyPath_TArray_FVector__2_Y(TArray<FVector>& Value_0);
	UE_API static const double& Resolve_PropertyPath_TArray_FVector__2_Z(const TArray<FVector>& Value_0);
	UE_API static double& Resolve_PropertyPath_TArray_FVector__2_Z(TArray<FVector>& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_TArray_FVector__3(const TArray<FVector>& Value_0);
	UE_API static FVector& Resolve_PropertyPath_TArray_FVector__3(TArray<FVector>& Value_0);
 

 
	UE_API ERigVMExecuteResult ExecuteEntry_Forwards_Solve(FContext& Context);
	UE_API ERigVMExecuteResult InvokeEntryByName(FContext& Context, const FName& InEntryName);
};
 
#undef UE_API
