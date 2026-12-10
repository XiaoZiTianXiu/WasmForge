// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LoadSandboxError.h"
#include "Misc/NotNull.h"
#include "NewSandboxError.h"
#include "Templates/ValueOrError.h"

namespace UE::FileSandboxCore
{
class ISandboxInstance;

/**
 * Utility type to allow implicit conversion to ISandboxInstance*, i.e. to allow shorthand semantics such as
 *		ISandboxManager* Manager = ...;
 *		if (ISandboxInstance* SandboxInstance = Manager->LoadNamedSandbox(...)) { ... }
 */
template<typename TErrorType>
struct TSandboxCreationResult : TValueOrError<TNotNull<ISandboxInstance*>, TErrorType>
{
	using Super = TValueOrError<TNotNull<ISandboxInstance*>, TErrorType>;
	
	TSandboxCreationResult(TValueOrError<TNotNull<ISandboxInstance*>, TErrorType> Result) : Super(MoveTemp(Result)) {}

	operator ISandboxInstance*() const { return this->HasValue() ? this->GetValue() : nullptr; }
};
}
