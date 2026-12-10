// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#pragma once

#include <RigVMCore/RigVMCore.h>
#include <RigVMModule.h>
#include <RigVMFunctions/Execution/RigVMFunction_Sequence.h>
#include <RigVMFunctions/RigVMFunction_ControlFlow.h>
#include <Units/Hierarchy/RigUnit_SetTransform.h>
#include <Units/Hierarchy/RigUnit_GetTransform.h>
#include <RigVMFunctions/Debug/RigVMFunction_DebugLine.h>
#include <Units/Highlevel/Hierarchy/RigUnit_AimBone.h>
#include <RigVMFunctions/Debug/RigVMFunction_DebugTransform.h>
#include <Units/Highlevel/Hierarchy/RigUnit_TransformConstraint.h>
#include <RigVMFunctions/Math/RigVMFunction_MathVector.h>
#include <RigVMFunctions/Math/RigVMFunction_MathFloat.h>
#include <RigVMFunctions/Math/RigVMFunction_MathMatrix.h>
#include <RigVMFunctions/Math/RigVMFunction_MathQuaternion.h>
#include <Units/Simulation/RigUnit_SpringInterp.h>
#include <Units/Highlevel/Hierarchy/RigUnit_CCDIK.h>
#include <Units/Hierarchy/RigUnit_SetControlColor.h>
#include <RigVMFunctions/Math/RigVMFunction_MathBool.h>
#include <Units/Hierarchy/RigUnit_SetControlVisibility.h>
#include <RigVMFunctions/Math/RigVMFunction_MathInt.h>
#include <RigVMFunctions/Debug/RigVMFunction_DebugPrimitives.h>
#include <Units/Collision/RigUnit_WorldCollision.h>
#include <Units/Hierarchy/RigUnit_BoneName.h>
#include <Units/Hierarchy/RigUnit_ProjectTransformToNewParent.h>
#include <Units/Highlevel/Hierarchy/RigUnit_TwoBoneIKSimple.h>
#include <Units/Execution/RigUnit_Collection.h>
#include <Units/Execution/RigUnit_Item.h>
#include <Units/Execution/RigUnit_Hierarchy.h>
#include <RigVMFunctions/Math/RigVMFunction_MathTransform.h>
#include <Units/Execution/RigUnit_DynamicHierarchy.h>
#include <RigVMFunctions/RigVMFunction_Name.h>
#include <Units/Hierarchy/RigUnit_Metadata.h>
#include <RigVMFunctions/Math/RigVMFunction_MathDouble.h>
#include <Units/Hierarchy/RigUnit_SetControlOffset.h>
#include <Units/Modules/RigUnit_ConnectionCandidates.h>
#include <RigVMFunctions/RigVMFunction_String.h>
#include <RigVMFunctions/Math/RigVMFunction_MathBox.h>
#include <Units/Execution/RigUnit_BeginExecution.h>

#include "Local_Chain_Dynamics_723c6daf_3d6484df_NativizedFn.generated.h"

#define UE_API CONTROLRIG_API

