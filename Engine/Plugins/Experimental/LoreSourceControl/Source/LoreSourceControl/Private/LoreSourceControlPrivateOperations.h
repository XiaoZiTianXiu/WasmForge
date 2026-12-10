// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SourceControlOperationBase.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlPrivateOperations"

/** Source control operation for invoking a LoreLib call */
class FLoreInvoke : public FSourceControlOperationBase
{
public:
	DECLARE_DELEGATE_ThreeParams(FOnEvent, const FString& /*CorrelationId*/, const FString& /*EventType*/, const FString& /*EventData*/);

public:
	// ISourceControlOperation interface
	virtual FName GetName() const override
	{
		return "Invoke";
	}

	void SetCorrelationId(const FString& InCorrelationId)
	{
		CorrelationId = InCorrelationId;
	}

	const FString& GetCorrelationId() const
	{
		return CorrelationId;
	}

	void SetMethod(const FString& InMethod)
	{
		Method = InMethod;
	}

	const FString& GetMethod() const
	{
		return Method;
	}

	void SetArgs(const FString& InArgs)
	{
		Args = InArgs;
	}

	const FString& GetArgs() const
	{
		return Args;
	}

	void SetHandler(const FOnEvent& InHandler)
	{
		Handler = InHandler;
	}

	const FOnEvent& GetHandler() const
	{
		return Handler;
	}

protected:
	/** CorrelationId */
	FString CorrelationId;

	/** Method */
	FString Method;

	/** Args */
	FString Args;

	/** Handler */
	FOnEvent Handler;
};

#undef LOCTEXT_NAMESPACE