// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/Manager/NewSandboxError.h"

#include "Containers/UnrealString.h"
#include "Misc/AssertionMacros.h"

namespace UE::FileSandboxCore
{
FString LexToString(ENewSandboxErrorReason InReason)
{
	static_assert(static_cast<int32>(ENewSandboxErrorReason::Count) == 4, "Update this switch");
	switch (InReason)
	{
	case ENewSandboxErrorReason::UnsuitablePath: return TEXT("UnsuitablePath");
	case ENewSandboxErrorReason::IOError: return TEXT("IOError");
	case ENewSandboxErrorReason::CannotLeaveSandbox: return TEXT("CannotLeaveSandbox");
	case ENewSandboxErrorReason::Unspecified: return TEXT("Unspecified");
	default: checkNoEntry(); return TEXT("Unknown");
	}
}
}
