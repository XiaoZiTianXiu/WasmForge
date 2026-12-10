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

#include "SplineThrough3Points_64e4e7de_9e9a108b_NativizedFn.generated.h"

#define UE_API CONTROLRIGSPLINE_API

// Literal values for SplineThrough3Points_64e4e7de_9e9a108b. Initialized lazily on first execute.
namespace SplineThrough3Points_64e4e7de_9e9a108b_Literals
{
	static FRigUnit_FitChainToCurve_DebugSettings SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings;
	static FRigUnit_AimBone_DebugSettings SplineIK_AimBoneMath_DebugSettings;
	static FTransform SplineIK_DebugTransformMutableItemSpace_2_WorldOffset = FTransform::Identity;
	static FRigUnit_AimItem_Target SplineIK_AimBoneMath_Secondary;
	static FVector SplineIK_FitChainToSplineCurveItemArray_1_SecondaryAxis = FVector::ZeroVector;
	static FControlRigSpline LocalVariableDefault__SplineIK_local_spline;
	static TArray<FVector> LocalVariableDefault__SplineIK_offset_positions;
	static FRigElementKey SplineIK_DebugTransformMutableItemSpace_2_Space;
	static TArray<FVector> LocalVariableDefault__SplineThrough4Points_Outputs;
	static TArray<FConstraintParent> SplineIK_ParentConstraint_Parents;
	static TArray<FTransform> LocalVariableDefault__SplineIK_template_transforms;
	static FLinearColor SplineIK_DrawControlRigSpline_1_Color = FLinearColor(ForceInitToZero);
	static TArray<FVector> SplineThrough4Points_ControlRigSplineFromPoints_Points;
	static TArray<FVector> LocalVariableDefault__SplineIK_aim_transforms;
	static TArray<FRigUnit_FitChainToCurve_Rotation> SplineIK_FitChainToSplineCurveItemArray_1_Rotations;
	static FTransformFilter SplineIK_ParentConstraint_1_Filter;
	static FTransformFilter SplineIK_ParentConstraint_Filter;
	static FRigVMDebugDrawSettings SplineIK_DebugTransformMutableItemSpace_2_DebugDrawSettings;
	static float SplineIK_FitChainToSplineCurveItemArray_1_Maximum = 0.f;
	static int32 SplineIK_DrawControlRigSpline_1_Detail = 0;
	static float SplineFromItems_ControlRigSplineFromPoints_1_Compression = 0.f;
	static int32 SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision = 0;
	static float SplineIK_ControlRigSplineFromPoints_1_Compression = 0.f;
	static float SplineIK_DebugTransformMutableItemSpace_2_Thickness = 0.f;
	static float SplineIK_DebugTransformMutableItemSpace_2_Scale = 0.f;
	static int32 SplineIK_MathIntLess_B = 0;
	static int32 SplineIK_MathIntSub_B = 0;
	static int32 SplineThrough3Points_ArraySetAtIndex_Index = 0;
	static int32 SplineThrough3Points_ArraySetAtIndex_2_Index = 0;
	static float SplineThrough3Points_If_False = 0.f;
	static int32 SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Value = 0;
	static int32 SplineIK_ArrayGetAtIndex_2_Index = 0;
	static FRigUnit_ParentConstraint_AdvancedSettings SplineIK_ParentConstraint_AdvancedSettings;
	static EControlRigCurveAlignment SplineIK_FitChainToSplineCurveItemArray_Alignment = (EControlRigCurveAlignment)0;
	static ERigVMTransformSpace SplineFromItems_GetTransforms_GetTransform_Space = (ERigVMTransformSpace)0;
	static ERigVMAnimEasingType SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType = (ERigVMAnimEasingType)0;
	static bool SplineThrough3Points_If_Condition = true;
	static bool SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren = true;
	static EControlRigCurveAlignment SplineIK_FitChainToSplineCurveItemArray_1_Alignment = (EControlRigCurveAlignment)0;
	static ERigUnitDebugTransformMode SplineIK_DebugTransformMutableItemSpace_2_Mode = (ERigUnitDebugTransformMode)0;
	static ESplineType SplineThrough3Points_ControlRigSplineFromPoints_1_SplineMode = (ESplineType)0;
	static bool SplineIK_GetTransformItemArray_bInitial = true;
	static bool SplineFromItems_GetTransforms_GetTransform_bInitial = true;
	static bool bLiteralsInitialized = false;
	void InitializeLiterals();
} // namespace SplineThrough3Points_64e4e7de_9e9a108b_Literals

