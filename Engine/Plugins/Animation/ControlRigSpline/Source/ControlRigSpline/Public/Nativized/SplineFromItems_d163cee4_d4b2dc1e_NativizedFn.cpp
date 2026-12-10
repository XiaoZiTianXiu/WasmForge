// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#include "SplineFromItems_d163cee4_d4b2dc1e_NativizedFn.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SplineFromItems_d163cee4_d4b2dc1e_NativizedFn)

#include "Templates/Function.h"

// Initializes literal values for SplineFromItems_d163cee4_d4b2dc1e. Safe to call multiple times.
void SplineFromItems_d163cee4_d4b2dc1e_Literals::InitializeLiterals()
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

// Initializes work memory defaults for SplineFromItems_d163cee4_d4b2dc1e. Safe to call multiple times.
void FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_Work::Initialize()
{
	if (bInitialized) return;
	bInitialized = true;

	SplineFromItems_GetTransforms_GetTransform_CachedIndex.SetNum(1);
	SplineFromItems_GetTransforms_ArrayIterator_3_Element.Type = ERigElementType::None;
	SplineFromItems_GetTransforms_ArrayIterator_3_Element.Name = TEXT("");
	SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun = NAME_None;
	Frame.LazyBranchExecuteState.SetNumZeroed(1);
}

void FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_Work::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__GetTransforms_scaleArray);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__GetTransforms_posArray);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__GetTransforms_rotArray);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayIterator_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayIterator_3_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayIterator_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayAdd_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, SplineFromItems_GetTransforms_ArrayIterator_3_Ratio);
}

const FQuat& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const FRigElementKey& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FConstraintParent__0_Item(*const_cast<TArray<FConstraintParent>*>(&Value_0));
}

