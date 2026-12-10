// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/Serialization/NetErrorContext.h"

namespace UE::Net
{

const FName GNetError_BitStreamOverflow("BitStream overflow");
const FName GNetError_BitStreamError("BitStream error");
const FName GNetError_ArraySizeTooLarge("Array size is too large");
const FName GNetError_InvalidNetHandle("Invalid NetHandle");
const FName GNetError_BrokenNetHandle("Broken NetHandle");
const FName GNetError_InvalidValue("Invalid value");
const FName GNetError_InternalError("Internal error");
const FName GNetError_InvalidDataStream("Invalid DataStream");

void FNetErrorContext::SetError(const FName InError)
{
	ensureMsgf(!InError.IsNone(), TEXT("Clearing an error is not allowed. Error '%s' will remain."), ToCStr(Error.ToString()));
	if (HasError())
	{
		return;
	}

	Error = InError;
}

}
