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
#include "SnapTransform_86a59726_69eeea93_NativizedFn.h"
#include "AimAt_d92e52ee_e8d40978_NativizedFn.h"
#include "DrawItems_7d9fd65b_6ae0724a_NativizedFn.h"
#include "DrawAxis_416c6745_8e49e802_NativizedFn.h"
#include "Piston_ed2439a5_1c044224_NativizedFn.h"
#include "FKChain_de1fc038_1cf1063a_NativizedFn.h"
#include "ComputePoleVector_49e17481_9c615a06_NativizedFn.h"
#include "ChainDynamics_b1e9e696_54e9a4e9_NativizedFn.h"
#include "ColorizeControls_72aa1e0e_9479917d_NativizedFn.h"
#include "HideControls_14bb585e_b1f73dd6_NativizedFn.h"
#include "TwistBones_d8994e9b_8572b827_NativizedFn.h"
#include "DrawSlopeRectangle_99830492_03f1c2fe_NativizedFn.h"
#include "FindClosestBone_80a83017_86dab4e6_NativizedFn.h"
#include "GetLengthOfChain_57_acd386a1_cfd94b27_NativizedFn.h"
#include "IKTwoBone_614de3b2_04c66c22_NativizedFn.h"
#include "IKThreeBone_067e3688_23b79fbb_NativizedFn.h"
#include "GetTransforms_c7ce343c_1dab0d31_NativizedFn.h"
#include "DrawTransforms_742024cc_6dfade55_NativizedFn.h"
#include "MirrorControl_fc555112_ecf71aac_NativizedFn.h"
#include "ReparentControls_222cd0db_a31fcba3_NativizedFn.h"
#include "Add_Null_Above_04af4da2_bbcd5bb5_NativizedFn.h"
#include "Clamp_Array_eeb8697d_27991089_NativizedFn.h"
#include "Control_Stack_at_Position_c073e5b5_d7bcefe2_NativizedFn.h"
#include "Control_Stack_at_Item_9ba18fc2_dee584a8_NativizedFn.h"
#include "Get_Controls_553dabcc_bcefda84_NativizedFn.h"
#include "Add_Jiggle_1666fee9_cfe5ca6d_NativizedFn.h"
#include "Local_Chain_Dynamics_723c6daf_3d6484df_NativizedFn.h"
#include "Project_Controls_to_New_Parent_4d65aef3_41c9603a_NativizedFn.h"
#include "Parent_ab59ad2c_487d523a_NativizedFn.h"
#include "Find_first_in_Hierarchy_4591d800_441c2cab_NativizedFn.h"
#include "Scale_Module_Controls_08834c22_8d4cb142_NativizedFn.h"
#include "Set_Offset_Transform_from_Current_14cb2555_98b66504_NativizedFn.h"
#include "Add_Null_Below_e1ea8967_1ad505cf_NativizedFn.h"
#include "Connect_to_Module_Metadata_a86fa811_7638493a_NativizedFn.h"
#include "Axis_to_Bool_8e74e3c4_dc51d1aa_NativizedFn.h"
#include "Color_Module_Controls_d3c16e96_6ff05409_NativizedFn.h"
#include "Orient_Bones_38a0dbcb_d70e04fd_NativizedFn.h"
#include "Create_Bone_Chain_f5195166_52799948_NativizedFn.h"
#include "Create_Socket_at_Metadata_4a26867b_b3ac7d4d_NativizedFn.h"
#include "Debug_Items_b405d2a3_dc7b22ce_NativizedFn.h"
#include "Debug_Item_9b237be2_8b4c28f1_NativizedFn.h"
#include "Debug_Transforms_bc782f36_67b673e8_NativizedFn.h"
#include "Create_Slope_Rectangle_f8962444_54c16d56_NativizedFn.h"
#include "IKThreeBone_v2_93723fcc_f0aec607_NativizedFn.h"
#include "GetLengthOfChain_d633747c_ca203f84_NativizedFn.h"
#include "Local_Chain_Dynamics_v02_e26d4607_675f1a82_NativizedFn.h"
#include "Get_BBox_of_Skeleton_eb935d50_eec544b7_NativizedFn.h"

#include "StandardFunctionLibraryVM.generated.h"
 
#define UE_API CONTROLRIG_API

USTRUCT()
struct FStandardFunctionLibrary_FCachedRigElement_Array
{
	GENERATED_BODY()
	RIGVMNATIVIZED_ARRAYTYPE_BODY(FCachedRigElement)

	UPROPERTY()
	TArray<FCachedRigElement> Array;
};

USTRUCT()
struct FStandardFunctionLibraryVM_LiteralMemory : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FStandardFunctionLibraryVM_LiteralMemory() = default;

	FRigUnit_AimConstraint_AdvancedSettings Piston_AimConstraintLocalSpaceOffset_AdvancedSettings;
	FRigUnit_AimBone_DebugSettings Local_Chain_Dynamics_AimBoneMath_2_DebugSettings;
	FRigUnit_AimBone_DebugSettings IKThreeBone_v2_AimItem_1_1_1_1_DebugSettings;
	FRigUnit_TwoBoneIKSimple_DebugSettings IKTwoBone_TwoBoneIKSimplePerItem_DebugSettings;
	FRigUnit_AimBone_DebugSettings AimAt_AimBoneMath_DebugSettings;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Local = FTransform::Identity;
	FTransform AimAt_DebugLineItemSpace_WorldOffset = FTransform::Identity;
	FRigPose IKThreeBone_Return_Pose;
	FRigUnit_AimConstraint_WorldUp Piston_AimConstraintLocalSpaceOffset_1_WorldUp;
	FQuat Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Current = FQuat::Identity;
	FVector Color_Module_Controls_Get_Module_Metadata_4_1_Default = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Rotate_Vector_Vector = FVector::ZeroVector;
	FVector ChainDynamics_SpringInterpVectorV2_Force = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorAdd_1_1_B = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorAdd_2_B = FVector::ZeroVector;
	FRigElementKey Piston_GetTransform_2_Item;
	FLinearColor DrawItems_DebugTransformMutableItemSpace_Color = FLinearColor(ForceInitToZero);
	FLinearColor AimAt_DebugLineItemSpace_1_Color = FLinearColor(ForceInitToZero);
	TArray<FConstraintParent> Piston_AimConstraintLocalSpaceOffset_Parents;
	TArray<FQuat> LocalVariableDefault__GetTransforms_rotArray;
	FRigElementKey LocalVariableDefault__Control_Stack_at_Position_the_null;
	FRigElementKey LocalVariableDefault__GetLengthOfChain_currentElement;
	FLinearColor AimAt_DebugLineItemSpace_Color = FLinearColor(ForceInitToZero);
	FRigElementKey Control_Stack_at_Position_SpawnControl_Parent;
	TArray<FTransform> LocalVariableDefault__GetTransforms_transformArray;
	FRigElementKey LocalVariableDefault__Find_first_in_Hierarchy_found_item;
	FLinearColor Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Default = FLinearColor(ForceInitToZero);
	TArray<FVector> LocalVariableDefault__GetTransforms_posArray;
	FRigElementKey ReparentControls_SwitchParent_1_Parent;
	FLinearColor IKTwoBone_DebugLineItemSpace_Color = FLinearColor(ForceInitToZero);
	FRigElementKey LocalVariableDefault__FindClosestBone_closestBone;
	FLinearColor Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Color = FLinearColor(ForceInitToZero);
	FLinearColor DrawSlopeRectangle_DebugLineItemSpace_Color = FLinearColor(ForceInitToZero);
	TArray<double> LocalVariableDefault__Local_Chain_Dynamics_v02_Blend_Values;
	TArray<FRigElementKey> LocalVariableDefault__Clamp_Array_final_array;
	TArray<TEnumAsByte<EObjectTypeQuery>> DrawSlopeRectangle_SphereTraceByObjectTypes_ObjectTypes;
	TArray<FRigUnit_CCDIK_RotationLimitPerItem> ChainDynamics_CCDIKItemArray_RotationLimits;
	TArray<FConstraintParent> TwistBones_RotationConstraint_Parents;
	FString HideControls_SetControlVisibility_Pattern;
	TArray<int32> Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_ParentIndices;
	FName Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Name = NAME_None;
	FName Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	FName Add_Null_Above_Replace_New = NAME_None;
	FName Color_Module_Controls_Get_Module_Metadata_4_1_Name = NAME_None;
	FName Control_Stack_at_Position_Concat_2_B = NAME_None;
	FName Control_Stack_at_Position_Concat_1_1_B = NAME_None;
	FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	FName Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Name = NAME_None;
	FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Name = NAME_None;
	FName Create_Bone_Chain_Concat_Concat_B = NAME_None;
	FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Name = NAME_None;
	FName Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Name = NAME_None;
	FName Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Name = NAME_None;
	FName Control_Stack_at_Position_SetMetadataTag_Tag = NAME_None;
	FName Create_Bone_Chain_Concat_1_Concat_3_B = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Name = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	double Axis_to_Bool_Greater_B = 0.0;
	FRigVMDebugDrawSettings AimAt_DebugLineItemSpace_DebugDrawSettings;
	float ChainDynamics_SpringInterpVectorV2_TargetVelocityAmount = 0.f;
	int32 ChainDynamics_CCDIKItemArray_MaxIterations = 0;
	float LocalVariableDefault__ColorizeControls_position = 0.f;
	float Piston_DebugTransformMutableItemSpace_1_Scale = 0.f;
	int32 TwistBones_MathIntSub_B = 0;
	float LocalVariable__FunctionLibrary___FindClosestBone_VariableNode_1_Value = 0.f;
	int32 LocalVariableDefault__GetLengthOfChain_57_numBones = 0;
	float LocalVariable__FunctionLibrary___ColorizeControls_VariableNode_1_Value = 0.f;
	float ChainDynamics_CCDIKItemArray_BaseRotationLimit = 0.f;
	float TwistBones_DebugTransformMutableItemSpace_Scale = 0.f;
	float AimAt_DebugLineItemSpace_Thickness = 0.f;
	float IKThreeBone_IKTwoBone_1_Stretch_Start_Ratio = 0.f;
	float TwistBones_MathFloatAdd_B = 0.f;
	float IKThreeBone_IKTwoBone_1_Line_Thickness = 0.f;
	float SnapTransform_SetTransform_Weight = 0.f;
	float DrawSlopeRectangle_DebugLineItemSpace_Thickness = 0.f;
	float ColorizeControls_MathFloatIsNearlyZero_Tolerance = 0.f;
	float ComputePoleVector_DebugTransformMutableItemSpace_Scale = 0.f;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Index = 0;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Index = 0;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_B = 0;
	int32 Create_Bone_Chain_RigVMFunction_StringPadInteger_Digits = 0;
	float Orient_Bones_RigVMFunction_DebugTransformArrayMutableNoSpace_Scale = 0.f;
	FFilterOptionPerAxis Piston_AimConstraintLocalSpaceOffset_Filter;
	FRigUnit_ParentConstraint_AdvancedSettings FKChain_ParentConstraint_AdvancedSettings;
	FRigUnit_RotationConstraint_AdvancedSettings TwistBones_RotationConstraint_AdvancedSettings;
	ERigMetaDataNameSpace Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_NameSpace = (ERigMetaDataNameSpace)0;
	ERigSwitchParentMode ReparentControls_SwitchParent_1_Mode = (ERigSwitchParentMode)0;
	bool AimAt_DebugLineItemSpace_bEnabled = true;
	bool AimAt_GetTransform_bInitial = true;
	EControlRigVectorKind IKTwoBone_TwoBoneIKSimplePerItem_PoleVectorKind = (EControlRigVectorKind)0;
	bool Add_Jiggle_RigUnit_SetTransform_bInitial = true;
	ERigUnitDebugTransformMode DrawItems_DebugTransformMutableItemSpace_Mode = (ERigUnitDebugTransformMode)0;
	ERigVMTransformSpace AimAt_GetTransform_Space = (ERigVMTransformSpace)0;
	ERigUnitDebugTransformMode DrawSlopeRectangle_DebugTransformMutableItemSpace_Mode = (ERigUnitDebugTransformMode)0;
	ERigElementType Get_Controls_CollectionNameSearchArray_TypeToSearch = (ERigElementType)0;
	bool DrawSlopeRectangle_RigUnit_GetTransform_5_bInitial = true;
	bool ColorizeControls_GetTransform_2_bInitial = true;
	ERigMetaDataNameSpace Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_NameSpace = (ERigMetaDataNameSpace)0;
	ERigUnitDebugTransformMode Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Mode = (ERigUnitDebugTransformMode)0;
	EEulerRotationOrder ComputePoleVector_MathQuaternionToEuler_RotationOrder = (EEulerRotationOrder)0;
	ERigVMTransformSpace Control_Stack_at_Position_SpawnControl_OffsetSpace = (ERigVMTransformSpace)0;
	ERigSwitchParentMode ReparentControls_SwitchParent_3_Mode = (ERigSwitchParentMode)0;
	ERigElementType Get_BBox_of_Skeleton_CollectionNameSearchArray_1_TypeToSearch = (ERigElementType)0;

	virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

