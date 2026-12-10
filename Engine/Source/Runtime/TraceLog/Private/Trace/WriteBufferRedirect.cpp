// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "WriteBufferRedirect.h"
#include "Trace/Config.h"

namespace UE {
namespace Trace {
namespace Private {

#if TRACE_PRIVATE_MINIMAL_ENABLED

////////////////////////////////////////////////////////////////////////////////
FWriteBuffer* FOnConnectRedirectScope::Tail = nullptr;

////////////////////////////////////////////////////////////////////////////////
FWriteBuffer* FOnConnectRedirectScope::NextBuffer(FWriteBuffer* CurrentBuffer)
{
	Tail = TWriteBufferQueue<OnConnectBufferSize>::NextBuffer(CurrentBuffer);
	return Tail;
}

////////////////////////////////////////////////////////////////////////////////

#endif //TRACE_PRIVATE_MINIMAL_ENABLED

} // namespace Private
} // namespace Trace
} // namespace UE
