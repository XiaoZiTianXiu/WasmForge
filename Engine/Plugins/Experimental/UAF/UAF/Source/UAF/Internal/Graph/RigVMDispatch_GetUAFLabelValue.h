// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMDispatchFactory.h"
#include "AnimNextExecuteContext.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"

#include "RigVMDispatch_GetUAFLabelValue.generated.h"

struct FAnimNextGraphLODPose;
class UAbstractSkeletonLabelBinding;

#define UE_API UAF_API

/**
 * Abstract base for the "Get UAF Label Value" node family. Reads a UAF abstract-skeleton label off the provided input bundle and
 * outputs the resolved value. 
 *
 * One concrete variant exists per FUAFLabelBinding subclass.
 */
USTRUCT(meta=(Abstract))
struct FRigVMDispatch_GetUAFLabelValue : public FRigVMDispatchFactory
{
	GENERATED_BODY()

	UE_API FRigVMDispatch_GetUAFLabelValue();

	static inline const FLazyName ExecuteContextName = FLazyName("ExecuteContext");
	static inline const FLazyName BindingName = FLazyName("Binding");
	static inline const FLazyName InputBundleName = FLazyName("InputBundle");
	static inline const FLazyName ValueName = FLazyName("Value");

	// Maps a label's attribute-type UScriptStruct to the RigVM output pin CPP type. INDEX_NONE if unsupported.
	static UE_API TRigVMTypeIndex GetValueTypeIndexForAttributeType(const UScriptStruct* InAttributeType, FRigVMRegistryHandle& InRegistry);

protected:
	// The concrete FUAFLabelBinding subclass this variant accepts, drives the Binding input pin type.
	UE_API virtual UScriptStruct* GetBindingStruct() const;

	// The animation-attribute UScriptStruct this variant resolves to (the binding's FAttributeType). Drives the Value output pin type.
	UE_API virtual const UScriptStruct* GetAttributeType() const;

	// Per-Execute inputs shared by every variant: the label binding, the pose to read (+ its label binding), and the output address to write.
	struct FLabelReadContext
	{
		const FUAFLabelBinding* Binding = nullptr;
		const FAnimNextGraphLODPose* Pose = nullptr;
		const UAbstractSkeletonLabelBinding* SkeletonLabelBinding = nullptr;
		uint8* ValueAddress = nullptr;
	};

	// Read the operands and resolve the pose from the InputBundle. False (and raises) if there's no pose or no output.
	static UE_API bool ResolveLabelContext(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FLabelReadContext& OutContext);

	// Resolve the label's pose attribute name (curve / animation-attribute key). False (and raises) if unbound.
	static UE_API bool ResolveAttributeName(const FLabelReadContext& InContext, FName& OutAttributeName);

	// Per-output-type dispatch functions, each selected by a variant's GetDispatchFunctionImpl so the output type matches.
	static UE_API void ExecuteBoneTransform(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches);
	static UE_API void ExecuteTransform(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches);
	static UE_API void ExecuteFloat(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches);
	static UE_API void ExecuteVector(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches);
	static UE_API void ExecuteQuaternion(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches);
	static UE_API void ExecuteInteger(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches);

	// FRigVMDispatchFactory interface
	virtual UScriptStruct* GetExecuteContextStruct() const override { return FAnimNextExecuteContext::StaticStruct(); }
	UE_API virtual FName GetArgumentNameForOperandIndex(int32 InOperandIndex, int32 InTotalOperands, FRigVMRegistryHandle& InRegistry) const override;
	UE_API virtual const TArray<FRigVMTemplateArgumentInfo>& GetArgumentInfos(FRigVMRegistryHandle& InRegistry) const override;
	UE_API virtual TArray<FRigVMExecuteArgument>& GetExecuteArguments_Impl(const FRigVMDispatchContext& InContext) const override;
	UE_API virtual FRigVMTemplateTypeMap OnNewArgumentType(const FName& InArgumentName, TRigVMTypeIndex InTypeIndex, FRigVMRegistryHandle& InRegistry) const override;
	virtual bool IsSingleton() const override { return true; }

	// Resolves the fixed Value output pin type from this variant's GetAttributeType().
	UE_API TRigVMTypeIndex GetValueTypeIndex(FRigVMRegistryHandle& InRegistry) const;
};