USTRUCT()
struct FStandardFunctionLibraryVM_WorkMemory : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FStandardFunctionLibraryVM_WorkMemory() = default;

	FRigUnit_HierarchyAddControlTransform_Settings Control_Stack_at_Position_Entry_Settings;
	FRigUnit_HierarchyAddControlTransform_Settings Control_Stack_at_Position_Entry_Secondary_Settings;
	FRigUnit_HierarchyAddControlTransform_Settings Control_Stack_at_Item_Entry_Settings;
	FRigUnit_HierarchyAddControlTransform_Settings Control_Stack_at_Item_Entry_Secondary_Settings;
	FMatrix ComputePoleVector_MathMatrixFromVectors_Result = FMatrix::Identity;
	FTransform SnapTransform_Return_Transform = FTransform::Identity;
	FTransform Orient_Bones_AimBoneMath_Result = FTransform::Identity;
	FTransform TwistBones_GetTransform_Transform = FTransform::Identity;
	FTransform ComputePoleVector_GetTransform_1_1_Transform = FTransform::Identity;
	FTransform Control_Stack_at_Position_Make_Relative_Local = FTransform::Identity;
	FTransform Control_Stack_at_Position_GetTransform_1_Transform = FTransform::Identity;
	FTransform Control_Stack_at_Position_GetTransform_2_Transform = FTransform::Identity;
	FTransform Control_Stack_at_Position_Set_Transform_1_1_Value__IO = FTransform::Identity;
	FTransform GetLengthOfChain_57_GetTransform_Transform = FTransform::Identity;
	FTransform Control_Stack_at_Position_Entry_Global_Position = FTransform::Identity;
	FTransform AimAt_Return_Result = FTransform::Identity;
	FTransform Orient_Bones_GetTransform_Transform = FTransform::Identity;
	FTransform Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Element = FTransform::Identity;
	FTransform IKThreeBone_ProjectTransformToNewParent_1_Transform = FTransform::Identity;
	FTransform DrawTransforms_ArrayIterator_1_Element = FTransform::Identity;
	FTransform DrawItems_GetTransform_Transform = FTransform::Identity;
	FTransform Orient_Bones_GetTransform_4_1_1_1_Transform = FTransform::Identity;
	FTransform ComputePoleVector_GetTransform_Transform = FTransform::Identity;
	FTransform Piston_GetTransform_2_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Local__IO = FTransform::Identity;
	FTransform IKThreeBone_GetTransform_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_At_Element = FTransform::Identity;
	FTransform MirrorControl_MathTransformMul_A__IO = FTransform::Identity;
	FTransform IKTwoBone_GetTransform_4_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_GetTransform_6_Transform = FTransform::Identity;
	FTransform Orient_Bones_GetTransform_4_1_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Aim_Spring_Interpolate_1_1_Result = FTransform::Identity;
	FTransform GetLengthOfChain_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_AimBoneMath_2_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Result = FTransform::Identity;
	FTransform IKTwoBone_ProjectTransformToNewParent_Transform = FTransform::Identity;
	FTransform Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_InputTransform__IO = FTransform::Identity;
	FTransform Local_Chain_Dynamics_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO = FTransform::Identity;
	FTransform Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Value = FTransform::Identity;
	FTransform Local_Chain_Dynamics_GetTransform_1_Transform = FTransform::Identity;
	FTransform MirrorControl_RigUnit_GetTransform_Transform = FTransform::Identity;
	FTransform GetLengthOfChain_57_GetTransform_1_Transform = FTransform::Identity;
	FTransform IKTwoBone_RigUnit_GetTransform_14_1_Transform = FTransform::Identity;
	FTransform Scale_Module_Controls_GetShapeTransform_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result = FTransform::Identity;
	FTransform Add_Jiggle_Return_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_InputTransform__IO = FTransform::Identity;
	FTransform ChainDynamics_CCDIKItemArray_EffectorTransform__IO = FTransform::Identity;
	FTransform MirrorControl_Return_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_RigVMFunction_DebugTransformMutableNoSpace_1_1_Transform__IO = FTransform::Identity;
	FTransform IKTwoBone_GetTransform_1_Transform = FTransform::Identity;
	FTransform Piston_GetTransform_2_1_1_Transform = FTransform::Identity;
	FTransform Add_Jiggle_RigUnit_GetTransform_1_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_Result = FTransform::Identity;
	FTransform ColorizeControls_GetTransform_2_1_Transform = FTransform::Identity;
	FTransform Add_Null_Below_GetTransform_1_Transform = FTransform::Identity;
	FTransform Add_Null_Below_DISPATCH_RigVMDispatch_If_Result = FTransform::Identity;
	FTransform ColorizeControls_GetTransform_2_1_1_Transform = FTransform::Identity;
	FTransform ComputePoleVector_Return_Transform = FTransform::Identity;
	FTransform Parent_ProjectTransformToNewParent_Transform = FTransform::Identity;
	FTransform Add_Null_Below_Entry_Transform = FTransform::Identity;
	FTransform Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_Transform = FTransform::Identity;
	FTransform Add_Jiggle_GetTransform_Transform = FTransform::Identity;
	FTransform Add_Jiggle_RigUnit_SetTransform_Value__IO = FTransform::Identity;
	FTransform ComputePoleVector_MathMatrixToTransform_Result = FTransform::Identity;
	FTransform GetLengthOfChain_GetTransform_Transform = FTransform::Identity;
	FTransform Create_Slope_Rectangle_RigUnit_GetTransform_5_Transform = FTransform::Identity;
	FTransform IKThreeBone_ProjectTransformToNewParent_Transform = FTransform::Identity;
	FTransform Control_Stack_at_Position_GetTransform_Transform = FTransform::Identity;
	FTransform AimAt_GetTransform_1_Transform = FTransform::Identity;
	FTransform ChainDynamics_RigUnit_GetTransform_4_Transform = FTransform::Identity;
	FTransform GetTransforms_GetTransform_Transform = FTransform::Identity;
	FTransform Create_Slope_Rectangle_AimBoneMath_2_InputTransform__IO = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Result = FTransform::Identity;
	FTransform Debug_Transforms_ArrayIterator_1_Element = FTransform::Identity;
	FTransform Debug_Item_GetTransform_Transform = FTransform::Identity;
	FTransform Debug_Items_GetTransform_Transform = FTransform::Identity;
	FTransform Create_Socket_at_Metadata_Entry_Extra_Transform = FTransform::Identity;
	FTransform FindClosestBone_GetTransform_1_Transform = FTransform::Identity;
	FTransform IKThreeBone_v2_ProjectTransformToNewParent_Transform = FTransform::Identity;
	FTransform FindClosestBone_GetTransform_Transform = FTransform::Identity;
	FTransform IKThreeBone_v2_ProjectTransformToNewParent_1_Transform = FTransform::Identity;
	FTransform IKTwoBone_GetTransform_3_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Value = FTransform::Identity;
	FTransform DrawAxis_GetTransform_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_At_1_Element = FTransform::Identity;
	FTransform ColorizeControls_GetTransform_2_Transform = FTransform::Identity;
	FTransform Set_Offset_Transform_from_Current_GetTransform_8_Transform = FTransform::Identity;
	FTransform IKThreeBone_v2_GetTransform_Transform = FTransform::Identity;
	FTransform Control_Stack_at_Item_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_GetTransform_6_Transform = FTransform::Identity;
	FTransform IKTwoBone_GetTransform_2_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_Transform = FTransform::Identity;
	FTransform IKTwoBone_RigUnit_GetTransform_14_1_1_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_Make_Absolute_3_Global = FTransform::Identity;
	FTransform Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_Transform = FTransform::Identity;
	FTransform DrawSlopeRectangle_RigUnit_GetTransform_5_Transform = FTransform::Identity;
	FTransform DrawSlopeRectangle_DebugTransformMutableItemSpace_1_Transform__IO = FTransform::Identity;
	FTransform MirrorControl_MathTransformMul_Result = FTransform::Identity;
	FTransform DrawSlopeRectangle_AimBoneMath_2_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_Transform = FTransform::Identity;
	FTransform Scale_Module_Controls_SetShapeTransform_Transform__IO = FTransform::Identity;
	FTransform DrawSlopeRectangle_DebugTransformMutableItemSpace_Transform__IO = FTransform::Identity;
	FTransform ComputePoleVector_DebugTransformMutableItemSpace_Transform__IO = FTransform::Identity;
	FTransform AimAt_GetTransform_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_AimBoneMath_2_Result = FTransform::Identity;
	FTransform MirrorControl_MathTransformMul_B__IO = FTransform::Identity;
	FTransform Create_Slope_Rectangle_DebugTransformMutableItemSpace_Transform__IO = FTransform::Identity;
	FTransform Create_Slope_Rectangle_DebugTransformMutableItemSpace_1_Transform__IO = FTransform::Identity;
	FTransform DrawSlopeRectangle_AimBoneMath_2_InputTransform__IO = FTransform::Identity;
	FTransform Create_Slope_Rectangle_AimBoneMath_2_Result = FTransform::Identity;
	FTransform MirrorControl_SetTransform_Value__IO = FTransform::Identity;
	FTransform Add_Null_Above_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_Transform = FTransform::Identity;
	FTransform Orient_Bones_GetTransform_1_Transform = FTransform::Identity;
	FTransform Orient_Bones_Interpolate_Result = FTransform::Identity;
	FTransform ComputePoleVector_GetTransform_1_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Result = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_Transform = FTransform::Identity;
	FTransform Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Make_Absolute_3_Global = FTransform::Identity;
	FTransform AimAt_GetTransform_2_Transform = FTransform::Identity;
	FTransform Orient_Bones_RigVMFunction_DebugTransformMutableNoSpace_Transform__IO = FTransform::Identity;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Secondary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Primary__IO;
	FRigUnit_AimItem_Target IKThreeBone_v2_AimItem_1_1_1_1_Secondary__IO;
	FRigUnit_AimItem_Target IKThreeBone_v2_AimItem_1_1_1_1_Primary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_Primary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_v02_AimBoneMath_2_Secondary__IO;
	FRigUnit_AimItem_Target Create_Slope_Rectangle_AimBoneMath_2_Secondary__IO;
	FRigUnit_AimItem_Target Create_Slope_Rectangle_AimBoneMath_2_Primary__IO;
	FRigUnit_AimItem_Target DrawSlopeRectangle_AimBoneMath_2_Primary__IO;
	FRigUnit_AimItem_Target Orient_Bones_AimBoneMath_Secondary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_AimBoneMath_2_Primary__IO;
	FRigUnit_AimItem_Target DrawSlopeRectangle_AimBoneMath_2_Secondary__IO;
	FRigUnit_AimItem_Target IKThreeBone_AimItem_1_1_1_1_Secondary__IO;
	FRigUnit_AimItem_Target IKThreeBone_AimItem_1_1_1_1_Primary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_Secondary__IO;
	FRigUnit_AimItem_Target AimAt_AimBoneMath_Primary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_AimBoneMath_2_Secondary__IO;
	FRigUnit_AimItem_Target Local_Chain_Dynamics_v02_AimBoneMath_2_Primary__IO;
	FRigUnit_AimItem_Target AimAt_AimBoneMath_Secondary__IO;
	FRigUnit_AimItem_Target Orient_Bones_AimBoneMath_Primary__IO;
	FBox Get_BBox_of_Skeleton_Return_Box;
	FRigPose IKThreeBone_v2_Return_Pose;
	FRigUnit_AimConstraint_WorldUp Piston_AimConstraintLocalSpaceOffset_WorldUp__IO;
	FRigPose IKThreeBone_Return_Pose;
	FQuat Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Rotation = FQuat::Identity;
	FQuat Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Rotation = FQuat::Identity;
	FQuat GetTransforms_ArrayAdd_1_Element = FQuat::Identity;
	FQuat ComputePoleVector_MathQuaternionFromEuler_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_A = FQuat::Identity;
	FQuat Local_Chain_Dynamics_v02_Rotate_Vector_Transform = FQuat::Identity;
	FQuat Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_Rotate_Vector_Transform = FQuat::Identity;
	FQuat Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Result = FQuat::Identity;
	FQuat Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_A = FQuat::Identity;
	FQuat ComputePoleVector_MathQuaternionToEuler_Value = FQuat::Identity;
	FVector Local_Chain_Dynamics_v02_Entry_Force = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Result = FVector::ZeroVector;
	FVector ChainDynamics_SpringInterpVectorV2_Target = FVector::ZeroVector;
	FVector ChainDynamics_SpringInterpVectorV2_Result = FVector::ZeroVector;
	FVector ChainDynamics_SpringInterpVectorV2_Velocity = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_RigVMFunction_MathTransformTransformVector_1_1_Location = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Entry_Primary_Axis = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Translation = FVector::ZeroVector;
	FVector GetLengthOfChain_MathVectorDistance_B = FVector::ZeroVector;
	FVector GetLengthOfChain_MathVectorDistance_A = FVector::ZeroVector;
	FVector IKThreeBone_v2_Entry_scale = FVector::ZeroVector;
	FVector IKThreeBone_v2_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_SphereTraceByObjectTypes_1_HitNormal = FVector::ZeroVector;
	FVector Piston_Entry_Axis = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Rotate_Vector_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorAdd_1_Result = FVector::ZeroVector;
	FVector Piston_Entry_Up_Vector_Axis = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Aim_Spring_Rotate_Vector_1_2_1_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorScale_Result = FVector::ZeroVector;
	FVector ComputePoleVector_Entry_Origin_Scale = FVector::ZeroVector;
	FVector IKThreeBone_v2_Entry_Primary_Axis = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorAdd_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorAdd_1_1_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorAdd_2_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_MathVectorAdd_A = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorAdd_Result = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_SphereTraceByObjectTypes_HitNormal = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity = FVector::ZeroVector;
	FVector AimAt_DebugLineItemSpace_B = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_1_A = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_SphereTraceByObjectTypes_1_HitLocation = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_SphereTraceByObjectTypes_HitLocation = FVector::ZeroVector;
	FVector Create_Slope_Rectangle_Entry_Axis = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_1_B = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_1_Result = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_Return_Final_Position = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorUnit_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorScale_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_2_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorUnit_2_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorScale_2_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_3_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorScale_3_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorCross_1_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorUnit_1_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorCross_1_1_Result = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorUnit_3_Result = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Minimum = FVector::ZeroVector;
	FVector ComputePoleVector_MathQuaternionToEuler_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_RigVMFunction_MathTransformMake_1_Scale = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Velocity = FVector::ZeroVector;
	FVector AimAt_DebugLineItemSpace_1_B = FVector::ZeroVector;
	FVector AimAt_DebugLineItemSpace_A = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_Entry_Offset = FVector::ZeroVector;
	FVector AimAt_Entry_Up_Vector_Axis = FVector::ZeroVector;
	FVector Create_Bone_Chain_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector Create_Bone_Chain_Entry_Primary_Axis = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_Result = FVector::ZeroVector;
	FVector AimAt_Entry_Axis = FVector::ZeroVector;
	FVector ComputePoleVector_MathVectorSub_A = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Maximum = FVector::ZeroVector;
	FVector IKTwoBone_MathVectorDistance_A = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Size = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Scale = FVector::ZeroVector;
	FVector GetTransforms_ArrayAdd_3_Element = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorAdd_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Result = FVector::ZeroVector;
	FVector FindClosestBone_MathVectorDistance_B = FVector::ZeroVector;
	FVector Scale_Module_Controls_Multiply_1_Multiply_1_A = FVector::ZeroVector;
	FVector GetLengthOfChain_57_MathVectorDistance_A = FVector::ZeroVector;
	FVector Add_Jiggle_SpringInterp_Result = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorAdd_A = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector IKTwoBone_TwoBoneIKSimplePerItem_PoleVector = FVector::ZeroVector;
	FVector Add_Jiggle_SpringInterp_Velocity = FVector::ZeroVector;
	FVector IKTwoBone_DebugLineItemSpace_B = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_AngularVelocity = FVector::ZeroVector;
	FVector IKTwoBone_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector Add_Jiggle_SpringInterp_Target = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Center = FVector::ZeroVector;
	FVector IKTwoBone_MathVectorDistance_B = FVector::ZeroVector;
	FVector Orient_Bones_Entry_Primary_Axis = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformMake_1_Translation = FVector::ZeroVector;
	FVector Scale_Module_Controls_Multiply_1_Multiply_1_1_Result = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_Rotate_Vector_1_2_1_Result = FVector::ZeroVector;
	FVector IKTwoBone_MathVectorScale_Result = FVector::ZeroVector;
	FRotator GetLengthOfChain_57_Entry_Initial_1 = FRotator::ZeroRotator;
	FVector DrawSlopeRectangle_MathVectorAdd_1_Result = FVector::ZeroVector;
	FVector IKThreeBone_Entry_Primary_Axis = FVector::ZeroVector;
	FVector IKThreeBone_Entry_scale = FVector::ZeroVector;
	FVector GetLengthOfChain_57_MathVectorDistance_B = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Rotate_Vector_Result = FVector::ZeroVector;
	FVector LocalVariable__Orient_Bones_Secondary_Target = FVector::ZeroVector;
	FVector GetTransforms_ArrayAdd_2_Element = FVector::ZeroVector;
	FVector DrawSlopeRectangle_SphereTraceByObjectTypes_HitNormal = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_RigVMFunction_MathTransformTransformVector_1_1_Location = FVector::ZeroVector;
	FVector DrawSlopeRectangle_Entry_Axis = FVector::ZeroVector;
	FVector Get_BBox_of_Skeleton_If_Result = FVector::ZeroVector;
	FVector Orient_Bones_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector IKTwoBone_Entry_scale = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorAdd_2_Result = FVector::ZeroVector;
	FVector FindClosestBone_MathVectorDistance_A = FVector::ZeroVector;
	FVector IKTwoBone_MathVectorScale_1_Result = FVector::ZeroVector;
	FVector IKTwoBone_DebugLineItemSpace_A = FVector::ZeroVector;
	FVector MirrorControl_Entry_MirrorAxis = FVector::ZeroVector;
	FVector Scale_Module_Controls_Multiply_1_Multiply_1_Result = FVector::ZeroVector;
	FVector Color_Module_Controls_Get_Module_Metadata_4_1_Value = FVector::ZeroVector;
	FVector Axis_to_Bool_RigVMFunction_MathVectorMake_Result = FVector::ZeroVector;
	FVector Axis_to_Bool_Entry_Value = FVector::ZeroVector;
	FVector IKTwoBone_MathVectorDistance_1_B = FVector::ZeroVector;
	FVector Orient_Bones_DISPATCH_RigVMDispatch_If_Result = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorScale_Result = FVector::ZeroVector;
	FVector DrawSlopeRectangle_SphereTraceByObjectTypes_HitLocation = FVector::ZeroVector;
	FVector Scale_Module_Controls_Multiply_1_Multiply_1_1_B = FVector::ZeroVector;
	FVector IKThreeBone_Entry_Secondary_Axis = FVector::ZeroVector;
	FVector Orient_Bones_DISPATCH_RigVMDispatch_If_True = FVector::ZeroVector;
	FVector DrawSlopeRectangle_MathVectorAdd_1_1_Result = FVector::ZeroVector;
	FVector DrawSlopeRectangle_SphereTraceByObjectTypes_1_HitNormal = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Velocity = FVector::ZeroVector;
	FVector Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Result = FVector::ZeroVector;
	FVector IKTwoBone_Entry_Primary_Axis = FVector::ZeroVector;
	FVector DrawSlopeRectangle_SphereTraceByObjectTypes_1_HitLocation = FVector::ZeroVector;
	FVector Scale_Module_Controls_Multiply_1_Multiply_1_B = FVector::ZeroVector;
	FLinearColor ColorizeControls_Entry_RightColor = FLinearColor(ForceInitToZero);
	TArray<FCachedRigElement> IKTwoBone_GetTransform_4_CachedIndex;
	FLinearColor ColorizeControls_Entry_LeftColor = FLinearColor(ForceInitToZero);
	FLinearColor ColorizeControls_Entry_CenterColor = FLinearColor(ForceInitToZero);
	FRigElementKey IKThreeBone_Entry_Pole_Vector_Node;
	FRigElementKey GetLengthOfChain_57_ArrayIterator_Element;
	TArray<FRigElementKey> ColorizeControls_Entry_controls;
	TArray<FRigUnit_CCDIK_WorkData> ChainDynamics_CCDIKItemArray_WorkData;
	TArray<FRigUnit_SphereTrace_WorkData> DrawSlopeRectangle_SphereTraceByObjectTypes_WorkData;
	TArray<FVectorSpringState> ChainDynamics_SpringInterpVectorV2_SpringState;
	TArray<FCachedRigElement> Piston_PositionConstraintLocalSpaceOffset_1_ChildCache;
	TArray<FConstraintParent> Piston_PositionConstraintLocalSpaceOffset_1_Parents__IO;
	TArray<FVector> ChainDynamics_SpringInterpVectorV2_SimulatedResult;
	TArray<FCachedRigElement> ColorizeControls_SetControlColor_1_1_1_CachedControlIndex;
	TArray<FCachedRigElement> ChainDynamics_RigUnit_GetTransform_4_CachedIndex;
	TArray<FRigElementKey> IKThreeBone_CollectionChainArray_Items;
	TArray<FCachedRigElement> Piston_PositionConstraintLocalSpaceOffset_ChildCache;
	FRigElementKey ChainDynamics_Entry_End_Control;
	TArray<FCachedRigElement> IKThreeBone_ItemExists_CachedIndex;
	TArray<FRigElementKey> ChainDynamics_Entry_Bones;
	TArray<FCachedRigElement> ColorizeControls_SetControlColor_1_1_CachedControlIndex;
	TArray<FCachedRigElement> GetLengthOfChain_57_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> IKThreeBone_HierarchyGetParent_CachedChild;
	TArray<FCachedRigElement> IKThreeBone_HierarchyGetParent_CachedParent;
	TArray<FCachedRigElement> IKThreeBone_ProjectTransformToNewParent_1_CachedChild;
	FRigElementKey GetLengthOfChain_57_ArrayGetAtIndex_Element;
	TArray<FRigUnit_SphereTrace_WorkData> DrawSlopeRectangle_SphereTraceByObjectTypes_1_WorkData;
	TArray<FCachedRigElement> DrawSlopeRectangle_AimBoneMath_2_PrimaryCachedSpace;
	TArray<FRigElementKey> TwistBones_Entry_Bones_to_Twist;
	FRigElementKey TwistBones_Entry_Start;
	TArray<FCachedRigElement> ComputePoleVector_GetTransform_1_1_CachedIndex;
	TArray<FCachedRigElement> GetLengthOfChain_57_GetTransform_CachedIndex;
	TArray<FRigElementKey> FindClosestBone_Entry_Bones;
	TArray<FCachedRigElement> IKThreeBone_ProjectTransformToNewParent_CachedNewParent;
	TArray<FCachedRigElement> ComputePoleVector_GetTransform_CachedIndex;
	FRigElementKey FindClosestBone_Entry_Item;
	TArray<FCachedRigElement> DrawSlopeRectangle_AimBoneMath_2_SecondaryCachedSpace;
	TArray<FCachedRigElement> ComputePoleVector_GetTransform_1_CachedIndex;
	FRigElementKey ComputePoleVector_Entry_Bone_C;
	FRigElementKey FindClosestBone_Return_Value;
	TArray<FVector> GetTransforms_Return_positions;
	TArray<FQuat> GetTransforms_Return_rotations;
	TArray<FVector> GetTransforms_Return_scales;
	TArray<bool> DrawSlopeRectangle_AimBoneMath_2_bIsInitialized;
	FRigElementKey GetTransforms_ArrayIterator_3_Element;
	TArray<bool> Piston_AimConstraintLocalSpaceOffset_bIsInitialized;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> Piston_AimConstraintLocalSpaceOffset_ParentCaches;
	FRigElementKey IKTwoBone_Entry_Pole_Vector_Node;
	TArray<FConstraintParent> Piston_AimConstraintLocalSpaceOffset_Parents__IO;
	FRigElementKey IKTwoBone_Entry_Bone_A;
	TArray<FCachedRigElement> ColorizeControls_GetTransform_2_1_CachedIndex;
	FRigElementKey IKTwoBone_Entry_Bone_B;
	FRigElementKey IKTwoBone_Entry_Bone_C;
	FRigElementKey FindClosestBone_ArrayIterator_Element;
	FRigElementKey IKTwoBone_Entry_End_Ctrl;
	TArray<FTransform> DrawTransforms_Entry_Transforms;
	FRigElementKey ColorizeControls_GetTransform_2_1_Item__IO;
	TArray<FCachedRigElement> ColorizeControls_SetControlColor_1_CachedControlIndex;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> HideControls_SetControlVisibility_CachedControlIndices;
	FRigElementKey DrawSlopeRectangle_Entry_Item;
	FRigElementKey TwistBones_ArrayIterator_Element;
	TArray<FCachedRigElement> ColorizeControls_GetTransform_2_CachedIndex;
	FRigElementKey ComputePoleVector_Entry_Bone_A;
	FRigElementKey ColorizeControls_GetTransform_2_Item__IO;
	TArray<FCachedRigElement> ColorizeControls_GetTransform_2_1_1_CachedIndex;
	TArray<FCachedRigElement> TwistBones_GetTransform_CachedIndex;
	FRigElementKey ColorizeControls_GetTransform_2_1_1_Item__IO;
	TArray<FCachedRigElement> IKTwoBone_RigUnit_GetTransform_14_1_CachedIndex;
	TArray<FCachedRigElement> IKTwoBone_ProjectTransformToNewParent_CachedNewParent;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> Piston_PositionConstraintLocalSpaceOffset_1_ParentCaches;
	TArray<FCachedRigElement> FKChain_ParentConstraint_ChildCache;
	TArray<FCachedRigElement> IKTwoBone_RigUnit_GetTransform_14_1_1_1_CachedIndex;
	FRigElementKey ColorizeControls_ArrayIterator_Element;
	TArray<FCachedRigElement> DrawSlopeRectangle_RigUnit_GetTransform_5_CachedIndex;
	TArray<FConstraintParent> FKChain_ParentConstraint_Parents__IO;
	FRigElementKey IKThreeBone_Entry_Bone_A;
	FRigElementKey IKThreeBone_Entry_Bone_B;
	FRigElementKey IKThreeBone_Entry_Bone_C;
	FRigElementKey IKThreeBone_Entry_Bone_D;
	FRigElementKey IKThreeBone_Entry_Foot_Ctrl;
	FRigElementKey IKThreeBone_Entry_Thigh_Ctrl_Optional;
	TArray<FCachedRigElement> IKTwoBone_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> FindClosestBone_GetTransform_CachedIndex;
	TArray<FConstraintParent> TwistBones_RotationConstraint_Parents__IO;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> Piston_PositionConstraintLocalSpaceOffset_ParentCaches;
	TArray<FCachedRigElement> SnapTransform_SetTransform_CachedIndex;
	FRigElementKey HideControls_ArrayIterator_Element;
	TArray<FCachedRigElement> IKThreeBone_GetTransform_CachedIndex;
	TArray<FRigUnit_CCDIK_WorkData> IKThreeBone_CCDIKItemArray_1_WorkData;
	TArray<FConstraintParent> Piston_PositionConstraintLocalSpaceOffset_Parents__IO;
	FLinearColor DrawSlopeRectangle_Entry_Color = FLinearColor(ForceInitToZero);
	TArray<bool> Piston_AimConstraintLocalSpaceOffset_1_bIsInitialized;
	FRigElementKey IKThreeBone_HierarchyGetParent_Parent;
	TArray<FCachedRigElement> IKTwoBone_GetTransform_2_CachedIndex;
	TArray<FRigElementKey> ColorizeControls_ArrayDifference_Result;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> Piston_AimConstraintLocalSpaceOffset_1_ParentCaches;
	FRigElementKey FKChain_ArrayIterator_Element;
	TArray<FCachedRigElement> IKThreeBone_ProjectTransformToNewParent_1_CachedOldParent;
	TArray<FCachedRigElement> IKThreeBone_ProjectTransformToNewParent_1_CachedNewParent;
	TArray<FCachedRigElement> IKThreeBone_SetTransform_CachedIndex;
	TArray<FCachedRigElement> Piston_AimConstraintLocalSpaceOffset_1_ChildCache;
	TArray<FCachedRigElement> Piston_AimConstraintLocalSpaceOffset_1_WorldUpSpaceCache;
	TArray<FCachedRigElement> IKThreeBone_ProjectTransformToNewParent_CachedChild;
	TArray<FCachedRigElement> IKThreeBone_ProjectTransformToNewParent_CachedOldParent;
	TArray<FCachedRigElement> FindClosestBone_GetTransform_1_CachedIndex;
	TArray<FConstraintParent> Piston_AimConstraintLocalSpaceOffset_1_Parents__IO;
	TArray<FCachedRigElement> IKThreeBone_AimItem_1_1_1_1_CachedItem;
	TArray<FCachedRigElement> IKThreeBone_AimItem_1_1_1_1_PrimaryCachedSpace;
	TArray<FCachedRigElement> IKThreeBone_AimItem_1_1_1_1_SecondaryCachedSpace;
	TArray<bool> IKThreeBone_AimItem_1_1_1_1_bIsInitialized;
	TArray<FRigElementKey> GetTransforms_Entry_Items;
	TArray<FTransform> GetTransforms_Return_transforms;
	TArray<FRigElementKey> FKChain_Entry_Controls;
	TArray<FRigElementKey> FKChain_Entry_Bones;
	TArray<FCachedRigElement> IKTwoBone_GetTransform_3_CachedIndex;
	TArray<FRigElementKey> GetLengthOfChain_57_Entry_Bones;
	TArray<FCachedRigElement> Piston_GetTransform_2_1_1_CachedIndex;
	TArray<FCachedRigElement> IKTwoBone_TwoBoneIKSimplePerItem_CachedItemAIndex;
	TArray<FCachedRigElement> IKTwoBone_TwoBoneIKSimplePerItem_CachedItemBIndex;
	TArray<FCachedRigElement> Piston_AimConstraintLocalSpaceOffset_ChildCache;
	TArray<FCachedRigElement> Piston_AimConstraintLocalSpaceOffset_WorldUpSpaceCache;
	TArray<FCachedRigElement> GetTransforms_GetTransform_CachedIndex;
	TArray<FCachedRigElement> IKTwoBone_TwoBoneIKSimplePerItem_CachedEffectorItemIndex;
	FRigElementKey Piston_Entry_End_Bone;
	FRigElementKey Piston_Entry_Start_Bone;
	TArray<FCachedRigElement> IKTwoBone_TwoBoneIKSimplePerItem_CachedPoleVectorSpaceIndex;
	FRigElementKey Piston_Entry_Up_Ctrl;
	TArray<FCachedRigElement> Piston_GetTransform_2_CachedIndex;
	FRigElementKey Piston_Entry_End_Ctrl;
	TArray<FRigElementKey> ColorizeControls_Entry_ignore_ctrls;
	TArray<FRigElementKey> HideControls_Entry_controls;
	FRigElementKey TwistBones_Entry_End;
	FRigElementKey ComputePoleVector_Entry_Bone_B;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> FKChain_ParentConstraint_ParentCaches;
	FRigElementKey Piston_Entry_Start_Ctrl;
	FLinearColor DrawTransforms_Entry_Color = FLinearColor(ForceInitToZero);
	TArray<FCachedRigElement> DrawAxis_GetTransform_CachedIndex;
	FRigElementKey DrawAxis_Entry_Item;
	TArray<FCachedRigElement> DrawItems_GetTransform_CachedIndex;
	FRigElementKey DrawItems_ArrayIterator_Element;
	TArray<FRigElementKey> DrawItems_Entry_Items;
	TArray<FCachedRigElement> IKTwoBone_ProjectTransformToNewParent_CachedChild;
	FRigElementKey MirrorControl_Entry_MirrorFrom;
	FRigElementKey MirrorControl_Entry_MirrorTo;
	TArray<bool> AimAt_AimBoneMath_bIsInitialized;
	TArray<FCachedRigElement> IKTwoBone_ProjectTransformToNewParent_CachedOldParent;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> TwistBones_RotationConstraint_ParentCaches;
	TArray<FCachedRigElement> AimAt_AimBoneMath_SecondaryCachedSpace;
	TArray<FCachedRigElement> AimAt_AimBoneMath_PrimaryCachedSpace;
	TArray<FCachedRigElement> MirrorControl_RigUnit_GetTransform_CachedIndex;
	TArray<FCachedRigElement> AimAt_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> AimAt_GetTransform_2_CachedIndex;
	TArray<FCachedRigElement> AimAt_GetTransform_CachedIndex;
	TArray<FCachedRigElement> AimAt_SetTransform_CachedIndex;
	TArray<FCachedRigElement> MirrorControl_SetTransform_CachedIndex;
	TArray<FRigElementKey> ReparentControls_Entry_Ctrls;
	FRigElementKey AimAt_Entry_Up_Vector_Object;
	FRigElementKey ReparentControls_Entry_IK_Parent;
	FRigElementKey AimAt_Entry_target;
	FRigElementKey AimAt_Entry_object;
	FRigElementKey ReparentControls_ArrayIterator_3_Element;
	TArray<FCachedRigElement> SnapTransform_GetTransform_CachedIndex;
	FRigElementKey FKChain_ArrayGetAtIndex_Element;
	FRigElementKey SnapTransform_Entry_Target;
	TArray<FCachedRigElement> TwistBones_RotationConstraint_ChildCache;
	FRigElementKey ReparentControls_ArrayIterator_3_1_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Set_Transform_2_CachedIndex;
	FLinearColor Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Value = FLinearColor(ForceInitToZero);
	TArray<FVector> Get_BBox_of_Skeleton_RigVMFunction_MathTransformArrayToSRT_1_Scales;
	FRigElementKey Add_Null_Above_Entry_Item;
	FRigElementKey Add_Null_Above_Return_Null;
	FLinearColor Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Result = FLinearColor(ForceInitToZero);
	TArray<FRigUnit_SphereTrace_WorkData> Create_Slope_Rectangle_SphereTraceByObjectTypes_WorkData;
	FRigElementKey Add_Null_Above_HierarchyGetParent_Parent;
	TArray<FCachedRigElement> Add_Null_Above_HierarchyGetParent_CachedChild;
	TArray<FCachedRigElement> Add_Null_Above_HierarchyGetParent_CachedParent;
	TArray<FCachedRigElement> Local_Chain_Dynamics_AimBoneMath_2_SecondaryCachedSpace;
	TArray<bool> Local_Chain_Dynamics_AimBoneMath_2_bIsInitialized;
	TArray<FCachedRigElement> Local_Chain_Dynamics_AimBoneMath_2_PrimaryCachedSpace;
	TArray<FQuat> Get_BBox_of_Skeleton_RigVMFunction_MathTransformArrayToSRT_1_Rotations;
	TArray<FCachedRigElement> Add_Null_Above_GetTransform_1_CachedIndex;
	TArray<FVector> Get_BBox_of_Skeleton_RigVMFunction_MathTransformArrayToSRT_1_Translations;
	TArray<FRigElementKey> Clamp_Array_Entry_Array;
	TArray<FRigElementKey> Clamp_Array_Return_Value;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Cache;
	FRigElementKey Clamp_Array_ArrayIterator_Element;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> Get_BBox_of_Skeleton_GetTransformItemArray_1_CachedIndex;
	TArray<FTransform> Get_BBox_of_Skeleton_GetTransformItemArray_1_Transforms;
	TArray<FRigElementKey> Get_BBox_of_Skeleton_CollectionNameSearchArray_1_Items;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Set_Transform_1_CachedIndex;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_DISPATCH_RigDispatch_GetMetadata_5_1_Cache;
	FRigElementKey Connect_to_Module_Metadata_Entry_Connector;
	FLinearColor Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value = FLinearColor(ForceInitToZero);
	FRigElementKey Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element;
	FRigElementKey Control_Stack_at_Item_Return_Null;
	TArray<FCachedRigElement> Set_Offset_Transform_from_Current_Set_Transform_2_CachedIndex;
	FRigElementKey Parent_Entry_Child;
	FRigElementKey IKThreeBone_v2_Entry_Bone_B;
	TArray<FRigElementKey> Color_Module_Controls_Entry_Controls;
	FRigElementKey Control_Stack_at_Item_Return_Control;
	TArray<FCachedRigElement> Add_Null_Below_GetTransform_1_CachedIndex;
	FRigElementKey Control_Stack_at_Item_Return_Secondary;
	TArray<FCachedRigElement> Set_Offset_Transform_from_Current_GetTransform_8_CachedIndex;
	TArray<FCachedRigElement> Scale_Module_Controls_GetShapeTransform_CachedControlIndex;
	FRigElementKey Parent_Entry_New_Parent;
	TArray<FName> Find_first_in_Hierarchy_Entry_Ignore;
	TArray<FRigElementKey> Find_first_in_Hierarchy_CollectionChildrenArray_Items;
	FRigElementKey Control_Stack_at_Position_Entry_Parent;
	FRigElementKey Connect_to_Module_Metadata_DISPATCH_RigDispatch_GetModuleMetadata_Value;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_GetTransform_1_CachedIndex;
	TArray<FRigUnit_SphereTrace_WorkData> Create_Slope_Rectangle_SphereTraceByObjectTypes_1_WorkData;
	TArray<bool> Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_bIsInitialized;
	TArray<FRigElementKey> Scale_Module_Controls_Entry_Controls;
	TArray<FCachedRigElement> Control_Stack_at_Position_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedChild;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace;
	FRigElementKey Set_Offset_Transform_from_Current_Entry_Control;
	TArray<FCachedRigElement> Control_Stack_at_Position_GetTransform_2_CachedIndex;
	FRigElementKey Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Element;
	TArray<FVector> Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SimulatedResult;
	FLinearColor Color_Module_Controls_DISPATCH_RigVMDispatch_If_Result = FLinearColor(ForceInitToZero);
	FLinearColor Color_Module_Controls_Entry_CenterColor = FLinearColor(ForceInitToZero);
	FLinearColor Color_Module_Controls_Entry_RightColor = FLinearColor(ForceInitToZero);
	FRigElementKey Control_Stack_at_Position_SpawnControl_1_Item;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_7_CachedIndex;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Get_Next_Local_Transform_GetTransform_1_CachedIndex;
	TArray<FQuat> Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Set_Transform_2_CachedIndex;
	FRigElementKey Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_ArrayIterator_4_Element;
	FRigElementKey Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element;
	TArray<FCachedRigElement> Control_Stack_at_Position_GetTransform_CachedIndex;
	TArray<FCachedRigElement> Control_Stack_at_Position_Set_Transform_CachedIndex;
	TArray<FRigElementKey> Connect_to_Module_Metadata_GetCandidates_1_Candidates;
	FRigElementKey Control_Stack_at_Position_SpawnControl_Item;
	FRigElementKey Control_Stack_at_Position_If_1_Result;
	FRigElementKey Control_Stack_at_Position_Return_Control;
	FRigElementKey Control_Stack_at_Position_HierarchyAddNull_1_Item;
	FRigElementKey Control_Stack_at_Position_Return_Null;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_AimBoneMath_2_SecondaryCachedSpace;
	TArray<FCachedRigElement> Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Cache;
	FRigElementKey Add_Null_Below_Return_Null;
	FRigElementKey Add_Null_Below_Entry_Item;
	FRigElementKey Control_Stack_at_Position_Return_Secondary;
	FRigElementKey Control_Stack_at_Item_Entry_Item;
	TArray<FCachedRigElement> Scale_Module_Controls_SetShapeTransform_CachedControlIndex;
	FRigElementKey Control_Stack_at_Position_Return_Bottom_Null;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_7_CachedIndex;
	FRigElementKey Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Get_Next_Global_Transform_GetTransform_CachedIndex;
	FRigElementKey Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element;
	TArray<FRigElementKey> Find_first_in_Hierarchy_HierarchyGetParentsItemArray_Parents;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace;
	TArray<FCachedRigElement> Parent_ProjectTransformToNewParent_CachedChild;
	TArray<FCachedRigElement> Parent_Set_Transform_CachedIndex;
	FRigElementKey Control_Stack_at_Item_Return_Bottom_Null;
	FRigElementKey Find_first_in_Hierarchy_Return_Item_Found;
	FLinearColor Color_Module_Controls_Entry_LeftColor = FLinearColor(ForceInitToZero);
	FRigElementKey Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element;
	TArray<double> LocalVariable__Local_Chain_Dynamics_v02_Blend_Values;
	TArray<FTransform> LocalVariable__Local_Chain_Dynamics_v02_Current_Transforms;
	TArray<FRigElementKey> Local_Chain_Dynamics_v02_Entry_Bones;
	TArray<FCachedRigElement> Control_Stack_at_Item_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> GetLengthOfChain_GetTransform_CachedIndex;
	FRigElementKey Control_Stack_at_Position_Add_Null_Above_Null;
	FRigElementKey Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element;
	TArray<FCachedRigElement> Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Cache;
	TArray<FCachedRigElement> Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Cache;
	TArray<FCachedRigElement> GetLengthOfChain_GetTransform_1_CachedIndex;
	TArray<FVectorSpringState> Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_SpringState;
	TArray<FRigElementKey> Get_Controls_Return_Items;
	FRigElementKey Add_Jiggle_Entry_Ctrl;
	FRigElementKey Add_Jiggle_Entry_Child_to_Jiggle;
	FRigElementKey GetLengthOfChain_ArrayIterator_Element;
	FRigElementKey LocalVariable__GetLengthOfChain_currentElement;
	TArray<FRigElementKey> GetLengthOfChain_Entry_Bones;
	TArray<bool> IKThreeBone_v2_AimItem_1_1_1_1_bIsInitialized;
	FRigElementKey Connect_to_Module_Metadata_GetCandidates_1_Connector;
	TArray<FCachedRigElement> Add_Jiggle_GetTransform_CachedIndex;
	TArray<bool> Local_Chain_Dynamics_v02_AimBoneMath_2_bIsInitialized;
	TArray<FCachedRigElement> IKThreeBone_v2_AimItem_1_1_1_1_SecondaryCachedSpace;
	TArray<FCachedRigElement> Add_Jiggle_RigUnit_GetTransform_1_1_CachedIndex;
	TArray<FCachedRigElement> IKThreeBone_v2_AimItem_1_1_1_1_PrimaryCachedSpace;
	TArray<FCachedRigElement> IKThreeBone_v2_AimItem_1_1_1_1_CachedItem;
	TArray<FCachedRigElement> IKThreeBone_v2_ProjectTransformToNewParent_CachedNewParent;
	TArray<FVector> Add_Jiggle_SpringInterp_SimulatedResult;
	TArray<FVectorSpringState> Add_Jiggle_SpringInterp_SpringState;
	TArray<FCachedRigElement> Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Cache;
	TArray<FRigElementKey> Local_Chain_Dynamics_Entry_Bones;
	TArray<FCachedRigElement> IKThreeBone_v2_ProjectTransformToNewParent_CachedOldParent;
	TArray<FCachedRigElement> IKThreeBone_v2_ProjectTransformToNewParent_CachedChild;
	TArray<FCachedRigElement> IKThreeBone_v2_SetTransform_CachedIndex;
	TArray<FCachedRigElement> IKThreeBone_v2_ProjectTransformToNewParent_1_CachedNewParent;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_AimBoneMath_2_PrimaryCachedSpace;
	TArray<FCachedRigElement> IKThreeBone_v2_ProjectTransformToNewParent_1_CachedChild;
	TArray<FCachedRigElement> Control_Stack_at_Position_Set_Transform_1_CachedIndex;
	FRigElementKey Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Element;
	TArray<FCachedRigElement> Control_Stack_at_Position_SetMetadataTag_CachedIndex;
	TArray<FCachedRigElement> IKThreeBone_v2_HierarchyGetParent_CachedChild;
	FRigElementKey IKThreeBone_v2_HierarchyGetParent_Parent;
	TArray<FCachedRigElement> IKThreeBone_v2_ItemExists_CachedIndex;
	FRigElementKey Control_Stack_at_Item_Entry_Parent;
	TArray<FRigUnit_CCDIK_WorkData> IKThreeBone_v2_CCDIKItemArray_1_WorkData;
	TArray<FCachedRigElement> IKThreeBone_v2_GetTransform_CachedIndex;
	TArray<FRigElementKey> IKThreeBone_v2_CollectionChainArray_Items;
	FRigElementKey IKThreeBone_v2_Entry_Thigh_Ctrl_Optional;
	FRigElementKey Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element;
	FRigElementKey IKThreeBone_v2_Entry_Foot_Ctrl;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Get_Next_Global_Transform_GetTransform_CachedIndex;
	FRigElementKey IKThreeBone_v2_Entry_Bone_D;
	FRigElementKey IKThreeBone_v2_Entry_Bone_C;
	FRigElementKey Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element;
	FRigElementKey Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_v02_GetTransform_6_CachedIndex;
	FRigElementKey IKThreeBone_v2_Entry_Bone_A;
	FRigElementKey IKThreeBone_v2_Entry_Pole_Vector_Node;
	TArray<FCachedRigElement> Control_Stack_at_Position_Set_Transform_1_1_CachedIndex;
	TArray<FCachedRigElement> Parent_ProjectTransformToNewParent_CachedOldParent;
	TArray<FCachedRigElement> Parent_ProjectTransformToNewParent_CachedNewParent;
	FRigElementKey Find_first_in_Hierarchy_Entry_Item;
	FLinearColor Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Value = FLinearColor(ForceInitToZero);
	TArray<FRigElementKeyCollection> Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedParents;
	FRigElementKey Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element;
	TArray<FName> Find_first_in_Hierarchy_Entry_Search_for;
	TArray<FCachedRigElement> Create_Slope_Rectangle_RigUnit_GetTransform_5_CachedIndex;
	TArray<FQuaternionSpringState> Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState;
	FRigElementKey Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Element;
	TArray<bool> Create_Slope_Rectangle_AimBoneMath_2_bIsInitialized;
	TArray<FCachedRigElement> Create_Slope_Rectangle_AimBoneMath_2_SecondaryCachedSpace;
	TArray<FCachedRigElement> Create_Slope_Rectangle_AimBoneMath_2_PrimaryCachedSpace;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Cache;
	FLinearColor Create_Slope_Rectangle_Entry_Color = FLinearColor(ForceInitToZero);
	FRigElementKey Create_Slope_Rectangle_Entry_Item;
	FRigElementKey SnapTransform_Entry_Item;
	FLinearColor Debug_Transforms_Entry_Color = FLinearColor(ForceInitToZero);
	TArray<FTransform> Debug_Transforms_Entry_Transforms;
	TArray<FCachedRigElement> Debug_Item_GetTransform_CachedIndex;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Cache;
	FRigElementKey Debug_Item_Entry_Item;
	FRigElementKey GetLengthOfChain_ArrayGetAtIndex_Element;
	FRigElementKey Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element;
	TArray<FCachedRigElement> Debug_Items_GetTransform_CachedIndex;
	FRigElementKey Debug_Items_ArrayIterator_Element;
	TArray<FRigElementKey> Debug_Items_Entry_Items;
	FRigElementKey Create_Socket_at_Metadata_HierarchyAddSocket_1_Item;
	TArray<FCachedRigElement> Local_Chain_Dynamics_GetTransform_1_CachedIndex;
	FRigElementKey Create_Socket_at_Metadata_Return_Bone;
	FRigElementKey Create_Socket_at_Metadata_Return_New_Socket;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Cache;
	FString Create_Socket_at_Metadata_Entry_Description;
	FLinearColor Create_Socket_at_Metadata_Entry_Color = FLinearColor(ForceInitToZero);
	FString Create_Bone_Chain_RigVMFunction_StringPadInteger_Result;
	FRigElementKey Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Result;
	FRigElementKey Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_1_Element;
	FRigElementKey Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Element;
	FRigElementKey Create_Bone_Chain_HierarchyAddBone_Item;
	TArray<FRigElementKey> Create_Bone_Chain_Return_Bones;
	FRigElementKey Create_Bone_Chain_Entry_Parent;
	TArray<FTransform> Create_Bone_Chain_Entry_Transforms;
	TArray<FCachedRigElement> Orient_Bones_GetTransform_1_CachedIndex;
	FRigElementKey Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_1_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Get_Next_Local_Transform_GetTransform_1_CachedIndex;
	TArray<FCachedRigElement> Orient_Bones_GetTransform_CachedIndex;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_3_Element;
	TArray<FStandardFunctionLibrary_FCachedRigElement_Array> Orient_Bones_GetTransformItemArray_CachedIndex;
	TArray<FTransform> Orient_Bones_GetTransformItemArray_Transforms;
	TArray<FCachedRigElement> Orient_Bones_Set_Transform_CachedIndex;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_Element;
	TArray<FVector> Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SimulatedResult;
	TArray<FVectorSpringState> Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_SpringState;
	FRigElementKey Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Value;
	TArray<FCachedRigElement> Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Cache;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Element;
	TArray<FCachedRigElement> Orient_Bones_Set_Transform_1_CachedIndex;
	TArray<bool> Orient_Bones_AimBoneMath_bIsInitialized;
	TArray<FCachedRigElement> Orient_Bones_AimBoneMath_SecondaryCachedSpace;
	TArray<FQuat> Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SimulatedResult;
	TArray<FQuaternionSpringState> Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_SpringState;
	TArray<FCachedRigElement> Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Cache;
	TArray<FCachedRigElement> Orient_Bones_AimBoneMath_PrimaryCachedSpace;
	TArray<FCachedRigElement> Orient_Bones_GetTransform_4_1_1_1_CachedIndex;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_1_Element;
	TArray<FCachedRigElement> Orient_Bones_GetTransform_4_1_1_CachedIndex;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Element;
	TArray<FCachedRigElement> Add_Jiggle_RigUnit_SetTransform_CachedIndex;
	TArray<FCachedRigElement> Orient_Bones_HierarchyGetParent_1_CachedParent;
	TArray<FCachedRigElement> Orient_Bones_HierarchyGetParent_1_CachedChild;
	FRigElementKey Orient_Bones_HierarchyGetParent_1_Parent;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_PrimaryCachedSpace;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_SecondaryCachedSpace;
	TArray<bool> Local_Chain_Dynamics_Aim_Spring_AimBoneMath_1_1_bIsInitialized;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetAtIndex_2_Element;
	TArray<FCachedRigElement> Local_Chain_Dynamics_Set_Transform_1_CachedIndex;
	TArray<FCachedRigElement> Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Cache;
	TArray<FRigElementKey> Project_Controls_to_New_Parent_Entry_Array;
	FRigElementKey Project_Controls_to_New_Parent_Entry_New_Parent;
	TArray<FCachedRigElement> IKThreeBone_v2_ProjectTransformToNewParent_1_CachedOldParent;
	FRigElementKey Project_Controls_to_New_Parent_ArrayIterator_7_Element;
	TArray<FCachedRigElement> Orient_Bones_HierarchyGetParent_CachedParent;
	TArray<FCachedRigElement> Orient_Bones_HierarchyGetParent_CachedChild;
	FRigElementKey Orient_Bones_HierarchyGetParent_Parent;
	FRigElementKey Project_Controls_to_New_Parent_DISPATCH_RigDispatch_GetMetadata_5_1_Value;
	FRigElementKey Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Element;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ItemExists_CachedIndex;
	TArray<FCachedRigElement> IKThreeBone_v2_HierarchyGetParent_CachedParent;
	TArray<FRigElementKey> Orient_Bones_Entry_Bones;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_1_CachedChild;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_1_CachedOldParent;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_1_CachedNewParent;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_Set_Transform_4_1_1_1_CachedIndex;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_DISPATCH_RigDispatch_GetMetadata_5_Cache;
	FRigElementKey Project_Controls_to_New_Parent_DISPATCH_RigDispatch_GetMetadata_5_Value;
	FLinearColor Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Result = FLinearColor(ForceInitToZero);
	TArray<FCachedRigElement> Local_Chain_Dynamics_GetTransform_6_CachedIndex;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_CachedChild;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_CachedOldParent;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_ProjectTransformToNewParent_1_1_CachedNewParent;
	TArray<FCachedRigElement> Project_Controls_to_New_Parent_Set_Transform_4_1_1_CachedIndex;
	FName GetTransforms_ArrayIterator_3_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_Contains_2_Name = NAME_None;
	FName IKThreeBone_Branch_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element = NAME_None;
	FName Control_Stack_at_Position_BranchNode_2_BlockToRun = NAME_None;
	FName Clamp_Array_ArrayIterator_BlockToRun = NAME_None;
	FName Control_Stack_at_Item_Entry_Control_Suffix = NAME_None;
	FName Control_Stack_at_Position_Concat_2_Result = NAME_None;
	FName Control_Stack_at_Position_Entry_Null_Suffix = NAME_None;
	FName Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	FName Control_Stack_at_Item_Entry_Null_Suffix = NAME_None;
	FName Control_Stack_at_Position_Concat_2_1_Result = NAME_None;
	FName Control_Stack_at_Position_Branch_BlockToRun = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	FName Control_Stack_at_Item_If_False = NAME_None;
	FName Control_Stack_at_Item_If_Result = NAME_None;
	FName Get_Controls_Entry_Partial_Name = NAME_None;
	FName Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	FName Control_Stack_at_Position_Concat_Result = NAME_None;
	FName DrawTransforms_ArrayIterator_1_BlockToRun = NAME_None;
	FName Control_Stack_at_Position_BranchNode_1_BlockToRun = NAME_None;
	FName DrawTransforms_Branch_BlockToRun = NAME_None;
	FName Control_Stack_at_Position_Concat_1_1_Result = NAME_None;
	FName Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	FName Control_Stack_at_Position_Entry_Name = NAME_None;
	FName GetLengthOfChain_57_Branch_BlockToRun = NAME_None;
	FName ReparentControls_ArrayIterator_3_BlockToRun = NAME_None;
	FName Project_Controls_to_New_Parent_ArrayIterator_7_BlockToRun = NAME_None;
	FName Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	FName Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
	FName Project_Controls_to_New_Parent_Branch_BlockToRun = NAME_None;
	FName Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
	FName GetLengthOfChain_57_ArrayIterator_BlockToRun = NAME_None;
	FName Control_Stack_at_Item_Entry_Name = NAME_None;
	FName ReparentControls_Branch_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element = NAME_None;
	FName Control_Stack_at_Position_Entry_Control_Suffix = NAME_None;
	FName ReparentControls_ArrayIterator_3_1_BlockToRun = NAME_None;
	FName Clamp_Array_Branch_BlockToRun = NAME_None;
	FName Add_Null_Above_Replace_Name = NAME_None;
	FName Add_Null_Above_Concat_Result = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	FName Add_Null_Above_Replace_Result = NAME_None;
	FName Add_Null_Above_Entry_New_Suffix = NAME_None;
	FName Debug_Items_Branch_BlockToRun = NAME_None;
	FName Debug_Items_ArrayIterator_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element = NAME_None;
	FName ColorizeControls_ArrayIterator_BlockToRun = NAME_None;
	FName Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_BlockToRun = NAME_None;
	FName Orient_Bones_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_Contains_Name = NAME_None;
	FName SnapTransform_BranchNode_BlockToRun = NAME_None;
	FName AimAt_Branch_BlockToRun = NAME_None;
	FName AimAt_Branch_1_BlockToRun = NAME_None;
	FName Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	FName Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
	FName Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_ArrayIterator_4_BlockToRun = NAME_None;
	FName Create_Bone_Chain_Concat_1_Concat_3_Result = NAME_None;
	FName ColorizeControls_BranchNode_1_BlockToRun = NAME_None;
	FName Debug_Transforms_Branch_BlockToRun = NAME_None;
	FName ColorizeControls_BranchNode_BlockToRun = NAME_None;
	FName ColorizeControls_BranchNode_2_BlockToRun = NAME_None;
	FName ColorizeControls_Branch_1_1_BlockToRun = NAME_None;
	FName Debug_Item_Branch_BlockToRun = NAME_None;
	FName IKThreeBone_v2_Branch_BlockToRun = NAME_None;
	FName Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	FName Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	FName ColorizeControls_Branch_BlockToRun = NAME_None;
	FName ColorizeControls_SetControlColor_1_Control = NAME_None;
	FName Debug_Transforms_ArrayIterator_1_BlockToRun = NAME_None;
	FName TwistBones_ArrayIterator_BlockToRun = NAME_None;
	FName FindClosestBone_ArrayIterator_BlockToRun = NAME_None;
	FName Create_Bone_Chain_Entry_Optional_Suffix = NAME_None;
	FName TwistBones_BranchNode_BlockToRun = NAME_None;
	FName FKChain_ArrayIterator_BlockToRun = NAME_None;
	FName Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	FName Create_Bone_Chain_DISPATCH_RigDispatch_FromString_Result = NAME_None;
	FName Add_Null_Below_Entry_New_Suffix = NAME_None;
	FName Add_Null_Below_Entry_Replace_Suffix = NAME_None;
	FName Create_Bone_Chain_Concat_1_Concat_1_Result = NAME_None;
	FName Create_Bone_Chain_Concat_Concat_3_Result = NAME_None;
	FName ColorizeControls_Branch_1_BlockToRun = NAME_None;
	FName Create_Bone_Chain_Entry_Name = NAME_None;
	FName HideControls_ArrayIterator_BlockToRun = NAME_None;
	FName DrawItems_ArrayIterator_BlockToRun = NAME_None;
	FName Create_Slope_Rectangle_BranchNode_BlockToRun = NAME_None;
	FName Scale_Module_Controls_SetShapeTransform_Control = NAME_None;
	FName Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Result = NAME_None;
	FName DrawAxis_Branch_BlockToRun = NAME_None;
	FName Piston_Branch_BlockToRun = NAME_None;
	FName Connect_to_Module_Metadata_Entry_Module_Metadata_Name = NAME_None;
	FName Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
	FName Add_Null_Above_Entry_Replace_Suffix = NAME_None;
	FName Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
	FName ComputePoleVector_Branch_BlockToRun = NAME_None;
	FName Connect_to_Module_Metadata_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
	FName DrawSlopeRectangle_BranchNode_BlockToRun = NAME_None;
	FName Create_Bone_Chain_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	FName Create_Bone_Chain_Concat_Concat_Result = NAME_None;
	FName Create_Bone_Chain_Concat_Concat_1_Result = NAME_None;
	FName Create_Bone_Chain_Concat_Concat_2_Result = NAME_None;
	FName Create_Socket_at_Metadata_Entry_Name = NAME_None;
	FName Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_BlockToRun = NAME_None;
	FName Connect_to_Module_Metadata_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	FName Create_Socket_at_Metadata_Entry_Metadata_Name = NAME_None;
	FName Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_BlockToRun = NAME_None;
	FName Connect_to_Module_Metadata_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	FName Create_Socket_at_Metadata_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
	FName Create_Bone_Chain_Concat_1_Concat_2_Result = NAME_None;
	FName FindClosestBone_Branch_BlockToRun = NAME_None;
	FName Add_Null_Below_Replace_Name = NAME_None;
	FName Add_Null_Below_Replace_Result = NAME_None;
	FName GetLengthOfChain_Branch_BlockToRun = NAME_None;
	FName Add_Null_Below_Concat_Result = NAME_None;
	FName GetLengthOfChain_ArrayIterator_BlockToRun = NAME_None;
	FName ColorizeControls_Branch_2_BlockToRun = NAME_None;
	FName DrawItems_Branch_BlockToRun = NAME_None;
	FName Create_Bone_Chain_Concat_1_Concat_Result = NAME_None;
	FTransformFilter FKChain_ParentConstraint_Filter__IO;
	double Axis_to_Bool_Greater_2_A = 0.0;
	double Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_Result = 0.0;
	double Local_Chain_Dynamics_v02_Interpolate_2_T = 0.0;
	double Local_Chain_Dynamics_Entry_Blend_End = 0.0;
	double Local_Chain_Dynamics_Entry_Blend_Twist = 0.0;
	double Local_Chain_Dynamics_v02_Aim_Spring_Multiply_1_1_Result = 0.0;
	double Scale_Module_Controls_Entry_Global_Scale = 0.0;
	double Local_Chain_Dynamics_v02_At_2_Element = 0.0;
	double Local_Chain_Dynamics_v02_Entry_Blend_Twist = 0.0;
	double Local_Chain_Dynamics_v02_Entry_Blend_End = 0.0;
	double Local_Chain_Dynamics_v02_Entry_Blend_Start = 0.0;
	double Local_Chain_Dynamics_v02_Entry_Damping = 0.0;
	double Local_Chain_Dynamics_v02_Entry_Strength = 0.0;
	double Axis_to_Bool_Greater_A = 0.0;
	double Axis_to_Bool_Greater_1_A = 0.0;
	double Local_Chain_Dynamics_v02_Interpolate_2_Result = 0.0;
	double Local_Chain_Dynamics_Entry_Strength = 0.0;
	double Local_Chain_Dynamics_Entry_Damping = 0.0;
	double Scale_Module_Controls_Entry_Local_Scale = 0.0;
	double Local_Chain_Dynamics_Entry_Blend_Start = 0.0;
	double Color_Module_Controls_Greater_2_A = 0.0;
	double DrawSlopeRectangle_Entry_Hit_Radius = 0.0;
	double Local_Chain_Dynamics_Interpolate_2_Result = 0.0;
	double Color_Module_Controls_Greater_A = 0.0;
	double Color_Module_Controls_Greater_1_A = 0.0;
	double Create_Slope_Rectangle_Entry_Hit_Radius = 0.0;
	double Local_Chain_Dynamics_Aim_Spring_Multiply_1_1_B = 0.0;
	double Local_Chain_Dynamics_Interpolate_2_T = 0.0;
	float Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio = 0.f;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Count = 0;
	int32 GetLengthOfChain_57_MathIntSub_1_Result = 0;
	float LocalVariable__FindClosestBone_closestDistanceSoFar = 0.f;
	int32 FindClosestBone_ArrayIterator_Count = 0;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Index = 0;
	int32 Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_ArrayIterator_4_Index = 0;
	float ReparentControls_ArrayIterator_3_1_Ratio = 0.f;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Index = 0;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Count = 0;
	float Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Ratio = 0.f;
	int32 FindClosestBone_ArrayIterator_Index = 0;
	float DrawSlopeRectangle_MathVectorScale_1_Factor = 0.f;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Index = 0;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Count = 0;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Count = 0;
	float Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Ratio = 0.f;
	float Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_ArrayIterator_4_Ratio = 0.f;
	int32 Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_ArrayIterator_4_Count = 0;
	int32 GetLengthOfChain_57_ArrayIterator_Index = 0;
	int32 ReparentControls_ArrayIterator_3_1_Count = 0;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Index = 0;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Count = 0;
	float Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_Ratio = 0.f;
	float Project_Controls_to_New_Parent_ArrayIterator_7_Ratio = 0.f;
	int32 Project_Controls_to_New_Parent_ArrayIterator_7_Count = 0;
	int32 Project_Controls_to_New_Parent_ArrayIterator_7_Index = 0;
	int32 GetLengthOfChain_57_ArrayIterator_Count = 0;
	float GetLengthOfChain_57_Return_Length = 0.f;
	float GetLengthOfChain_57_ArrayIterator_Ratio = 0.f;
	int32 GetLengthOfChain_57_MathIntSub_Result = 0;
	int32 LocalVariable__GetLengthOfChain_57_numBones = 0;
	float LocalVariable__GetLengthOfChain_57_currentDistance = 0.f;
	float Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Ratio = 0.f;
	float FindClosestBone_ArrayIterator_Ratio = 0.f;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	int32 Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Count = 0;
	int32 Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Index = 0;
	float DrawSlopeRectangle_Entry_Rectangle_Thickness = 0.f;
	float DrawSlopeRectangle_Entry_Rectangle_Size = 0.f;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Index = 0;
	float Local_Chain_Dynamics_Aim_Spring_Interpolate_3_1_1_T = 0.f;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Index = 0;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Count = 0;
	float Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio = 0.f;
	int32 Orient_Bones_Subtract_Result = 0;
	float FindClosestBone_MathVectorDistance_Result = 0.f;
	float Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio = 0.f;
	float TwistBones_MathFloatAdd_Result = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count = 0;
	float TwistBones_MathIntToFloat_1_Result = 0.f;
	int32 Orient_Bones_Add_Result = 0;
	int32 Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	int32 TwistBones_ArrayGetNum_Num = 0;
	int32 Clamp_Array_Entry_Max = 0;
	int32 GetTransforms_ArrayAdd_2_Index = 0;
	float Debug_Items_Entry_Scale = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count = 0;
	float GetLengthOfChain_57_MathIntToFloat_Result = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio = 0.f;
	float ComputePoleVector_MathVectorDot_Result = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index = 0;
	float Add_Jiggle_Entry_Strength = 0.f;
	int32 Debug_Transforms_ArrayIterator_1_Count = 0;
	int32 Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Subtract_1_1_Result = 0;
	float ComputePoleVector_Entry_OffsetFactor = 0.f;
	float HideControls_ArrayIterator_Ratio = 0.f;
	int32 GetTransforms_ArrayIterator_3_Index = 0;
	float DrawAxis_Entry_Scale = 0.f;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Count = 0;
	int32 ColorizeControls_ArrayIterator_Count = 0;
	int32 GetLengthOfChain_ArrayIterator_Index = 0;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_Subtract_1_Result = 0;
	int32 Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Index = 0;
	int32 Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Count = 0;
	int32 GetTransforms_ArrayAdd_Index = 0;
	float ComputePoleVector_MathVectorLength_Result = 0.f;
	int32 Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Count = 0;
	float Create_Bone_Chain_Entry_Debug_Scale = 0.f;
	int32 Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count = 0;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_CriticalDamping = 0.f;
	int32 ReparentControls_ArrayIterator_3_Count = 0;
	float Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping = 0.f;
	float DrawItems_Entry_Scale = 0.f;
	float IKThreeBone_v2_Entry_Stretch_Maximum_Ratio = 0.f;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Count = 0;
	int32 Debug_Items_ArrayIterator_Count = 0;
	float DrawTransforms_Entry_Scale = 0.f;
	int32 LocalVariable__GetLengthOfChain_numBones = 0;
	int32 GetLengthOfChain_ArrayIterator_Count = 0;
	float Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio = 0.f;
	int32 FKChain_ArrayIterator_Count = 0;
	int32 Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Add_Result = 0;
	float Debug_Transforms_ArrayIterator_1_Ratio = 0.f;
	float TwistBones_If_Result = 0.f;
	float Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Ratio = 0.f;
	float ComputePoleVector_MathFloatDiv_1_Result = 0.f;
	int32 TwistBones_ArrayIterator_Count = 0;
	int32 TwistBones_ArrayIterator_Index = 0;
	float Create_Bone_Chain_Entry_Debug_Thickness = 0.f;
	float TwistBones_MathFloatAdd_1_Result = 0.f;
	int32 HideControls_ArrayIterator_Count = 0;
	int32 Local_Chain_Dynamics_v02_Add_Index = 0;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count = 0;
	int32 Local_Chain_Dynamics_v02_Add_1_Index = 0;
	float FKChain_ArrayIterator_Ratio = 0.f;
	float Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio = 0.f;
	float IKTwoBone_TwoBoneIKSimplePerItem_ItemALength = 0.f;
	float DrawAxis_Entry_Thickness = 0.f;
	float DrawItems_ArrayIterator_Ratio = 0.f;
	float Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio = 0.f;
	int32 DrawItems_ArrayIterator_Index = 0;
	int32 Local_Chain_Dynamics_Get_Next_Global_Transform_Add_1_Result = 0;
	int32 GetTransforms_ArrayAdd_3_Index = 0;
	float Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_1_1_T = 0.f;
	int32 Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index = 0;
	int32 Clamp_Array_ArrayIterator_Count = 0;
	float Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Ratio = 0.f;
	int32 ColorizeControls_ArrayIterator_Index = 0;
	float DrawTransforms_Entry_Thickness = 0.f;
	float TwistBones_MathFloatSub_Result = 0.f;
	int32 Create_Bone_Chain_Subtract_1_1_1_Result = 0;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index = 0;
	int32 LocalVariable__GetLengthOfChain_currentIndex = 0;
	int32 GetLengthOfChain_MathIntSub_1_Result = 0;
	float GetLengthOfChain_ArrayIterator_Ratio = 0.f;
	int32 Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Count = 0;
	float LocalVariable__ColorizeControls_isNegative = 0.f;
	float LocalVariable__ColorizeControls_position = 0.f;
	int32 FKChain_ArrayIterator_Index = 0;
	int32 DrawTransforms_ArrayIterator_1_Count = 0;
	int32 Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result = 0;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	float Local_Chain_Dynamics_v02_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio = 0.f;
	float Debug_Items_Entry_Thickness = 0.f;
	float Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Ratio = 0.f;
	float ChainDynamics_Entry_Strength = 0.f;
	float DrawTransforms_ArrayIterator_1_Ratio = 0.f;
	int32 Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	float IKTwoBone_Entry_Stretch_Start_Ratio = 0.f;
	float ComputePoleVector_MathVectorLength_1_Result = 0.f;
	float ComputePoleVector_MathVectorDot_1_Result = 0.f;
	float ComputePoleVector_MathFloatDiv_Result = 0.f;
	int32 Local_Chain_Dynamics_v02_Get_Next_Global_Transform_Add_1_Result = 0;
	float TwistBones_MathFloatSub_1_Result = 0.f;
	float GetLengthOfChain_57_MathVectorDistance_Result = 0.f;
	float Debug_Item_Entry_Scale = 0.f;
	float Debug_Item_Entry_Thickness = 0.f;
	float Clamp_Array_ArrayIterator_Ratio = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Ratio = 0.f;
	int32 TwistBones_MathIntSub_Result = 0;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Result = 0;
	int32 Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index = 0;
	float TwistBones_MathIntToFloat_2_Result = 0.f;
	float Debug_Transforms_Entry_Scale = 0.f;
	int32 Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Index = 0;
	int32 ReparentControls_ArrayIterator_3_Index = 0;
	int32 Create_Bone_Chain_Add_Index = 0;
	float IKTwoBone_MathVectorDistance_Result = 0.f;
	int32 Local_Chain_Dynamics_v02_Get_Next_Local_Transform_Subtract_1_Result = 0;
	float Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_Strength = 0.f;
	float Local_Chain_Dynamics_v02_Aim_Spring_SpringInterp_1_1_1_CriticalDamping = 0.f;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_CriticalDamping = 0.f;
	int32 Local_Chain_Dynamics_Get_Next_Local_Transform_Add_Result = 0;
	int32 DrawItems_ArrayIterator_Count = 0;
	float IKThreeBone_Entry_Stretch_Maximum_Ratio = 0.f;
	float Create_Slope_Rectangle_Entry_Rectangle_Size = 0.f;
	float Create_Slope_Rectangle_Entry_Rectangle_Thickness = 0.f;
	float GetTransforms_ArrayIterator_3_Ratio = 0.f;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterp_1_1_1_Strength = 0.f;
	float Local_Chain_Dynamics_v02_Aim_Spring_Interpolate_3_1_1_T = 0.f;
	int32 GetTransforms_ArrayAdd_1_Index = 0;
	int32 Clamp_Array_ArrayAdd_Index = 0;
	float ReparentControls_ArrayIterator_3_Ratio = 0.f;
	float DrawItems_Entry_Thickness = 0.f;
	float IKTwoBone_Entry_Line_Thickness = 0.f;
	int32 Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_Index = 0;
	float ColorizeControls_ArrayIterator_Ratio = 0.f;
	float Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Value = 0.f;
	float GetLengthOfChain_57_MathFloatDiv_Result = 0.f;
	int32 Local_Chain_Dynamics_DISPATCH_RigVMDispatch_ArrayIterator_1_2_1_Index = 0;
	int32 Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Index = 0;
	float IKTwoBone_TwoBoneIKSimplePerItem_ItemBLength = 0.f;
	int32 Debug_Items_ArrayIterator_Index = 0;
	float Debug_Items_ArrayIterator_Ratio = 0.f;
	int32 GetLengthOfChain_57_ArrayGetNum_Num = 0;
	int32 Create_Bone_Chain_Add_1_Result = 0;
	float Create_Slope_Rectangle_MathVectorScale_1_Factor = 0.f;
	int32 DrawTransforms_ArrayIterator_1_Index = 0;
	float IKTwoBone_Entry_Stretch_Maximum_Ratio = 0.f;
	float GetLengthOfChain_Return_Length = 0.f;
	float Orient_Bones_DISPATCH_RigVMDispatch_ArrayIterator_1_1_Ratio = 0.f;
	float Add_Jiggle_Entry_Critical_Damping = 0.f;
	int32 GetLengthOfChain_ArrayGetNum_Num = 0;
	int32 HideControls_ArrayIterator_Index = 0;
	float Local_Chain_Dynamics_Aim_Spring_SpringInterpQuaternionV2_2_1_Strength = 0.f;
	int32 GetLengthOfChain_MathIntSub_Result = 0;
	float Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Value = 0.f;
	float IKTwoBone_MathVectorDistance_1_Result = 0.f;
	float ColorizeControls_MathFloatMul_Result = 0.f;
	float Debug_Transforms_Entry_Thickness = 0.f;
	int32 GetTransforms_ArrayIterator_3_Count = 0;
	int32 GetLengthOfChain_MathIntAdd_Result = 0;
	float GetLengthOfChain_57_MathFloatAdd_Result = 0.f;
	float GetLengthOfChain_MathVectorDistance_Result = 0.f;
	float GetLengthOfChain_MathFloatAdd_Result = 0.f;
	int32 Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_ArrayGetNum_Num = 0;
	float TwistBones_MathFloatDiv_1_1_Result = 0.f;
	float TwistBones_ArrayIterator_Ratio = 0.f;
	float ChainDynamics_Entry_Critical_Damping = 0.f;
	int32 Debug_Transforms_ArrayIterator_1_Index = 0;
	int32 GetLengthOfChain_57_MathIntAdd_Result = 0;
	int32 Create_Bone_Chain_DISPATCH_RigVMDispatch_ArrayIterator_2_Count = 0;
	int32 Local_Chain_Dynamics_v02_DISPATCH_RigVMDispatch_ArrayIterator_1_2_Index = 0;
	int32 Local_Chain_Dynamics_Get_Next_Global_Transform_Subtract_1_1_Result = 0;
	int32 Clamp_Array_ArrayIterator_Index = 0;
	int32 ReparentControls_ArrayIterator_3_1_Index = 0;
	FFilterOptionPerAxis FKChain_Entry_Translation_Filter;
	FFilterOptionPerAxis FKChain_Entry_Rotation_Filter;
	FFilterOptionPerAxis TwistBones_Entry_Axis_to_Twist;
	bool Color_Module_Controls_DISPATCH_RigVMDispatch_If_2_Condition = true;
	bool Color_Module_Controls_Less_2_Result = true;
	bool Color_Module_Controls_DISPATCH_RigVMDispatch_If_1_Condition = true;
	bool Add_Null_Below_DISPATCH_RigVMDispatch_If_Condition = true;
	bool HideControls_Entry_Active = true;
	bool Color_Module_Controls_Greater_2_Result = true;
	bool Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_Found = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_3_1_Success = true;
	bool Color_Module_Controls_RigVMFunction_MathBoolOr_1_Result = true;
	bool ColorizeControls_MathBoolOr_Result = true;
	bool ColorizeControls_MathFloatEquals_Result = true;
	bool ColorizeControls_MathFloatIsNearlyZero_Result = true;
	ERigElementType Find_first_in_Hierarchy_Entry_Type_to_Search = (ERigElementType)0;
	bool ColorizeControls_MathFloatLess_Result = true;
	bool Color_Module_Controls_Less_1_Result = true;
	bool Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result = true;
	bool Create_Slope_Rectangle_SphereTraceByObjectTypes_bHit = true;
	bool IKThreeBone_ItemExists_Exists = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_Found = true;
	bool Color_Module_Controls_DISPATCH_RigVMDispatch_If_Condition = true;
	bool Control_Stack_at_Position_Entry_Orient_to_World = true;
	bool Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result = true;
	bool Color_Module_Controls_RigVMFunction_MathBoolNot_Result = true;
	EControlRigVectorKind Create_Bone_Chain_Entry_Kind = (EControlRigVectorKind)0;
	bool Create_Slope_Rectangle_SphereTraceByObjectTypes_1_bHit = true;
	bool ColorizeControls_MathFloatGreater_Result = true;
	bool Color_Module_Controls_Greater_1_Result = true;
	bool Control_Stack_at_Position_Entry_Zero_Controls = true;
	bool Create_Bone_Chain_Entry_Enable_Orient_Bones = true;
	bool Find_first_in_Hierarchy_Entry_Children = true;
	bool TwistBones_If_Condition = true;
	bool Control_Stack_at_Position_Entry_Add_Secondary_Control = true;
	bool Control_Stack_at_Position_Entry_Add_Bottom_Null = true;
	bool GetLengthOfChain_57_Entry_Initial = true;
	bool Create_Socket_at_Metadata_Return_Found = true;
	bool GetLengthOfChain_57_MathIntEquals_Result = true;
	bool Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result = true;
	bool Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result = true;
	bool DrawItems_Entry_Active = true;
	bool Control_Stack_at_Position_Entry_Add_Null = true;
	bool Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition = true;
	ERigVMTransformSpace Create_Socket_at_Metadata_Entry_Space = (ERigVMTransformSpace)0;
	bool IKThreeBone_v2_Entry_Enable_Stretch = true;
	bool Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result = true;
	bool Create_Socket_at_Metadata_Get_Module_Metadata_Found = true;
	bool LocalVariable__Find_first_in_Hierarchy_found = true;
	bool AimAt_Entry_Debug_Draw = true;
	bool Get_BBox_of_Skeleton_Entry_Use_Max_Box_Size = true;
	bool LocalVariable__Find_first_in_Hierarchy_bad_name = true;
	bool Color_Module_Controls_RigVMFunction_MathBoolOr_Result = true;
	bool IKTwoBone_Entry_Enable_Stretch = true;
	bool Local_Chain_Dynamics_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result = true;
	bool SnapTransform_Entry_Active = true;
	bool SnapTransform_Entry_Initial = true;
	bool IKThreeBone_Entry_Enable_Stretch = true;
	bool Color_Module_Controls_Entry_Override = true;
	bool Debug_Items_Entry_Active = true;
	bool Local_Chain_Dynamics_Entry_Draw_Debug = true;
	bool Orient_Bones_DISPATCH_RigDispatch_SetMetadata_Success = true;
	bool Axis_to_Bool_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result = true;
	bool Axis_to_Bool_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result = true;
	bool Axis_to_Bool_Less_2_Result = true;
	bool Create_Bone_Chain_EndsWith_Result = true;
	bool Axis_to_Bool_Greater_2_Result = true;
	bool Axis_to_Bool_Less_1_Result = true;
	bool Axis_to_Bool_Greater_1_Result = true;
	bool Create_Bone_Chain_DISPATCH_RigVMDispatch_If_Condition = true;
	bool Axis_to_Bool_Less_Result = true;
	bool DrawTransforms_Entry_Active = true;
	ERigUnitDebugTransformMode DrawTransforms_Entry_Mode = (ERigUnitDebugTransformMode)0;
	bool TwistBones_MathIntEquals_Result = true;
	bool Project_Controls_to_New_Parent_ItemExists_Exists = true;
	bool Add_Jiggle_Entry_Verbose = true;
	bool GetLengthOfChain_Entry_Initial = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_SetMetadata_Success = true;
	EControlRigVectorKind Orient_Bones_Entry_Kind = (EControlRigVectorKind)0;
	bool Orient_Bones_Entry_Debug = true;
	bool Axis_to_Bool_Greater_Result = true;
	bool Debug_Item_Entry_Active = true;
	bool Color_Module_Controls_Less_Result = true;
	bool DrawSlopeRectangle_SphereTraceByObjectTypes_bHit = true;
	bool GetLengthOfChain_MathIntEquals_Result = true;
	bool Color_Module_Controls_If_2_Result = true;
	bool GetLengthOfChain_MathBoolNot_Result = true;
	bool FindClosestBone_Entry_Initial = true;
	bool Color_Module_Controls_Greater_Result = true;
	bool Control_Stack_at_Item_DISPATCH_RigDispatch_SetMetadata_1_1_1_Success = true;
	bool Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result = true;
	bool Control_Stack_at_Item_If_Condition = true;
	bool ColorizeControls_Entry_Negative = true;
	bool Debug_Transforms_Entry_Active = true;
	ERigMetaDataNameSpace Connect_to_Module_Metadata_Entry_Module_Metadata_NameSpace = (ERigMetaDataNameSpace)0;
	bool Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Success = true;
	bool Find_first_in_Hierarchy_Contains_2_Result = true;
	bool DrawSlopeRectangle_Entry_DrawHitPoints = true;
	bool Control_Stack_at_Item_DISPATCH_RigDispatch_CoreNotEquals_Result = true;
	bool Add_Null_Below_Entry_Use_Transform = true;
	bool ReparentControls_Entry_IKFK = true;
	bool ColorizeControls_Entry_Z_Plane = true;
	ERigUnitDebugTransformMode Debug_Transforms_Entry_Mode = (ERigUnitDebugTransformMode)0;
	bool Color_Module_Controls_Get_Module_Metadata_4_1_Found = true;
	bool ColorizeControls_Entry_Y_Plane = true;
	bool DrawSlopeRectangle_SphereTraceByObjectTypes_1_bHit = true;
	bool ColorizeControls_Entry_X_Plane = true;
	bool Axis_to_Bool_Return_Is_Negative = true;
	bool Find_first_in_Hierarchy_Contains_1_Result = true;
	bool Project_Controls_to_New_Parent_DISPATCH_RigDispatch_GetMetadata_5_Found = true;
	bool Color_Module_Controls_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result = true;
	bool Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result = true;
	bool Piston_Entry_Debug_Draw = true;
	bool GetLengthOfChain_57_MathBoolNot_Result = true;
	bool Axis_to_Bool_Return_Z = true;
	bool Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_CoreEquals_Result = true;
	bool Local_Chain_Dynamics_v02_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition = true;
	bool Axis_to_Bool_Return_Y = true;
	bool Axis_to_Bool_Return_X = true;
	bool Control_Stack_at_Position_Entry_Tag_Controls = true;
	bool Piston_Entry_Maintain_Offset = true;
	bool Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_CoreEquals_Result = true;
	bool Local_Chain_Dynamics_v02_Entry_Draw_Debug = true;
	bool DrawAxis_Entry_Active = true;
	bool Control_Stack_at_Item_Entry_Tag_Controls = true;
	bool Control_Stack_at_Item_Entry_Orient_to_World = true;
	bool Connect_to_Module_Metadata_DISPATCH_RigDispatch_GetModuleMetadata_Found = true;
	bool Control_Stack_at_Item_Entry_Zero_Controls = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_1_Found = true;
	bool Local_Chain_Dynamics_Get_Next_Local_Transform_DISPATCH_RigVMDispatch_If_Condition = true;
	bool Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found = true;
	bool Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_CoreEquals_2_Result = true;
	bool Local_Chain_Dynamics_v02_Get_Next_Global_Transform_DISPATCH_RigVMDispatch_If_1_Condition = true;
	bool Create_Bone_Chain_DISPATCH_RigVMDispatch_CoreEquals_1_1_1_Result = true;
	bool Control_Stack_at_Item_Entry_Add_Secondary_Control = true;
	bool FindClosestBone_MathFloatLessEqual_Result = true;
	bool Create_Slope_Rectangle_Entry_DrawHitPoints = true;
	bool Control_Stack_at_Item_Entry_Add_Bottom_Null = true;
	bool Create_Bone_Chain_DISPATCH_RigVMDispatch_If_2_1_1_Condition = true;
	bool Create_Bone_Chain_Entry_Debug = true;
	bool Orient_Bones_DISPATCH_RigDispatch_GetMetadata_Found = true;
	bool Project_Controls_to_New_Parent_DISPATCH_RigDispatch_GetMetadata_5_1_Found = true;
	bool Control_Stack_at_Item_Entry_Add_Null = true;
	bool MirrorControl_Entry_Initial = true;
	bool TwistBones_Entry_Debug = true;
	bool Connect_to_Module_Metadata_DISPATCH_RigVMDispatch_CoreEquals_2_Result = true;
	bool ComputePoleVector_Entry_Initial = true;
	bool ComputePoleVector_Entry_Draw_Transform = true;
	bool Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Success = true;
	bool Clamp_Array_LessEqual_Result = true;
	bool Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Success = true;
	bool Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result = true;
	bool AimAt_Entry_Active = true;
	bool IKTwoBone_Entry_debug = true;
	bool Control_Stack_at_Position_If_1_Condition = true;
	bool Get_BBox_of_Skeleton_If_Condition = true;
	bool Find_first_in_Hierarchy_Contains_Result = true;
	bool Connect_to_Module_Metadata_Return_Found = true;
	bool MirrorControl_Entry_Propagate_to_Children = true;
	bool Color_Module_Controls_RigVMFunction_MathBoolOr_2_Result = true;
	bool Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_1_Result = true;
	bool Orient_Bones_DISPATCH_RigVMDispatch_If_Condition = true;
	bool Orient_Bones_DISPATCH_RigVMDispatch_CoreEquals_Result = true;
	bool Local_Chain_Dynamics_DISPATCH_RigDispatch_GetMetadata_2_1_Found = true;
	bool IKThreeBone_v2_ItemExists_Exists = true;
	bool Color_Module_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_Found = true;
	bool SnapTransform_Entry_Propagate_to_Children = true;
	ERigVMTransformSpace SnapTransform_Entry_Space = (ERigVMTransformSpace)0;
	// Extracted callable work memory for IKTwoBone_614de3b2_04c66c22 (callsite at instruction 419).
	FRigUnit_IKTwoBone_614de3b2_04c66c22_Work IKTwoBone_614de3b2_04c66c22_Work_419;
	// Extracted callable work memory for Add_Null_Above_04af4da2_bbcd5bb5 (callsite at instruction 551).
	FRigUnit_Add_Null_Above_04af4da2_bbcd5bb5_Work Add_Null_Above_04af4da2_bbcd5bb5_Work_551;
	// Extracted callable work memory for Control_Stack_at_Position_c073e5b5_d7bcefe2 (callsite at instruction 591).
	FRigUnit_Control_Stack_at_Position_c073e5b5_d7bcefe2_Work Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_591;
	// Extracted callable work memory for ColorizeControls_72aa1e0e_9479917d (callsite at instruction 929).
	FRigUnit_ColorizeControls_72aa1e0e_9479917d_Work ColorizeControls_72aa1e0e_9479917d_Work_929;
	// Extracted callable work memory for Orient_Bones_38a0dbcb_d70e04fd (callsite at instruction 1042).
	FRigUnit_Orient_Bones_38a0dbcb_d70e04fd_Work Orient_Bones_38a0dbcb_d70e04fd_Work_1042;
	// Extracted callable work memory for IKTwoBone_614de3b2_04c66c22 (callsite at instruction 1163).
	FRigUnit_IKTwoBone_614de3b2_04c66c22_Work IKTwoBone_614de3b2_04c66c22_Work_1163;

	virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