FRigElementKey& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0)
{ 
	FConstraintParent& Value_1 = Value_0[0];
	FRigElementKey& Value_2 = Value_1.Item;
	return Value_2;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Axis;
	return Value_1;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0)
{ 
	return Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(*const_cast<FRigUnit_AimItem_Target*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0)
{ 
	FVector& Value_1 = Value_0.Target;
	return Value_1;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__0(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__0(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__0(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[0];
	return Value_1;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	return Value_1;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__1_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__1_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[1];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	return Value_1;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2_X(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_X(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2_X(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2_Y(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Y(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2_Y(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2_Z(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__2_Z(*const_cast<TArray<FVector>*>(&Value_0));
}

double& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__2_Z(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[2];
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__3(const TArray<FVector>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FVector__3(*const_cast<TArray<FVector>*>(&Value_0));
}

FVector& FRigUnit_SplineFromItems_d163cee4_d4b2dc1e::Resolve_PropertyPath_TArray_FVector__3(TArray<FVector>& Value_0)
{ 
	FVector& Value_1 = Value_0[3];
	return Value_1;
}

// /ControlRigSpline/SplineFunctionLibrary/SplineFunctionLibrary.SplineFunctionLibrary_C:SplineFromItems
FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_Execute()
{ 
	namespace Literals = SplineFromItems_d163cee4_d4b2dc1e_Literals;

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
	TFunction<ERigVMExecuteResult()> RunBlock_0000_ExecuteContext;
	RunBlock_0000_ExecuteContext = [&]() -> ERigVMExecuteResult { 
		ExtendedExecuteContext.BeginLoopSlice(Work.SplineFromItems_GetTransforms_ArrayIterator_3_Count, Work.SplineFromItems_GetTransforms_ArrayIterator_3_Index);
		FRigUnit_GetTransform::StaticExecute(ExecuteContext, Work.SplineFromItems_GetTransforms_ArrayIterator_3_Element, Literals::SplineFromItems_GetTransforms_GetTransform_Space, Literals::SplineFromItems_GetTransforms_GetTransform_bInitial, Work.SplineFromItems_GetTransforms_GetTransform_Transform, URigVMNativized::GetOperandSlice(ExtendedExecuteContext, Work.SplineFromItems_GetTransforms_GetTransform_CachedIndex));
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_005
			static const FName DispatchName_9(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32"));
			const FRigVMFunction* DispatchFn_9 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_9);
			if (!ensureMsgf(DispatchFn_9 && DispatchFn_9->Factory && DispatchFn_9->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_005_Array_9_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_005_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_005_Element_9_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_005_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_005_Index_9_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_005_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_9;
			MemoryHandles_9.Add(FRigVMMemoryHandle((uint8*)&(Transforms), Invoke_RigVMDispatch_ArrayAdd_005_Array_9_Prop, nullptr));
			MemoryHandles_9.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_GetTransform_Transform), Invoke_RigVMDispatch_ArrayAdd_005_Element_9_Prop, nullptr));
			MemoryHandles_9.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_Index), Invoke_RigVMDispatch_ArrayAdd_005_Index_9_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_9;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_9(ExtendedExecuteContext.Factory, DispatchFn_9->Factory);
			(*DispatchFn_9->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_9, Predicates_9);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Rotation(Work.SplineFromItems_GetTransforms_GetTransform_Transform), Work.SplineFromItems_GetTransforms_ArrayAdd_1_Element);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_006
			static const FName DispatchName_11(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32"));
			const FRigVMFunction* DispatchFn_11 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_11);
			if (!ensureMsgf(DispatchFn_11 && DispatchFn_11->Factory && DispatchFn_11->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_006_Array_11_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_006_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_006_Element_11_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_006_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_006_Index_11_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_006_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_11;
			MemoryHandles_11.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__GetTransforms_rotArray), Invoke_RigVMDispatch_ArrayAdd_006_Array_11_Prop, nullptr));
			MemoryHandles_11.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_1_Element), Invoke_RigVMDispatch_ArrayAdd_006_Element_11_Prop, nullptr));
			MemoryHandles_11.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_1_Index), Invoke_RigVMDispatch_ArrayAdd_006_Index_11_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_11;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_11(ExtendedExecuteContext.Factory, DispatchFn_11->Factory);
			(*DispatchFn_11->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_11, Predicates_11);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Translation(Work.SplineFromItems_GetTransforms_GetTransform_Transform), Work.SplineFromItems_GetTransforms_ArrayAdd_3_Element);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_007
			static const FName DispatchName_13(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32"));
			const FRigVMFunction* DispatchFn_13 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_13);
			if (!ensureMsgf(DispatchFn_13 && DispatchFn_13->Factory && DispatchFn_13->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_007_Array_13_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_007_Element_13_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_007_Index_13_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_13;
			MemoryHandles_13.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__GetTransforms_posArray), Invoke_RigVMDispatch_ArrayAdd_007_Array_13_Prop, nullptr));
			MemoryHandles_13.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_3_Element), Invoke_RigVMDispatch_ArrayAdd_007_Element_13_Prop, nullptr));
			MemoryHandles_13.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_3_Index), Invoke_RigVMDispatch_ArrayAdd_007_Index_13_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_13;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_13(ExtendedExecuteContext.Factory, DispatchFn_13->Factory);
			(*DispatchFn_13->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_13, Predicates_13);
		}
		URigVMNativized::Copy(Resolve_PropertyPath_FTransform_Scale3D(Work.SplineFromItems_GetTransforms_GetTransform_Transform), Work.SplineFromItems_GetTransforms_ArrayAdd_2_Element);
		{ // Dispatch: Invoke_RigVMDispatch_ArrayAdd_007
			static const FName DispatchName_15(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32"));
			const FRigVMFunction* DispatchFn_15 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_15);
			if (!ensureMsgf(DispatchFn_15 && DispatchFn_15->Factory && DispatchFn_15->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32' not found or invalid"))) return ERigVMExecuteResult::Failed;
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_007_Array_15_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Array));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_007_Element_15_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Element));
			static const FProperty* Invoke_RigVMDispatch_ArrayAdd_007_Index_15_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayAdd_007_Index));
			TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles_15;
			MemoryHandles_15.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__GetTransforms_scaleArray), Invoke_RigVMDispatch_ArrayAdd_007_Array_15_Prop, nullptr));
			MemoryHandles_15.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_2_Element), Invoke_RigVMDispatch_ArrayAdd_007_Element_15_Prop, nullptr));
			MemoryHandles_15.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayAdd_2_Index), Invoke_RigVMDispatch_ArrayAdd_007_Index_15_Prop, nullptr));
			FRigVMPredicateBranchArray Predicates_15;
			TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_15(ExtendedExecuteContext.Factory, DispatchFn_15->Factory);
			(*DispatchFn_15->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_15, Predicates_15);
		}
		ExtendedExecuteContext.EndLoopSlice();
		// Jump Backward: Nothing to do here
		return ERigVMExecuteResult::Succeeded;
	};
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_000
		static const FName DispatchName_0(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>"));
		const FRigVMFunction* DispatchFn_0 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_0);
		if (!ensureMsgf(DispatchFn_0 && DispatchFn_0->Factory && DispatchFn_0->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_000_Array_0_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_000_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_0;
		MemoryHandles_0.Add(FRigVMMemoryHandle((uint8*)&(Transforms), Invoke_RigVMDispatch_ArrayReset_000_Array_0_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_0;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_0(ExtendedExecuteContext.Factory, DispatchFn_0->Factory);
		(*DispatchFn_0->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_0, Predicates_0);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_001
		static const FName DispatchName_1(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>"));
		const FRigVMFunction* DispatchFn_1 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_1);
		if (!ensureMsgf(DispatchFn_1 && DispatchFn_1->Factory && DispatchFn_1->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_001_Array_1_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_001_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_1;
		MemoryHandles_1.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__GetTransforms_posArray), Invoke_RigVMDispatch_ArrayReset_001_Array_1_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_1;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_1(ExtendedExecuteContext.Factory, DispatchFn_1->Factory);
		(*DispatchFn_1->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_1, Predicates_1);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_001
		static const FName DispatchName_2(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>"));
		const FRigVMFunction* DispatchFn_2 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_2);
		if (!ensureMsgf(DispatchFn_2 && DispatchFn_2->Factory && DispatchFn_2->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_001_Array_2_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_001_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_2;
		MemoryHandles_2.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__GetTransforms_scaleArray), Invoke_RigVMDispatch_ArrayReset_001_Array_2_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_2;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_2(ExtendedExecuteContext.Factory, DispatchFn_2->Factory);
		(*DispatchFn_2->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_2, Predicates_2);
	}
	{ // Dispatch: Invoke_RigVMDispatch_ArrayReset_002
		static const FName DispatchName_3(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>"));
		const FRigVMFunction* DispatchFn_3 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_3);
		if (!ensureMsgf(DispatchFn_3 && DispatchFn_3->Factory && DispatchFn_3->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayReset_002_Array_3_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayReset_002_Array));
		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles_3;
		MemoryHandles_3.Add(FRigVMMemoryHandle((uint8*)&(Work.LocalVariable__GetTransforms_rotArray), Invoke_RigVMDispatch_ArrayReset_002_Array_3_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_3;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_3(ExtendedExecuteContext.Factory, DispatchFn_3->Factory);
		(*DispatchFn_3->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_3, Predicates_3);
	}
	Work.SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun = NAME_None;
	while(Work.SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
	{ // Dispatch: Invoke_RigVMDispatch_ArrayIterator_003
		static const FName DispatchName_5(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* DispatchFn_5 = ExtendedExecuteContext.FindDispatchFunction(DispatchName_5);
		if (!ensureMsgf(DispatchFn_5 && DispatchFn_5->Factory && DispatchFn_5->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return;
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Array_5_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Array));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Element_5_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Element));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Index_5_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Index));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Count_5_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Count));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_Ratio_5_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_Ratio));
		static const FProperty* Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun_5_Prop = FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigUnit_SplineFromItems_d163cee4_d4b2dc1e_DispatchProperties, Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun));
		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles_5;
		MemoryHandles_5.Add(FRigVMMemoryHandle((uint8*)&(Items), Invoke_RigVMDispatch_ArrayIterator_003_Array_5_Prop, nullptr));
		MemoryHandles_5.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayIterator_3_Element), Invoke_RigVMDispatch_ArrayIterator_003_Element_5_Prop, nullptr));
		MemoryHandles_5.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayIterator_3_Index), Invoke_RigVMDispatch_ArrayIterator_003_Index_5_Prop, nullptr));
		MemoryHandles_5.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayIterator_3_Count), Invoke_RigVMDispatch_ArrayIterator_003_Count_5_Prop, nullptr));
		MemoryHandles_5.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayIterator_3_Ratio), Invoke_RigVMDispatch_ArrayIterator_003_Ratio_5_Prop, nullptr));
		MemoryHandles_5.Add(FRigVMMemoryHandle((uint8*)&(Work.SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun), Invoke_RigVMDispatch_ArrayIterator_003_BlockToRun_5_Prop, nullptr));
		FRigVMPredicateBranchArray Predicates_5;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard_5(ExtendedExecuteContext.Factory, DispatchFn_5->Factory);
		(*DispatchFn_5->FunctionPtr)(ExtendedExecuteContext, MemoryHandles_5, Predicates_5);
	}
	if(Work.SplineFromItems_GetTransforms_ArrayIterator_3_BlockToRun == FLazyName(TEXT("ExecuteContext")))
	{
		if (RunBlock_0000_ExecuteContext() != ERigVMExecuteResult::Succeeded) return;
	}
	}
	FRigUnit_ControlRigSplineFromPoints::StaticExecute(ExecuteContext, Work.LocalVariable__GetTransforms_posArray, Spline_Mode, Literals::SplineFromItems_GetTransforms_GetTransform_bInitial, Samples_Per_Segment, Literals::SplineFromItems_ControlRigSplineFromPoints_1_Compression, Literals::SplineFromItems_ControlRigSplineFromPoints_1_Compression, Spline);
}
