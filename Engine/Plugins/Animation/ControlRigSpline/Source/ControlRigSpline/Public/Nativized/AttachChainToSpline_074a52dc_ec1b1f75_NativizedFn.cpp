// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "AttachChainToSpline_074a52dc_ec1b1f75_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AttachChainToSpline_074a52dc_ec1b1f75_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for AttachChainToSpline_074a52dc_ec1b1f75. Safe to call multiple times.
void AttachChainToSpline_074a52dc_ec1b1f75_Literals::InitializeLiterals()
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

// Initializes work memory defaults for AttachChainToSpline_074a52dc_ec1b1f75. Safe to call multiple times.
void FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	AttachChainToSpline_FitChainToSplineCurveItemArray_WorkData.SetNum(1);
	AttachChainToSpline_FitChainToSplineCurveItemArray_1_WorkData.SetNum(1);
	AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun = NAME_None;
	AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun = NAME_None;
	Frame.LazyBranchExecuteState.SetNumZeroed(33);
}

void FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, AttachChainToSpline_FitChainToSplineCurveItemArray_WorkData);
	URigVMNativized::CollectObjectReference(OutDependencies, AttachChainToSpline_FitChainToSplineCurveItemArray_1_WorkData);
	URigVMNativized::CollectObjectReference(OutDependencies, AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun);
}

const FQuat& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FRigElementKey& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__0(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__0(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__0(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[0];
	return Value_1;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	return Value_1;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__1_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	return Value_1;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__2_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__3(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__3(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75::Resolve_PropertyPath_TArray_FVector__3(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[3];
	return Value_1;
}

// /ControlRigSpline/SplineFunctionLibrary/SplineFunctionLibrary.SplineFunctionLibrary_C:AttachChainToSpline
FRigUnit_AttachChainToSpline_074a52dc_ec1b1f75_Execute()
{ 
	namespace Literals = AttachChainToSpline_074a52dc_ec1b1f75_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0023_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0024_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0026_True;
	TFunction<ERigVMExecuteResult()> RunBlock_0027_False;
	TFunction<ERigVMExecuteResult()> RunBlock_0032_RunInstructions;
	RunBlock_0023_True = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0032_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigUnit_FitChainToSplineCurveItemArray::StaticExecute(ExecuteContext, Items, Spline, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Alignment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision, Primary_Axis, Secondary_Axis, Pole_Vector_Position, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Rotations, Literals::SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.AttachChainToSpline_FitChainToSplineCurveItemArray_WorkData));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0024_False = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0032_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigUnit_FitChainToSplineCurveItemArray::StaticExecute(ExecuteContext, Items, Spline, Literals::SplineIK_FitChainToSplineCurveItemArray_Alignment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_SamplingPrecision, Primary_Axis, Secondary_Axis, Pole_Vector_Position, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Rotations, Literals::SplineIK_FitChainToSplineCurveItemArray_1_RotationEaseType, Literals::SplineIK_FitChainToSplineCurveItemArray_1_Maximum, Literals::SplineIK_FitChainToSplineCurveItemArray_1_bPropagateToChildren, Literals::SplineIK_FitChainToSplineCurveItemArray_1_DebugSettings, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.AttachChainToSpline_FitChainToSplineCurveItemArray_1_WorkData));
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0026_True = [&]() -> ERigVMExecuteResult { 
		if (const ERigVMExecuteResult BlockResult = RunBlock_0032_RunInstructions(); BlockResult != ERigVMExecuteResult::Succeeded) return BlockResult;
		FRigUnit_DrawControlRigSpline::StaticExecute(ExecuteContext, Spline, Literals::SplineIK_DrawControlRigSpline_1_Color, Draw_Spline_Thickness, Literals::SplineIK_DrawControlRigSpline_1_Detail);
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0027_False = [&]() -> ERigVMExecuteResult { 
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	RunBlock_0032_RunInstructions = [&]() -> ERigVMExecuteResult { 
		if (!Work.Frame.LazyBranchExecuteState[32].RequiresExecute(ExtendedExecuteContext.GetSliceHash(), ExtendedExecuteContext.GetHashForLazyBranch()))
		{ 
			return ERigVMExecuteResult::Succeeded;
		}
		FRigUnit_ControlRigSplineFromPoints::StaticExecute(ExecuteContext, Points, Spline_Mode, Literals::SplineIK_GetTransformItemArray_bInitial, Samples_Per_Segment, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Literals::SplineIK_ControlRigSplineFromPoints_1_Compression, Spline);
		return ERigVMExecuteResult::Succeeded;
	};
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun = NAME_None;
	while(Work.AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Stretch, Work.AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun);
	if(Work.AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
	{
		if (RunBlock_0023_True() != ERigVMExecuteResult::Succeeded) return;
	}
	if(Work.AttachChainToSpline_Branch_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
	{
		if (RunBlock_0024_False() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	Work.AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun = NAME_None;
	while(Work.AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	FRigVMFunction_ControlFlowBranch::StaticExecute(ExecuteContext, Draw_Spline, Work.AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun);
	if(Work.AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun == FLazyName(TEXT("True")))
	{
		if (RunBlock_0026_True() != ERigVMExecuteResult::Succeeded) return;
	}
	if(Work.AttachChainToSpline_BranchNode_RigVMUnitNode_BlockToRun == FLazyName(TEXT("False")))
	{
		if (RunBlock_0027_False() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigVMFunction_Sequence::StaticExecute(ExecuteContext);
	if (RunBlock_0032_RunInstructions() != ERigVMExecuteResult::Succeeded) return;
	// Jump Forward: Nothing to do here
}