USTRUCT()
struct FStandardFunctionLibraryVM_DispatchProperties
{
	GENERATED_BODY()
 
	FStandardFunctionLibraryVM_DispatchProperties() = default;
 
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

USTRUCT()
struct FStandardFunctionLibraryVM_LazyProperties
{
	GENERATED_BODY()
 
	FStandardFunctionLibraryVM_LazyProperties() = default;
 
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

UCLASS()
class UStandardFunctionLibraryVM final : public URigVMNativized
{
	GENERATED_BODY()
public:

	typedef FStandardFunctionLibraryVM_LiteralMemory FLiteral;
	typedef FStandardFunctionLibraryVM_WorkMemory FWork;
	typedef FStandardFunctionLibraryVM_DispatchProperties FDispatchProperties;
	typedef FStandardFunctionLibraryVM_LazyProperties FLazyProperties;

	UE_API UStandardFunctionLibraryVM();
	UE_API virtual ~UStandardFunctionLibraryVM() override;
 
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
		static inline FLazyName True = FLazyName(TEXT("True"));
		static inline FLazyName False = FLazyName(TEXT("False"));
		static inline FLazyName Completed = FLazyName(TEXT("Completed"));
		static inline FLazyName ExecuteContext = FLazyName(TEXT("ExecuteContext"));
		static inline FLazyName RunInstructions = FLazyName(TEXT("RunInstructions"));
 	};
 
