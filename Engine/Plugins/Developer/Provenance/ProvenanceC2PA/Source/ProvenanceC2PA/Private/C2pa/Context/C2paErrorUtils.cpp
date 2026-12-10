// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Context/C2paErrorUtils.h"

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/StringConv.h"

namespace UE::ProvenanceC2PA::C2paErrorUtils
{
FString ConsumeLastError()
{
	char* const Error = C2paFFI::c2pa_error();
	if (!Error)
	{
		return TEXT("The C2PA library reported a failure but no error message.");
	}

	const FString Message = UTF8_TO_TCHAR(Error);
	C2paFFI::c2pa_free(Error);
	return Message;
}
}

#endif // WITH_C2PA
