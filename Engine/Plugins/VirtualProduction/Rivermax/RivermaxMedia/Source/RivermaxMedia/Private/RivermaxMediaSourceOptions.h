// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


namespace RivermaxMediaOption
{
	static const FName InterfaceAddress("InterfaceAddress");
	static const FName StreamAddress("StreamAddress");
	static const FName Port("Port");
	static const FName PixelFormat("PixelFormat");
	static const FName UseGPUDirect("UseGPUDirect");
	static const FName OverrideResolution("OverrideResolution");

	// ANC input stream (first entry in AncStreams array)
	static const FName AncStreamType("AncStreamType");
	static const FName AncInterfaceAddress("AncInterfaceAddress");
	static const FName AncStreamAddress("AncStreamAddress");
	static const FName AncPort("AncPort");
}
