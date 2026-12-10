// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Serialization/ArchiveSerializedPropertyChain.h"


#if WITH_EDITORONLY_DATA
namespace UE::IDOHelpers
{
	PRAGMA_DISABLE_INTERNAL_WARNINGS
	UE_INTERNAL CORE_API TFunction<bool(TNotNull<FProperty*>)> GIsUnknownPropertyFunc;
	PRAGMA_ENABLE_INTERNAL_WARNINGS
}
#endif