	bool Invoke_RigVMDispatch_ArrayIterator_000(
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

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Index));
		static const FProperty* Count_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Count));
		static const FProperty* Ratio_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_Ratio));
		static const FProperty* BlockToRun_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_000_BlockToRun));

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
 
	bool Invoke_RigVMDispatch_ArrayGetAtIndex_003(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const int32& Index,
		const FRigElementKey& Element
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FRigElementKey>,Index:int32,Element:FRigElementKey' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Array));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Index));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_003_Element));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayDifference_006(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const TArray<FRigElementKey>& Other,
		const TArray<FRigElementKey>& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayDifference::Array:TArray<FRigElementKey>,Other:TArray<FRigElementKey>,Result:TArray<FRigElementKey>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayDifference::Array:TArray<FRigElementKey>,Other:TArray<FRigElementKey>,Result:TArray<FRigElementKey>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayDifference_006_Array));
		static const FProperty* Other_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayDifference_006_Other));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayDifference_006_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Other, Other_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_CoreEquals_007(
		FContext& Context,
		const float& A,
		const float& B,
		const bool& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:float,B:float,Result:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:float,B:float,Result:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* A_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_007_A));
		static const FProperty* B_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_007_B));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_007_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&A, A_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&B, B_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_CoreEquals_008(
		FContext& Context,
		const int32& A,
		const int32& B,
		const bool& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:int32,B:int32,Result:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* A_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_A));
		static const FProperty* B_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_B));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_008_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&A, A_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&B, B_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_010(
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

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_010_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_010_Result));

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
 
	bool Invoke_RigVMDispatch_ArrayGetNum_018(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const int32& Num
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetNum::Array:TArray<FRigElementKey>,Num:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Array));
		static const FProperty* Num_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetNum_018_Num));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Num, Num_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayReset_019(
		FContext& Context,
		const TArray<FTransform>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FTransform>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_019_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayReset_020(
		FContext& Context,
		const TArray<FVector>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FVector>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_020_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayReset_021(
		FContext& Context,
		const TArray<FQuat>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FQuat>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_021_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_024(
		FContext& Context,
		const TArray<FTransform>& Array,
		const FTransform& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FTransform>,Element:FTransform,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_024_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_025(
		FContext& Context,
		const TArray<FQuat>& Array,
		const FQuat& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FQuat>,Element:FQuat,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_025_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_025_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_025_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_026(
		FContext& Context,
		const TArray<FVector>& Array,
		const FVector& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FVector>,Element:FVector,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_026_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayIterator_001(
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

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Index));
		static const FProperty* Count_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Count));
		static const FProperty* Ratio_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_Ratio));
		static const FProperty* BlockToRun_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_001_BlockToRun));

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
 
	bool Invoke_RigVMDispatch_ArrayAdd_027(
		FContext& Context,
		const TArray<FRigElementKey>& Array,
		const FRigElementKey& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<FRigElementKey>,Element:FRigElementKey,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_027_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_027_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_027_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigDispatch_SetMetadata_029(
		FContext& Context,
		const FRigElementKey& Item,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		TArray<FCachedRigElement>& Cache,
		const FRigElementKey& Value,
		const bool& Success
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FRigElementKey,Success:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FRigElementKey,Success:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Item_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_029_Item));
		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_029_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_029_NameSpace));
		static const FProperty* Cache_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_029_Cache));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_029_Value));
		static const FProperty* Success_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_029_Success));

		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Item, Item_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Cache, Cache_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Success, Success_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_011(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<FRigElementKey>& True,
		const TRigVMNativizedLazyValue<FRigElementKey>& False,
		const FRigElementKey& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FRigElementKey,False:FRigElementKey,Result:FRigElementKey"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FRigElementKey,False:FRigElementKey,Result:FRigElementKey' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_011_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_011_Result));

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
 
	bool Invoke_RigVMDispatch_CoreNotEquals_032(
		FContext& Context,
		const FName& A,
		const FName& B,
		const bool& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_CoreNotEquals::A:FName,B:FName,Result:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreNotEquals::A:FName,B:FName,Result:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* A_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreNotEquals_032_A));
		static const FProperty* B_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreNotEquals_032_B));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreNotEquals_032_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&A, A_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&B, B_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_012(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<FName>& True,
		const TRigVMNativizedLazyValue<FName>& False,
		const FName& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FName,False:FName,Result:FName"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FName,False:FName,Result:FName' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_012_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_012_Result));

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
 
	bool Invoke_RigVMDispatch_If_013(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<FTransform>& True,
		const TRigVMNativizedLazyValue<FTransform>& False,
		const FTransform& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FTransform,False:FTransform,Result:FTransform"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FTransform,False:FTransform,Result:FTransform' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_013_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_013_Result));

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
 
	bool Invoke_RigDispatch_SetMetadata_030(
		FContext& Context,
		const FRigElementKey& Item,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		TArray<FCachedRigElement>& Cache,
		const FTransform& Value,
		const bool& Success
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FTransform,Success:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:FTransform,Success:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Item_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_030_Item));
		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_030_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_030_NameSpace));
		static const FProperty* Cache_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_030_Cache));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_030_Value));
		static const FProperty* Success_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_030_Success));

		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Item, Item_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Cache, Cache_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Success, Success_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigDispatch_GetMetadata_033(
		FContext& Context,
		const FRigElementKey& Item,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		TArray<FCachedRigElement>& Cache,
		const FTransform& Default,
		const FTransform& Value,
		const bool& Found
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FTransform,Value:FTransform,Found:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FTransform,Value:FTransform,Found:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Item_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_Item));
		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_NameSpace));
		static const FProperty* Cache_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_Cache));
		static const FProperty* Default_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_Default));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_Value));
		static const FProperty* Found_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_033_Found));

		TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Item, Item_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Cache, Cache_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Default, Default_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Found, Found_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigDispatch_SetMetadata_031(
		FContext& Context,
		const FRigElementKey& Item,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		TArray<FCachedRigElement>& Cache,
		const float& Value,
		const bool& Success
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:float,Success:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_SetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Value:float,Success:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Item_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_031_Item));
		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_031_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_031_NameSpace));
		static const FProperty* Cache_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_031_Cache));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_031_Value));
		static const FProperty* Success_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_SetMetadata_031_Success));

		TArray<FRigVMMemoryHandle, TInlineAllocator<6>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Item, Item_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Cache, Cache_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Success, Success_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_014(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<int32>& True,
		const TRigVMNativizedLazyValue<int32>& False,
		const int32& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:int32,False:int32,Result:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:int32,False:int32,Result:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_014_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_014_Result));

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
 
	bool Invoke_RigDispatch_GetMetadata_034(
		FContext& Context,
		const FRigElementKey& Item,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		TArray<FCachedRigElement>& Cache,
		const float& Default,
		const float& Value,
		const bool& Found
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:float,Value:float,Found:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:float,Value:float,Found:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Item_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_Item));
		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_NameSpace));
		static const FProperty* Cache_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_Cache));
		static const FProperty* Default_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_Default));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_Value));
		static const FProperty* Found_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_034_Found));

		TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Item, Item_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Cache, Cache_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Default, Default_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Found, Found_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigDispatch_GetMetadata_035(
		FContext& Context,
		const FRigElementKey& Item,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		TArray<FCachedRigElement>& Cache,
		const FRigElementKey& Default,
		const FRigElementKey& Value,
		const bool& Found
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FRigElementKey,Value:FRigElementKey,Found:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetMetadata::Item:FRigElementKey,Name:FName,NameSpace:ERigMetaDataNameSpace,Cache:FCachedRigElement,Default:FRigElementKey,Value:FRigElementKey,Found:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Item_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_Item));
		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_NameSpace));
		static const FProperty* Cache_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_Cache));
		static const FProperty* Default_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_Default));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_Value));
		static const FProperty* Found_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetMetadata_035_Found));

		TArray<FRigVMMemoryHandle, TInlineAllocator<7>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Item, Item_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Cache, Cache_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Default, Default_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Found, Found_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayIterator_002(
		FContext& Context,
		const TArray<FName>& Array,
		const FName& Element,
		const int32& Index,
		const int32& Count,
		const float& Ratio,
		const FName& BlockToRun
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayIterator::Array:TArray<FName>,Element:FName,Index:int32,Count:int32,Ratio:float,BlockToRun:FName' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Index));
		static const FProperty* Count_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Count));
		static const FProperty* Ratio_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_Ratio));
		static const FProperty* BlockToRun_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayIterator_002_BlockToRun));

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
 
	bool Invoke_RigVMDispatch_CoreEquals_009(
		FContext& Context,
		const FRigElementKey& A,
		const FRigElementKey& B,
		const bool& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_CoreEquals::A:FRigElementKey,B:FRigElementKey,Result:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_CoreEquals::A:FRigElementKey,B:FRigElementKey,Result:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* A_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_009_A));
		static const FProperty* B_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_009_B));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_CoreEquals_009_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&A, A_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&B, B_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigDispatch_GetModuleMetadata_036(
		FContext& Context,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		const FRigElementKey& Default,
		const FRigElementKey& Value,
		const bool& Found
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FRigElementKey,Value:FRigElementKey,Found:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FRigElementKey,Value:FRigElementKey,Found:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_036_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_036_NameSpace));
		static const FProperty* Default_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_036_Default));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_036_Value));
		static const FProperty* Found_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_036_Found));

		TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Default, Default_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Found, Found_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_015(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<bool>& True,
		const TRigVMNativizedLazyValue<bool>& False,
		const bool& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:bool,False:bool,Result:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:bool,False:bool,Result:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_015_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_015_Result));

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
 
	bool Invoke_RigDispatch_GetModuleMetadata_037(
		FContext& Context,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		const FLinearColor& Default,
		const FLinearColor& Value,
		const bool& Found
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FLinearColor,Value:FLinearColor,Found:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_NameSpace));
		static const FProperty* Default_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Default));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Value));
		static const FProperty* Found_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_037_Found));

		TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Default, Default_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Found, Found_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_016(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<FLinearColor>& True,
		const TRigVMNativizedLazyValue<FLinearColor>& False,
		const FLinearColor& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FLinearColor,False:FLinearColor,Result:FLinearColor' not found or invalid"))) return false;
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
 
	bool Invoke_RigDispatch_GetModuleMetadata_038(
		FContext& Context,
		const FName& Name,
		const ERigMetaDataNameSpace& NameSpace,
		const FVector& Default,
		const FVector& Value,
		const bool& Found
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FVector,Value:FVector,Found:bool"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_GetModuleMetadata::Name:FName,NameSpace:ERigMetaDataNameSpace,Default:FVector,Value:FVector,Found:bool' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Name_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Name));
		static const FProperty* NameSpace_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_NameSpace));
		static const FProperty* Default_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Default));
		static const FProperty* Value_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Value));
		static const FProperty* Found_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_GetModuleMetadata_038_Found));

		TArray<FRigVMMemoryHandle, TInlineAllocator<5>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Name, Name_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&NameSpace, NameSpace_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Default, Default_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Value, Value_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Found, Found_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_If_017(
		FContext& Context,
		const bool& Condition,
		const TRigVMNativizedLazyValue<FVector>& True,
		const TRigVMNativizedLazyValue<FVector>& False,
		const FVector& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_If::Condition:bool,True:FVector,False:FVector,Result:FVector"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_If::Condition:bool,True:FVector,False:FVector,Result:FVector' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Condition_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_017_Condition));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_If_017_Result));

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
 
	bool Invoke_RigVMDispatch_ArrayReset_022(
		FContext& Context,
		const TArray<FRigElementKey>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FRigElementKey>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<FRigElementKey>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_022_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigDispatch_FromString_039(
		FContext& Context,
		const FString& String,
		const FName& Result
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigDispatch_FromString::String:FString,Result:FName"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigDispatch_FromString::String:FString,Result:FName' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* String_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_FromString_039_String));
		static const FProperty* Result_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigDispatch_FromString_039_Result));

		TArray<FRigVMMemoryHandle, TInlineAllocator<2>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&String, String_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Result, Result_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayReset_023(
		FContext& Context,
		const TArray<double>& Array
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<double>"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayReset::Array:TArray<double>' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayReset_023_Array));

		TArray<FRigVMMemoryHandle, TInlineAllocator<1>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayGetAtIndex_004(
		FContext& Context,
		const TArray<FTransform>& Array,
		const int32& Index,
		const FTransform& Element
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FTransform>,Index:int32,Element:FTransform"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<FTransform>,Index:int32,Element:FTransform' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Array));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Index));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_004_Element));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayAdd_028(
		FContext& Context,
		const TArray<double>& Array,
		const double& Element,
		const int32& Index
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<double>,Element:double,Index:int32"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayAdd::Array:TArray<double>,Element:double,Index:int32' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_028_Array));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_028_Element));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayAdd_028_Index));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
	bool Invoke_RigVMDispatch_ArrayGetAtIndex_005(
		FContext& Context,
		const TArray<double>& Array,
		const int32& Index,
		const double& Element
	) const {
		static const FName DispatchName(TEXT("DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<double>,Index:int32,Element:double"));
		const FRigVMFunction* Function = Context.ExecuteContext.FindDispatchFunction(DispatchName);
		if (!ensureMsgf(Function && Function->Factory && Function->FunctionPtr, TEXT("Dispatch function 'DISPATCH_RigVMDispatch_ArrayGetAtIndex::Array:TArray<double>,Index:int32,Element:double' not found or invalid"))) return false;
		const FRigVMDispatchFactory* Factory = Function->Factory;

		static const FProperty* Array_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_005_Array));
		static const FProperty* Index_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_005_Index));
		static const FProperty* Element_Property = FDispatchProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FDispatchProperties, Invoke_RigVMDispatch_ArrayGetAtIndex_005_Element));

		TArray<FRigVMMemoryHandle, TInlineAllocator<3>> MemoryHandles;
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Array, Array_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Index, Index_Property, nullptr));
		MemoryHandles.Add(FRigVMMemoryHandle((uint8*)&Element, Element_Property, nullptr));
		FRigVMPredicateBranchArray Predicates;
		TGuardValue<const FRigVMDispatchFactory*> FactoryGuard(Context.ExecuteContext.Factory, Factory);
		(*Function->FunctionPtr)(Context.ExecuteContext, MemoryHandles, Predicates);
		return true;
	}
 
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
 

 
	UE_API ERigVMExecuteResult ExecuteEntry_Forwards_Solve(FContext& Context);
	UE_API ERigVMExecuteResult InvokeEntryByName(FContext& Context, const FName& InEntryName);
};
 
#undef UE_API
