// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Union.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"

enum class FSubmitOverrideReply
{
	Handled,
	ProviderNotSupported,
	Error,

	Num
};

struct SSubmitOverrideParameters
{
	TUnion<FString, TArray<FString>> ToSubmit;
	FString Description;
};

struct FSubmitTitleOverrideParameters
{
	TUnion<FString, TArray<FString>> ToSubmit;
};

DECLARE_DELEGATE_RetVal_TwoParams(FSubmitOverrideReply, FCanSubmitOverrideDelegate, const SSubmitOverrideParameters& /*InParameters*/, FText* /*ErrorMessageOut*/);
DECLARE_DELEGATE_RetVal_OneParam(FSubmitOverrideReply, FSubmitOverrideDelegate, const SSubmitOverrideParameters& /*InParameters*/);
DECLARE_DELEGATE_RetVal_OneParam(FText, FSubmitTitleOverrideDelegate, const FSubmitTitleOverrideParameters& /*InParameters*/);

/** Delegates a provider plugin binds to take over the submit flow. Game thread only. */
struct FSourceControlSubmitOverrides
{
	FCanSubmitOverrideDelegate CanSubmitOverrideDelegate;
	FSubmitOverrideDelegate SubmitOverrideDelegate;
	FSubmitTitleOverrideDelegate SubmitTitleOverrideDelegate;
};