// Literal values for Local_Chain_Dynamics_723c6daf_3d6484df. Initialized lazily on first execute.
namespace Local_Chain_Dynamics_723c6daf_3d6484df_Literals
{
	static FRigUnit_AimConstraint_AdvancedSettings Piston_AimConstraintLocalSpaceOffset_AdvancedSettings;
	static FRigUnit_AimBone_DebugSettings Local_Chain_Dynamics_AimBoneMath_2_DebugSettings;
	static FRigUnit_AimBone_DebugSettings IKThreeBone_v2_AimItem_1_1_1_1_DebugSettings;
	static FRigUnit_TwoBoneIKSimple_DebugSettings IKTwoBone_TwoBoneIKSimplePerItem_DebugSettings;
	static FRigUnit_AimBone_DebugSettings AimAt_AimBoneMath_DebugSettings;
	static FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Local = FTransform::Identity;
	static FTransform AimAt_DebugLineItemSpace_WorldOffset = FTransform::Identity;
	static FRigPose IKThreeBone_Return_Pose;
	static FRigUnit_AimConstraint_WorldUp Piston_AimConstraintLocalSpaceOffset_1_WorldUp;
	static FQuat Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Current = FQuat::Identity;
	static FVector Color_Module_Controls_Get_Module_Metadata_4_1_Default = FVector::ZeroVector;
	static FVector Local_Chain_Dynamics_Rotate_Vector_Vector = FVector::ZeroVector;
	static FVector ChainDynamics_SpringInterpVectorV2_Force = FVector::ZeroVector;
	static FVector DrawSlopeRectangle_MathVectorAdd_1_1_B = FVector::ZeroVector;
	static FVector DrawSlopeRectangle_MathVectorAdd_2_B = FVector::ZeroVector;
	static FRigElementKey Piston_GetTransform_2_Item;
	static FLinearColor DrawItems_DebugTransformMutableItemSpace_Color = FLinearColor(ForceInitToZero);
	static FLinearColor AimAt_DebugLineItemSpace_1_Color = FLinearColor(ForceInitToZero);
	static TArray<FConstraintParent> Piston_AimConstraintLocalSpaceOffset_Parents;
	static TArray<FQuat> LocalVariableDefault__GetTransforms_rotArray;
	static FRigElementKey LocalVariableDefault__Control_Stack_at_Position_the_null;
	static FRigElementKey LocalVariableDefault__GetLengthOfChain_currentElement;
	static FLinearColor AimAt_DebugLineItemSpace_Color = FLinearColor(ForceInitToZero);
	static FRigElementKey Control_Stack_at_Position_SpawnControl_Parent;
	static TArray<FTransform> LocalVariableDefault__GetTransforms_transformArray;
	static FRigElementKey LocalVariableDefault__Find_first_in_Hierarchy_found_item;
	static FLinearColor Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default = FLinearColor(ForceInitToZero);
	static TArray<FVector> LocalVariableDefault__GetTransforms_posArray;
	static FRigElementKey ReparentControls_SwitchParent_1_Parent;
	static FLinearColor IKTwoBone_DebugLineItemSpace_Color = FLinearColor(ForceInitToZero);
	static FRigElementKey LocalVariableDefault__FindClosestBone_closestBone;
	static FLinearColor Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Color = FLinearColor(ForceInitToZero);
	static FLinearColor DrawSlopeRectangle_DebugLineItemSpace_Color = FLinearColor(ForceInitToZero);
	static TArray<double> LocalVariableDefault__Local_Chain_Dynamics_v02_Blend_Values;
	static TArray<FRigElementKey> LocalVariableDefault__Clamp_Array_final_array;
	static TArray<TEnumAsByte<EObjectTypeQuery>> DrawSlopeRectangle_SphereTraceByObjectTypes_ObjectTypes;
	static TArray<FRigUnit_CCDIK_RotationLimitPerItem> ChainDynamics_CCDIKItemArray_RotationLimits;
	static TArray<FConstraintParent> TwistBones_RotationConstraint_Parents;
	static FString HideControls_SetControlVisibility_Pattern;
	static TArray<int32> Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_ParentIndices;
	static FName Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Name = NAME_None;
	static FName Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	static FName Add_Null_Above_Replace_New = NAME_None;
	static FName Color_Module_Controls_Get_Module_Metadata_4_1_Name = NAME_None;
	static FName Control_Stack_at_Position_Concat_2_B = NAME_None;
	static FName Control_Stack_at_Position_Concat_1_1_B = NAME_None;
	static FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	static FName Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Name = NAME_None;
	static FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Name = NAME_None;
	static FName Create_Bone_Chain_Concat_Concat_B = NAME_None;
	static FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Name = NAME_None;
	static FName Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Name = NAME_None;
	static FName Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Name = NAME_None;
	static FName Control_Stack_at_Position_SetMetadataTag_Tag = NAME_None;
	static FName Create_Bone_Chain_Concat_1_Concat_3_B = NAME_None;
	static FName Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Name = NAME_None;
	static FName Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	static double Axis_to_Bool_Greater_B = 0.0;
	static FRigVMDebugDrawSettings AimAt_DebugLineItemSpace_DebugDrawSettings;
	static float ChainDynamics_SpringInterpVectorV2_TargetVelocityAmount = 0.f;
	static int32 ChainDynamics_CCDIKItemArray_MaxIterations = 0;
	static float LocalVariableDefault__ColorizeControls_position = 0.f;
	static float Piston_DebugTransformMutableItemSpace_1_Scale = 0.f;
	static int32 TwistBones_MathIntSub_B = 0;
	static float LocalVariable__FunctionLibrary___FindClosestBone_VariableNode_1_Value = 0.f;
	static int32 LocalVariableDefault__GetLengthOfChain_57_numBones = 0;
	static float LocalVariable__FunctionLibrary___ColorizeControls_VariableNode_1_Value = 0.f;
	static float ChainDynamics_CCDIKItemArray_BaseRotationLimit = 0.f;
	static float TwistBones_DebugTransformMutableItemSpace_Scale = 0.f;
	static float AimAt_DebugLineItemSpace_Thickness = 0.f;
	static float IKThreeBone_IKTwoBone_1_Stretch_Start_Ratio = 0.f;
	static float TwistBones_MathFloatAdd_B = 0.f;
	static float IKThreeBone_IKTwoBone_1_Line_Thickness = 0.f;
	static float SnapTransform_SetTransform_Weight = 0.f;
	static float DrawSlopeRectangle_DebugLineItemSpace_Thickness = 0.f;
	static float ColorizeControls_MathFloatIsNearlyZero_Tolerance = 0.f;
	static float ComputePoleVector_DebugTransformMutableItemSpace_Scale = 0.f;
	static int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Index = 0;
	static int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Index = 0;
	static int32 Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_B = 0;
	static int32 Create_Bone_Chain_RigVMFunction_StringPadInteger_Digits = 0;
	static float Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_Scale = 0.f;
	static FFilterOptionPerAxis Piston_AimConstraintLocalSpaceOffset_Filter;
	static FRigUnit_ParentConstraint_AdvancedSettings FKChain_ParentConstraint_AdvancedSettings;
	static FRigUnit_RotationConstraint_AdvancedSettings TwistBones_RotationConstraint_AdvancedSettings;
	static ERigMetaDataNameSpace Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace = (ERigMetaDataNameSpace)0;
	static ERigSwitchParentMode ReparentControls_SwitchParent_1_Mode = (ERigSwitchParentMode)0;
	static bool AimAt_DebugLineItemSpace_bEnabled = true;
	static bool AimAt_GetTransform_bInitial = true;
	static EControlRigVectorKind IKTwoBone_TwoBoneIKSimplePerItem_PoleVectorKind = (EControlRigVectorKind)0;
	static bool Add_Jiggle_RigUnit_SetTransform_bInitial = true;
	static ERigUnitDebugTransformMode DrawItems_DebugTransformMutableItemSpace_Mode = (ERigUnitDebugTransformMode)0;
	static ERigVMTransformSpace AimAt_GetTransform_Space = (ERigVMTransformSpace)0;
	static ERigUnitDebugTransformMode DrawSlopeRectangle_DebugTransformMutableItemSpace_Mode = (ERigUnitDebugTransformMode)0;
	static ERigElementType Get_Controls_CollectionNameSearchArray_TypeToSearch = (ERigElementType)0;
	static bool DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial = true;
	static bool ColorizeControls_GetTransform_2_bInitial = true;
	static ERigMetaDataNameSpace Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace = (ERigMetaDataNameSpace)0;
	static ERigUnitDebugTransformMode Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Mode = (ERigUnitDebugTransformMode)0;
	static EEulerRotationOrder ComputePoleVector_MathQuaternionToEuler_RotationOrder = (EEulerRotationOrder)0;
	static ERigVMTransformSpace Control_Stack_at_Position_SpawnControl_OffsetSpace = (ERigVMTransformSpace)0;
	static ERigSwitchParentMode ReparentControls_SwitchParent_3_Mode = (ERigSwitchParentMode)0;
	static ERigElementType Get_BBox_of_Skeleton_CollectionNameSearchArray_1_TypeToSearch = (ERigElementType)0;
	static bool bLiteralsInitialized = false;
	void InitializeLiterals();
} // namespace Local_Chain_Dynamics_723c6daf_3d6484df_Literals

