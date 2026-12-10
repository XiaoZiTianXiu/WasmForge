// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Message.h"

#if TRACE_PRIVATE_MINIMAL_ENABLED

#include "Trace/Trace.h"

namespace UE {
namespace Trace {
namespace Private {

////////////////////////////////////////////////////////////////////////////////
static OnMessageFunc* GMessageFunc = nullptr;

////////////////////////////////////////////////////////////////////////////////
void Message_SetCallback(OnMessageFunc* Callback)
{
	GMessageFunc = Callback;
}

////////////////////////////////////////////////////////////////////////////////
void Message_Send(EMessageType Type, const char* TypeStr, const char* Description /* = nullptr */)
{
	if (!GMessageFunc)
	{
		return;
	}

	FMessageEvent Message { Type, TypeStr, Description };
	GMessageFunc(Message);
}

} } } // namespace UE::Trace::Private

#endif // TRACE_PRIVATE_MINIMAL_ENABLED