USTRUCT(meta=(DisplayName="Get UAF Bone Transform Label Value", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Label,Bone,Transform,AbstractSkeleton"))
struct FRigVMDispatch_GetUAFBoneTransformLabelValue : public FRigVMDispatch_GetUAFLabelValue
{
	GENERATED_BODY()

	FRigVMDispatch_GetUAFBoneTransformLabelValue()
	{
		FactoryScriptStruct = StaticStruct();
	}

protected:
	virtual UScriptStruct* GetBindingStruct() const override { return FUAFBoneTransformLabelBinding::StaticStruct(); }
	virtual const UScriptStruct* GetAttributeType() const override { return FUAFBoneTransformLabelBinding::FAttributeType::StaticStruct(); }
	virtual FRigVMFunctionPtr GetDispatchFunctionImpl(const FRigVMTemplateTypeMap& InTypes, const FRigVMRegistryHandle& InRegistry) const override { return &ExecuteBoneTransform; }
};


USTRUCT(meta=(DisplayName="Get UAF Transform Label Value", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Label,Transform,AbstractSkeleton"))
struct FRigVMDispatch_GetUAFTransformLabelValue : public FRigVMDispatch_GetUAFLabelValue
{
	GENERATED_BODY()

	FRigVMDispatch_GetUAFTransformLabelValue()
	{
		FactoryScriptStruct = StaticStruct();
	}

protected:
	virtual UScriptStruct* GetBindingStruct() const override { return FUAFTransformLabelBinding::StaticStruct(); }
	virtual const UScriptStruct* GetAttributeType() const override { return FUAFTransformLabelBinding::FAttributeType::StaticStruct(); }
	virtual FRigVMFunctionPtr GetDispatchFunctionImpl(const FRigVMTemplateTypeMap& InTypes, const FRigVMRegistryHandle& InRegistry) const override { return &ExecuteTransform; }
};


USTRUCT(meta=(DisplayName="Get UAF Float Label Value", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Label,Float,AbstractSkeleton"))
struct FRigVMDispatch_GetUAFFloatLabelValue : public FRigVMDispatch_GetUAFLabelValue
{
	GENERATED_BODY()

	FRigVMDispatch_GetUAFFloatLabelValue()
	{
		FactoryScriptStruct = StaticStruct();
	}

protected:
	virtual UScriptStruct* GetBindingStruct() const override { return FUAFFloatLabelBinding::StaticStruct(); }
	virtual const UScriptStruct* GetAttributeType() const override { return FUAFFloatLabelBinding::FAttributeType::StaticStruct(); }
	virtual FRigVMFunctionPtr GetDispatchFunctionImpl(const FRigVMTemplateTypeMap& InTypes, const FRigVMRegistryHandle& InRegistry) const override { return &ExecuteFloat; }
};


USTRUCT(meta=(DisplayName="Get UAF Vector Label Value", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Label,Vector,AbstractSkeleton"))
struct FRigVMDispatch_GetUAFVectorLabelValue : public FRigVMDispatch_GetUAFLabelValue
{
	GENERATED_BODY()

	FRigVMDispatch_GetUAFVectorLabelValue()
	{
		FactoryScriptStruct = StaticStruct();
	}

protected:
	virtual UScriptStruct* GetBindingStruct() const override { return FUAFVectorLabelBinding::StaticStruct(); }
	virtual const UScriptStruct* GetAttributeType() const override { return FUAFVectorLabelBinding::FAttributeType::StaticStruct(); }
	virtual FRigVMFunctionPtr GetDispatchFunctionImpl(const FRigVMTemplateTypeMap& InTypes, const FRigVMRegistryHandle& InRegistry) const override { return &ExecuteVector; }
};


USTRUCT(meta=(DisplayName="Get UAF Quaternion Label Value", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Label,Quaternion,Rotation,AbstractSkeleton"))
struct FRigVMDispatch_GetUAFQuaternionLabelValue : public FRigVMDispatch_GetUAFLabelValue
{
	GENERATED_BODY()

	FRigVMDispatch_GetUAFQuaternionLabelValue()
	{
		FactoryScriptStruct = StaticStruct();
	}

protected:
	virtual UScriptStruct* GetBindingStruct() const override { return FUAFQuaternionLabelBinding::StaticStruct(); }
	virtual const UScriptStruct* GetAttributeType() const override { return FUAFQuaternionLabelBinding::FAttributeType::StaticStruct(); }
	virtual FRigVMFunctionPtr GetDispatchFunctionImpl(const FRigVMTemplateTypeMap& InTypes, const FRigVMRegistryHandle& InRegistry) const override { return &ExecuteQuaternion; }
};


USTRUCT(meta=(DisplayName="Get UAF Integer Label Value", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Label,Integer,Int,AbstractSkeleton"))
struct FRigVMDispatch_GetUAFIntegerLabelValue : public FRigVMDispatch_GetUAFLabelValue
{
	GENERATED_BODY()

	FRigVMDispatch_GetUAFIntegerLabelValue() 
	{
		FactoryScriptStruct = StaticStruct(); 
	}

protected:
	virtual UScriptStruct* GetBindingStruct() const override { return FUAFIntegerLabelBinding::StaticStruct(); }
	virtual const UScriptStruct* GetAttributeType() const override { return FUAFIntegerLabelBinding::FAttributeType::StaticStruct(); }
	virtual FRigVMFunctionPtr GetDispatchFunctionImpl(const FRigVMTemplateTypeMap& InTypes, const FRigVMRegistryHandle& InRegistry) const override { return &ExecuteInteger; }
};

#undef UE_API