// Work memory for Local_Chain_Dynamics_723c6daf_3d6484df.
USTRUCT()
struct FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_Work : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_Work() = default;


	FTransform Local_Chain_Dynamics_Aim_Spring_Interpolate_1_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_AimBoneMath_2_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO = FTransform::Identity;
	FTransform Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO = FTransform::Identity;
	FTransform Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Value = FTransform::Identity;
	FTransform Local_Chain_Dynamics_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Value = FTransform::Identity;
	FTransform Local_Chain_Dynamics_GetTransform_6_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Global = FTransform::Identity;
	FTransform Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_Transform = FTransform::Identity;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_AimBoneMath_2_Primary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO;
	FQuat Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Rotation = FQuat::Identity;
	FQuat Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A = FQuat::Identity;
	FQuat Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_Rotate_Vector_Transform = FQuat::Identity;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Scale = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Translation = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_Rotate_Vector_1_2_1_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Rotate_Vector_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Velocity = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result = FVector::ZeroVector;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Set_Transform_2_CachedIndex;
	TArray<FCachedRigElement> Local_Chain_Dynamics_AimBoneMath_2_SecondaryCachedSpace;
	TArray<bool> Local_Chain_Dynamics_AimBoneMath_2_bIsInitialized;
	TArray<FCachedRigElement> Local_Chain_Dynamics_AimBoneMath_2_PrimaryCachedSpace;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Cache;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_CachedIndex;
	FRigElementKey Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element;
	FRigElementKey Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_CachedIndex;
	FRigElementKey Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element;
	FRigElementKey Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Cache;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Cache;
	FRigElementKey Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Cache;
	FRigElementKey Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_CachedIndex;
	TArray<FVector> Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SimulatedResult;
	TArray<FVectorSpringState> Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SpringState;
	TArray<FQuat> Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult;
	TArray<FQuaternionSpringState> Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Cache;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace;
	TArray<bool> Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_bIsInitialized;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Set_Transform_1_CachedIndex;
	TArray<FCachedRigElement> Local_Chain_Dynamics_GetTransform_6_CachedIndex;
	FName Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	double Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_Result = 0.0;
	double Local_Chain_Dynamics_Interpolate_2_Result = 0.0;
	double Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_B = 0.0;
	double Local_Chain_Dynamics_Interpolate_2_T = 0.0;
	float Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_T = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count = 0;
	int32 Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count = 0;
	float Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index = 0;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_Subtract_1_Result = 0;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_CriticalDamping = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count = 0;
	int32 Local_Chain_Dynamics_Get_Next_Global_Transform_Add_1_Result = 0;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index = 0;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	float Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio = 0.f;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result = 0;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping = 0.f;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_Add_Result = 0;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Strength = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Value = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index = 0;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Value = 0.f;
	int32 Local_Chain_Dynamics_Get_Next_Global_Transform_Subtract_1_1_Result = 0;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Success = true;
	bool Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Found = true;
	bool Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition = true;
	bool Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Success = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Found = true;
	bool Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Found = true;

	// Call frame for nativized execution; not a UPROPERTY.
	FRigVMExecuteCallFrame Frame;

	// Lazy init flag; not a UPROPERTY.
	bool bInitialized = false;

	// Initializes work memory defaults. Safe to call multiple times (lazy).
	UE_API void Initialize();

	UE_API virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

