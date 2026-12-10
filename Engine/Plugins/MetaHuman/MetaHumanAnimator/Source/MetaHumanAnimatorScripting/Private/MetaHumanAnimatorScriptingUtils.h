// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Logging/LogMacros.h"

class UObject;

DECLARE_LOG_CATEGORY_EXTERN(LogMetaHumanAnimatorScripting, Log, All);

namespace UE::MetaHumanAnimatorScripting::Private
{

/** The "[Code:Argument]" codes of the subsystem's errors, a contract with script and AI callers. */
namespace ErrorCode
{
	inline constexpr const TCHAR* InvalidArgument = TEXT("InvalidArgument");
	inline constexpr const TCHAR* NotFound = TEXT("NotFound");
	inline constexpr const TCHAR* ReadOnly = TEXT("ReadOnly");
	inline constexpr const TCHAR* OperationFailed = TEXT("OperationFailed");
}

/** Raises a script error "[Code:Argument] Message", which Python gets as an exception; logs it when there is no script frame (C++ callers). */
void RaiseError(const TCHAR* InCode, const TCHAR* InArgument, const FString& InMessage);

/**
 * Checks that InObject is set and that the user could see, and edit if bInForWrite, the asset it is or belongs to in
 * the content browser, as the permission lists of a project such as UEFN allow; raises otherwise.
 */
bool ValidateAssetArgument(const UObject* InObject, const TCHAR* InArgument, bool bInForWrite);

/**
 * Why the user could not see, or edit if bInForWrite, the asset InObject is or belongs to, as ValidateAssetArgument
 * checks it; empty when they can, and for null or transient objects. For functions that report errors in their result
 * rather than raising.
 */
FString GetAssetAccessError(const UObject* InObject, bool bInForWrite);

}