// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Experimental/UnifiedError/CoreErrorTypes.h"

UE_DEFINE_ERROR_MODULE(UE::Core);
UE_DEFINE_ERROR(UE::Core, ArgumentError);
UE_DEFINE_ERROR(UE::Core, CancellationError);

namespace UE::Core
{

bool IsCancellationError(const UE::UnifiedError::FError& Error)
{
	return Error == UE::Core::CancellationError;
}

} // namespace UE::Core