// Lazy properties for Local_Chain_Dynamics_723c6daf_3d6484df.
USTRUCT()
struct FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties
{
	GENERATED_BODY()

	FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_LazyProperties() = default;

	UPROPERTY()
	float True_257_1 = 0.f;
	UPROPERTY()
	float False_257_2 = 0.f;
	UPROPERTY()
	FRigElementKey True_569_1;
	UPROPERTY()
	FRigElementKey False_569_2;
	UPROPERTY()
	FTransform True_624_1 = FTransform::Identity;
	UPROPERTY()
	FTransform False_624_2 = FTransform::Identity;
	UPROPERTY()
	int32 True_669_1 = 0;
	UPROPERTY()
	int32 False_669_2 = 0;
	UPROPERTY()
	FName True_1021_1 = NAME_None;
	UPROPERTY()
	FName False_1021_2 = NAME_None;
	UPROPERTY()
	FRigElementKey True_1035_1;
	UPROPERTY()
	FRigElementKey False_1035_2;
	UPROPERTY()
	FTransform True_1225_1 = FTransform::Identity;
	UPROPERTY()
	FTransform False_1225_2 = FTransform::Identity;
	UPROPERTY()
	int32 True_1274_1 = 0;
	UPROPERTY()
	int32 False_1274_2 = 0;
	UPROPERTY()
	FName True_590_1 = NAME_None;
	UPROPERTY()
	FName False_590_2 = NAME_None;
	UPROPERTY()
	FTransform True_839_1 = FTransform::Identity;
	UPROPERTY()
	FTransform False_839_2 = FTransform::Identity;
	UPROPERTY()
	FLinearColor True_899_1 = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor False_899_2 = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor True_904_1 = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor False_904_2 = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor True_909_1 = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor False_909_2 = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FVector True_955_1 = FVector::ZeroVector;
	UPROPERTY()
	FVector True_1316_1 = FVector::ZeroVector;
	UPROPERTY()
	FVector False_1316_2 = FVector::ZeroVector;
};