// Work memory for SplineThrough3Points_64e4e7de_9e9a108b.
USTRUCT()
struct FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_Work : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_Work() = default;


	FVector SplineThrough3Points_Get_A_and_C_MathVectorSub_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_1_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorUnit_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_3_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_3_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorAdd_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorScale_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_2_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_4_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_4_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_Get_A_and_C_MathVectorAdd_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorAdd_1_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorScale_2_1_Result = FVector::ZeroVector;
	FVector SplineThrough3Points_MathVectorSub_2_1_Result = FVector::ZeroVector;
	TArray<FVector> SplineThrough3Points_RerouteNode_Array;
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
	float SplineThrough3Points_MathFloatDiv_3_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_3_Result = 0.f;
	float SplineThrough3Points_MathFloatSub_B = 0.f;
	float SplineThrough3Points_MathFloatSub_Result = 0.f;
	float SplineThrough3Points_MathFloatMul_Result = 0.f;
	float SplineThrough3Points_MathFloatDiv_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_Result = 0.f;
	float SplineThrough3Points_MathFloatDiv_2_1_B = 0.f;
	float SplineThrough3Points_MathFloatDiv_2_1_Result = 0.f;
	float SplineThrough3Points_MathFloatSub_1_1_B = 0.f;
	float SplineThrough3Points_MathFloatSub_1_1_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatAbs_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_B = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatSub_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathIntToFloat_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_A = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatPow_1_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatAdd_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_Projection_Ratio_MathFloatDiv_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_MathFloatSub_Result = 0.f;
	float SplineThrough3Points_Get_A_and_C_ABC_Ratio_MathFloatPow_A = 0.f;

	// Call frame for nativized execution; not a UPROPERTY.
	FRigVMExecuteCallFrame Frame;

	// Lazy init flag; not a UPROPERTY.
	bool bInitialized = false;

	// Initializes work memory defaults. Safe to call multiple times (lazy).
	UE_API void Initialize();

	UE_API virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

// Lazy properties for SplineThrough3Points_64e4e7de_9e9a108b.
USTRUCT()
struct FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_LazyProperties
{
	GENERATED_BODY()

	FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_LazyProperties() = default;

	UPROPERTY()
	float True_171_1 = 0.f;
};

// Dispatch properties for SplineThrough3Points_64e4e7de_9e9a108b.
USTRUCT()
struct FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties
{
	GENERATED_BODY()

	FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_DispatchProperties() = default;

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

// Nativized callable: /ControlRigSpline/SplineFunctionLibrary/SplineFunctionLibrary.SplineFunctionLibrary_C:SplineThrough3Points
USTRUCT(meta=(NativizedCallableHash="4255252240", DisplayName="SplineThrough3Points (Nativized)"))
struct FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b : public FRigUnitMutable
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	UPROPERTY(meta=(Input))
	FVector Point_0 = FVector::ZeroVector;
	UPROPERTY(meta=(Input))
	FVector Point_1 = FVector::ZeroVector;
	UPROPERTY(meta=(Input))
	FVector Point_2 = FVector::ZeroVector;
	UPROPERTY(meta=(Input))
	double t = 0.0;
	UPROPERTY(meta=(Output))
	TArray<FVector> Control_Points;
	UPROPERTY(meta=(Output))
	FControlRigSpline Spline;

	UPROPERTY(meta=(Hidden))
	FRigUnit_SplineThrough3Points_64e4e7de_9e9a108b_Work Work;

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

	// Validity key: regenerate when any of these change.
	static constexpr uint32 FunctionHash = 2660896907u;
	static constexpr uint16 CodeGenVersion = 1;
	static constexpr int32 RigVMObjectVersion = 27;
};

#undef UE_API
