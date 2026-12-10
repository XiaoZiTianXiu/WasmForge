// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SourceControlResultInfo.h"

#include "Internationalization/Internationalization.h"

#define LOCTEXT_NAMESPACE "SourceControlResultInfo"

void FSourceControlResultInfo::OnConnectionFailed()
{
	ErrorMessages.Add(LOCTEXT("SC_ConnectionFailed", "Failed to connect to the server"));
	AdditionalErrorContext |= EAdditionalErrorContext::ConnectionFailed;
}

void FSourceControlResultInfo::OnConnectionDroped()
{
	ErrorMessages.Add(LOCTEXT("SC_ConnectionDropped", "Connection to the server dropped"));
	AdditionalErrorContext |= EAdditionalErrorContext::ConnectionDropped;
}

bool FSourceControlResultInfo::DidConnectionFail() const
{
	return EnumHasAnyFlags(AdditionalErrorContext,	EAdditionalErrorContext::ConnectionFailed |
													EAdditionalErrorContext::ConnectionDropped);
}

#undef LOCTEXT_NAMESPACE
