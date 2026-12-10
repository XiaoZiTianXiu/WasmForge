// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

namespace UGSCore
{

class FModalTaskResult
{
public:
	FModalTaskResult(bool bSucceeded, const FText& Message);
	~FModalTaskResult();

	bool Succeeded() const;
	bool Failed() const;
	const FText& GetMessage() const;

	static TSharedRef<FModalTaskResult> Success();
	static TSharedRef<FModalTaskResult> Failure(const FText& Message);
	static TSharedRef<FModalTaskResult> Aborted();

private:
	const bool bSucceeded;
	const FText Message;
};

class IModalTask
{
public:
	virtual ~IModalTask();
	virtual TSharedRef<FModalTaskResult> Run(FEvent* AbortEvent) = 0;
};

} // namespace UGSCore
