// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/MVVMLinkedPinValue.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MVVMLinkedPinValue)

FMVVMLinkedPinValue::FMVVMLinkedPinValue(FMVVMBlueprintPropertyPath InPath)
	: PropertyPath(MoveTemp(InPath))
{}

FMVVMLinkedPinValue::FMVVMLinkedPinValue(const UBlueprint* InBlueprint, FMVVMBlueprintFunctionReference InConversion)
{
	if (InConversion.GetType() == EMVVMBlueprintFunctionReferenceType::Function)
	{
		ConversionFunction = InConversion.GetFunction(InBlueprint);
	}
	else if (InConversion.GetType() == EMVVMBlueprintFunctionReferenceType::Node)
	{
		ConversionNode = InConversion.GetNode();
	}
}

FMVVMLinkedPinValue::FMVVMLinkedPinValue(UE::MVVM::FConversionFunctionValue Function)
	: ConversionFunction(Function.GetFunction())
	, ConversionNode(Function.GetNode())
{}

FMVVMLinkedPinValue::FMVVMLinkedPinValue(const UFunction* Function)
	: ConversionFunction(Function)
{}

FMVVMLinkedPinValue::FMVVMLinkedPinValue(TSubclassOf<UK2Node> Node)
	: ConversionNode(Node)
{}

bool FMVVMLinkedPinValue::IsValid() const
{
	return ConversionFunction != nullptr || ConversionNode.Get() != nullptr || PropertyPath.IsValid();
}

bool FMVVMLinkedPinValue::IsPropertyPath() const
{
	return PropertyPath.IsValid();
}

const FMVVMBlueprintPropertyPath& FMVVMLinkedPinValue::GetPropertyPath() const
{
	return PropertyPath;
}

bool FMVVMLinkedPinValue::IsConversionFunction() const
{
	return ConversionFunction != nullptr;
}

const UFunction* FMVVMLinkedPinValue::GetConversionFunction() const
{
	return ConversionFunction;
}

bool FMVVMLinkedPinValue::IsConversionNode() const
{
	return ConversionNode.Get() != nullptr;
}

TSubclassOf<UK2Node> FMVVMLinkedPinValue::GetConversionNode() const
{
	return ConversionNode;
}
