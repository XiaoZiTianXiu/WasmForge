// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Oodle Network SDK has no WebAssembly build, but the OodleNetwork plugin is enabled by default, so every
// stock game (UnrealGame, the templates) builds its OodleNetworkHandlerComponent for Wasm. These stubs satisfy the link and
// fail safely: each call prints "LogWasm: Error: Oodle Network stub called: <function>" once and returns failure (no
// compression; a packet the stub cannot decode is dropped). The handler is only active when a project lists it in its
// PacketHandler components, and the web has no UDP net driver, so no stub should ever run (the harness checks the log).

#include "oodle2net.h"
#include <stdio.h>
#include <string.h>

#define OODLE_NET_STUB_CALLED() do { static int bOnce = 0; if (!bOnce) { bOnce = 1; printf("LogWasm: Error: Oodle Network stub called: %s\n", __func__); } } while (0)

extern "C" {

OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1_Shared_Size(OO_S32) { OODLE_NET_STUB_CALLED(); return 16; }
OOFUNC1 void OOFUNC2 OodleNetwork1_Shared_SetWindow(OodleNetwork1_Shared*, OO_S32, const void*, OO_S32) { OODLE_NET_STUB_CALLED(); }
OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1UDP_State_Size(void) { OODLE_NET_STUB_CALLED(); return 16; }
OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1UDP_StateCompacted_MaxSize(void) { OODLE_NET_STUB_CALLED(); return 16; }

OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1UDP_State_Compact(OodleNetwork1UDP_StateCompacted*, const OodleNetwork1UDP_State*)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1UDP_State_Compact_ForVersion(OodleNetwork1UDP_StateCompacted*, const OodleNetwork1UDP_State*, OO_S32)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

OOFUNC1 OO_BOOL OOFUNC2 OodleNetwork1UDP_State_Uncompact_ForVersion(OodleNetwork1UDP_State*, const OodleNetwork1UDP_StateCompacted*, OO_S32)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

OOFUNC1 void OOFUNC2 OodleNetwork1UDP_Train(OodleNetwork1UDP_State*, const OodleNetwork1_Shared*, const void**, const OO_S32*, OO_S32)
{
	OODLE_NET_STUB_CALLED();
}

OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1UDP_Encode(const OodleNetwork1UDP_State*, const OodleNetwork1_Shared*, const void*, OO_SINTa, void*)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

OOFUNC1 OO_BOOL OOFUNC2 OodleNetwork1UDP_Decode(const OodleNetwork1UDP_State*, const OodleNetwork1_Shared*, const void*, OO_SINTa, void*, OO_SINTa)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

OOFUNC1 OO_SINTa OOFUNC2 OodleNetwork1_CompressedBufferSizeNeeded(OO_SINTa rawLen) { return rawLen + 8; }

OOFUNC1 OO_BOOL OOFUNC2 OodleNetwork1_SelectDictionaryFromPackets(void*, OO_S32, OO_S32, const void**, const OO_S32*, OO_S32,
	const void**, const OO_S32*, OO_S32)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

OOFUNC1 OO_BOOL OOFUNC2 OodleNetwork1_SelectDictionaryFromPackets_Trials(void*, OO_S32, OO_S32, const void**, const OO_S32*, OO_S32,
	const void**, const OO_S32*, OO_S32, OO_S32, double, OO_S32)
{
	OODLE_NET_STUB_CALLED();
	return 0;
}

} // extern "C"
