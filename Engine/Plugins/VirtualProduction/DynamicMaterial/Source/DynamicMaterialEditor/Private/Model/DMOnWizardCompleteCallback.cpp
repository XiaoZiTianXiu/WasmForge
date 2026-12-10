// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Model/DMOnWizardCompleteCallback.h"

FDMMaterialModelCreatedCallbackBase::FDMMaterialModelCreatedCallbackBase(uint32 InPriority)
	: Priority(InPriority)
{
}

uint32 FDMMaterialModelCreatedCallbackBase::GetPriority() const
{
	return Priority;
}

FDMMaterialModelCreatedCallbackDelegate::FDMMaterialModelCreatedCallbackDelegate(uint32 InPriority, const FOnModelCreated& InOnModelCreatedDelegate)
	: FDMMaterialModelCreatedCallbackBase(InPriority)
	, OnModelCreatedDelegate(InOnModelCreatedDelegate)
{
}

void FDMMaterialModelCreatedCallbackDelegate::OnModelCreated(const FDMOnWizardCompleteCallbackParams& InParams)
{
	OnModelCreatedDelegate.ExecuteIfBound(InParams);
}