// Dispatch properties for Local_Chain_Dynamics_723c6daf_3d6484df.
USTRUCT()
struct FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties
{
	GENERATED_BODY()

	FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_DispatchProperties() = default;

	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayIterator_000_Array;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayIterator_000_Element;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_000_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_000_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_000_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun = NAME_None;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index = 0;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayDifference_006_Array;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayDifference_006_Other;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayDifference_006_Result;
	UPROPERTY()
	float Invoke_RigVMDispatch_CoreEquals_007_A = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_CoreEquals_007_B = 0.f;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_007_Result = true;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_CoreEquals_008_A = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_CoreEquals_008_B = 0;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_008_Result = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_010_Condition = true;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_010_True = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_010_False = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_010_Result = 0.f;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayGetNum_018_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetNum_018_Num = 0;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayReset_019_Array;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayReset_020_Array;
	UPROPERTY()
	TArray<FQuat> Invoke_RigVMDispatch_ArrayReset_021_Array;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayAdd_024_Array;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_ArrayAdd_024_Element = FTransform::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_024_Index = 0;
	UPROPERTY()
	TArray<FQuat> Invoke_RigVMDispatch_ArrayAdd_025_Array;
	UPROPERTY()
	FQuat Invoke_RigVMDispatch_ArrayAdd_025_Element = FQuat::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_025_Index = 0;
	UPROPERTY()
	TArray<FVector> Invoke_RigVMDispatch_ArrayAdd_026_Array;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_ArrayAdd_026_Element = FVector::ZeroVector;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_026_Index = 0;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayIterator_001_Array;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_ArrayIterator_001_Element = FTransform::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_001_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_001_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_001_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_001_BlockToRun = NAME_None;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayAdd_027_Array;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayAdd_027_Element;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_027_Index = 0;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_029_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_029_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_029_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_029_Cache;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_029_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_029_Success = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_011_Condition = true;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_If_011_True;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_If_011_False;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_If_011_Result;
	UPROPERTY()
	FName Invoke_RigVMDispatch_CoreNotEquals_032_A = NAME_None;
	UPROPERTY()
	FName Invoke_RigVMDispatch_CoreNotEquals_032_B = NAME_None;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreNotEquals_032_Result = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_012_Condition = true;
	UPROPERTY()
	FName Invoke_RigVMDispatch_If_012_True = NAME_None;
	UPROPERTY()
	FName Invoke_RigVMDispatch_If_012_False = NAME_None;
	UPROPERTY()
	FName Invoke_RigVMDispatch_If_012_Result = NAME_None;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_013_Condition = true;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_If_013_True = FTransform::Identity;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_If_013_False = FTransform::Identity;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_If_013_Result = FTransform::Identity;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_030_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_030_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_030_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_030_Cache;
	UPROPERTY()
	FTransform Invoke_RigDispatch_SetMetadata_030_Value = FTransform::Identity;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_030_Success = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_033_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_GetMetadata_033_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetMetadata_033_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_GetMetadata_033_Cache;
	UPROPERTY()
	FTransform Invoke_RigDispatch_GetMetadata_033_Default = FTransform::Identity;
	UPROPERTY()
	FTransform Invoke_RigDispatch_GetMetadata_033_Value = FTransform::Identity;
	UPROPERTY()
	bool Invoke_RigDispatch_GetMetadata_033_Found = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_031_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_031_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_031_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_031_Cache;
	UPROPERTY()
	float Invoke_RigDispatch_SetMetadata_031_Value = 0.f;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_031_Success = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_014_Condition = true;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_If_014_True = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_If_014_False = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_If_014_Result = 0;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_034_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_GetMetadata_034_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetMetadata_034_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_GetMetadata_034_Cache;
	UPROPERTY()
	float Invoke_RigDispatch_GetMetadata_034_Default = 0.f;
	UPROPERTY()
	float Invoke_RigDispatch_GetMetadata_034_Value = 0.f;
	UPROPERTY()
	bool Invoke_RigDispatch_GetMetadata_034_Found = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_035_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_GetMetadata_035_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetMetadata_035_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_GetMetadata_035_Cache;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_035_Default;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_035_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_GetMetadata_035_Found = true;
	UPROPERTY()
	TArray<FName> Invoke_RigVMDispatch_ArrayIterator_002_Array;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_002_Element = NAME_None;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_002_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_002_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_002_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun = NAME_None;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_CoreEquals_009_A;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_CoreEquals_009_B;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_009_Result = true;
	UPROPERTY()
	FName Invoke_RigDispatch_GetModuleMetadata_036_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetModuleMetadata_036_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetModuleMetadata_036_Default;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetModuleMetadata_036_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_GetModuleMetadata_036_Found = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_015_Condition = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_015_True = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_015_False = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_015_Result = true;
	UPROPERTY()
	FName Invoke_RigDispatch_GetModuleMetadata_037_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetModuleMetadata_037_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FLinearColor Invoke_RigDispatch_GetModuleMetadata_037_Default = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor Invoke_RigDispatch_GetModuleMetadata_037_Value = FLinearColor(ForceInitToZero);
	UPROPERTY()
	bool Invoke_RigDispatch_GetModuleMetadata_037_Found = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_016_Condition = true;
	UPROPERTY()
	FLinearColor Invoke_RigVMDispatch_If_016_True = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor Invoke_RigVMDispatch_If_016_False = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FLinearColor Invoke_RigVMDispatch_If_016_Result = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FName Invoke_RigDispatch_GetModuleMetadata_038_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetModuleMetadata_038_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FVector Invoke_RigDispatch_GetModuleMetadata_038_Default = FVector::ZeroVector;
	UPROPERTY()
	FVector Invoke_RigDispatch_GetModuleMetadata_038_Value = FVector::ZeroVector;
	UPROPERTY()
	bool Invoke_RigDispatch_GetModuleMetadata_038_Found = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_017_Condition = true;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_If_017_True = FVector::ZeroVector;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_If_017_False = FVector::ZeroVector;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_If_017_Result = FVector::ZeroVector;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayReset_022_Array;
	UPROPERTY()
	FString Invoke_RigDispatch_FromString_039_String;
	UPROPERTY()
	FName Invoke_RigDispatch_FromString_039_Result = NAME_None;
	UPROPERTY()
	TArray<double> Invoke_RigVMDispatch_ArrayReset_023_Array;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index = 0;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element = FTransform::Identity;
	UPROPERTY()
	TArray<double> Invoke_RigVMDispatch_ArrayAdd_028_Array;
	UPROPERTY()
	double Invoke_RigVMDispatch_ArrayAdd_028_Element = 0.0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_028_Index = 0;
	UPROPERTY()
	TArray<double> Invoke_RigVMDispatch_ArrayGetAtIndex_005_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_005_Index = 0;
	UPROPERTY()
	double Invoke_RigVMDispatch_ArrayGetAtIndex_005_Element = 0.0;
};

