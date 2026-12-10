// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertMessageData.h"
#include "Delegates/Delegate.h"

struct FGuid;
template<typename OptionalType> struct TOptional;

namespace UE::ConcertSharedSlate
{
	DECLARE_DELEGATE_RetVal_OneParam(bool, FIsLocalClient, const FGuid& ClientId);
	DECLARE_DELEGATE_RetVal_OneParam(TOptional<FConcertClientInfo>, FGetOptionalClientInfo, const FGuid& ClientEndpointId);
	/**
	 * Used by SHorizontalList to determine what should go in the parentheses behind the display name, e.g. "Display Name (You)".
	 * Return FText::GetEmpty() if nothing should go into the parentheses.
	 */
	DECLARE_DELEGATE_RetVal_OneParam(FText, FGetClientParenthesesContent, const FGuid& ClientId);

	FORCEINLINE FText EvaluateGetClientParenthesesContent(const FGetClientParenthesesContent& Getter, const FGuid& ClientId)
	{
		return Getter.IsBound() ? Getter.Execute(ClientId) : FText::GetEmpty();
	}
}