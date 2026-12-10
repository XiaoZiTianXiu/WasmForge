// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerPipelineTestUtils.h"


FNodeTestBase::FNodeTestBase(const FString& InName)
	: FCaptureManagerPipelineNode(InName)
{
}

FNodeTestBase::FResult FNodeTestBase::Prepare()
{
	return MakeValue();
}

FNodeTestBase::FResult FNodeTestBase::Run()
{
	return MakeValue();
}

FNodeTestBase::FResult FNodeTestBase::Validate()
{
	return MakeValue();
}

FNodeTestSuccess::FNodeTestSuccess()
	: FNodeTestBase(TEXT("NodeTestSuccess"))
{
}

FNodeTestPrepareFailed::FNodeTestPrepareFailed()
	: FNodeTestBase(TEXT("NodeTestPrepareFailed"))
{
}

FNodeTestPrepareFailed::FResult FNodeTestPrepareFailed::Prepare()
{
	return MakeError(FText::FromString(TEXT("PrepareFailed")), PrepareFailCode);
}


FNodeTestRunFailed::FNodeTestRunFailed()
	: FNodeTestBase(TEXT("NodeTestRunFailed"))
{
}

FNodeTestRunFailed::FResult FNodeTestRunFailed::Run()
{
	return MakeError(FText::FromString(TEXT("RunFailed")), RunFailCode);
}


FNodeTestValidateFailed::FNodeTestValidateFailed()
	: FNodeTestBase(TEXT("NodeTestValidateFailed"))
{
}

FNodeTestValidateFailed::FResult FNodeTestValidateFailed::Validate()
{
	return MakeError(FText::FromString(TEXT("ValidateFailed")), ValidateFailCode);
}

