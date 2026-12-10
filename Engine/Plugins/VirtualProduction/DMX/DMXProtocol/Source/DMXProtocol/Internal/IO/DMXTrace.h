// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"


namespace UE::DMX
{
#if WITH_EDITOR
	namespace Private::Trace
	{
		class DMXPROTOCOL_API FDMXScopedSendDMXTrace
		{
		public:
			FDMXScopedSendDMXTrace(const FName& InUser);
			virtual ~FDMXScopedSendDMXTrace();

		private:
			FMinimalName User;
		};
	}

#define UE_DMX_SCOPED_TRACE_SENDDMX(Name) \
	using namespace UE::DMX; \
	using namespace UE::DMX::Private::Trace; \
	const FDMXScopedSendDMXTrace ANONYMOUS_VARIABLE(DMXScopedTrace)(Name); 

#else // !WITH_EDITOR
	// Opt out instead of making users wrap with #if WITH_EDITOR
#define UE_DMX_SCOPED_TRACE_SENDDMX(User)
#endif // WITH_EDITOR
}
