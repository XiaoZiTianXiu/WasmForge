// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Actions/ActionUtilsC2PA.h"

#if WITH_C2PA

#include "C2pa/Context/C2paErrorUtils.h"
#include "Containers/StringConv.h"
#include "LogProvenanceC2PA.h"

namespace UE::ProvenanceC2PA::ActionUtils
{
bool AddAction(C2paFFI::FC2paBuilder& InBuilder, const FString& InActionJson, FStringView InWhatFailed)
{
	/** Everything on the builder API reports success as 0 and every failure as -1. */
	constexpr int32 SuccessCode = 0;

	const auto ActionJsonUtf8 = StringCast<UTF8CHAR>(*InActionJson);
	if (C2paFFI::c2pa_builder_add_action(&InBuilder, reinterpret_cast<const char*>(ActionJsonUtf8.Get())) != SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not record %ls. %ls", *FString(InWhatFailed), *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}
}

#endif // WITH_C2PA