// Nativized callable: /ControlRig/StandardFunctionLibrary/StandardFunctionLibrary.StandardFunctionLibrary_C:Local Chain Dynamics
USTRUCT(meta=(NativizedCallableHash="3203300733", DisplayName="Local_Chain_Dynamics (Nativized)"))
struct FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df : public FRigUnitMutable
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	UPROPERTY(meta=(Input))
	TArray<FRigElementKey> Bones;
	UPROPERTY(meta=(Input))
	double Strength = 0.0;
	UPROPERTY(meta=(Input))
	double Damping = 0.0;
	UPROPERTY(meta=(Input))
	double Blend_Start = 0.0;
	UPROPERTY(meta=(Input))
	double Blend_End = 0.0;
	UPROPERTY(meta=(Input))
	double Blend_Twist = 0.0;
	UPROPERTY(meta=(Input))
	bool Draw_Debug = true;

	UPROPERTY(meta=(Hidden))
	FRigUnit_Local_Chain_Dynamics_723c6daf_3d6484df_Work Work;

	UE_API static const FVector& Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(const FRigUnit_AimItem_Target& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis(FRigUnit_AimItem_Target& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(const FRigUnit_AimItem_Target& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target(FRigUnit_AimItem_Target& Value_0);
	UE_API static const FRigElementKey& Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(const FRigUnit_AimConstraint_WorldUp& Value_0);
	UE_API static FRigElementKey& Resolve_PropertyPath_FRigUnit_AimConstraint_WorldUp_Space(FRigUnit_AimConstraint_WorldUp& Value_0);
	UE_API static const FRigElementKey& Resolve_PropertyPath_TArray_FConstraintParent__0_Item(const TArray<FConstraintParent>& Value_0);
	UE_API static FRigElementKey& Resolve_PropertyPath_TArray_FConstraintParent__0_Item(TArray<FConstraintParent>& Value_0);
	UE_API static const FFilterOptionPerAxis& Resolve_PropertyPath_FTransformFilter_TranslationFilter(const FTransformFilter& Value_0);
	UE_API static FFilterOptionPerAxis& Resolve_PropertyPath_FTransformFilter_TranslationFilter(FTransformFilter& Value_0);
	UE_API static const FFilterOptionPerAxis& Resolve_PropertyPath_FTransformFilter_RotationFilter(const FTransformFilter& Value_0);
	UE_API static FFilterOptionPerAxis& Resolve_PropertyPath_FTransformFilter_RotationFilter(FTransformFilter& Value_0);
	UE_API static const FQuat& Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0);
	UE_API static FQuat& Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0);
	UE_API static const FName& Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0);
	UE_API static FName& Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0);
	UE_API static const float& Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(const TArray<FConstraintParent>& Value_0);
	UE_API static float& Resolve_PropertyPath_TArray_FConstraintParent__0_Weight(TArray<FConstraintParent>& Value_0);
	UE_API static const FRigElementKey& Resolve_PropertyPath_TArray_FConstraintParent__1_Item(const TArray<FConstraintParent>& Value_0);
	UE_API static FRigElementKey& Resolve_PropertyPath_TArray_FConstraintParent__1_Item(TArray<FConstraintParent>& Value_0);
	UE_API static const float& Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(const TArray<FConstraintParent>& Value_0);
	UE_API static float& Resolve_PropertyPath_TArray_FConstraintParent__1_Weight(TArray<FConstraintParent>& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_X(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_X(FVector& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(const FRigUnit_AimItem_Target& Value_0);
	UE_API static double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_X(FRigUnit_AimItem_Target& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(const FRigUnit_AimItem_Target& Value_0);
	UE_API static double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Y(FRigUnit_AimItem_Target& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(const FRigUnit_AimItem_Target& Value_0);
	UE_API static double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Target_Z(FRigUnit_AimItem_Target& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_Y(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_Y(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_Z(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_Z(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0);
	UE_API static const EControlRigVectorKind& Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(const FRigUnit_AimItem_Target& Value_0);
	UE_API static EControlRigVectorKind& Resolve_PropertyPath_FRigUnit_AimItem_Target_Kind(FRigUnit_AimItem_Target& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(const FRigUnit_AimItem_Target& Value_0);
	UE_API static double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_X(FRigUnit_AimItem_Target& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(const FRigUnit_AimItem_Target& Value_0);
	UE_API static double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Y(FRigUnit_AimItem_Target& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(const FRigUnit_AimItem_Target& Value_0);
	UE_API static double& Resolve_PropertyPath_FRigUnit_AimItem_Target_Axis_Z(FRigUnit_AimItem_Target& Value_0);

	// Validity key: regenerate when any of these change.
	static constexpr uint32 FunctionHash = 1029997791u;
	static constexpr uint16 CodeGenVersion = 1;
	static constexpr int32 RigVMObjectVersion = 27;
};

#undef UE_API
