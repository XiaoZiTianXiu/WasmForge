// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/TextureShareCoreLogDefines.h"

#if TEXTURESHARECORE_SDK && TEXTURESHARECORE_DEBUGLOG

#include <windows.h>
#include "Debugapi.h"

//////////////////////////////////////////////////////////////////////////////////////////////
void FTextureShareCoreLogHelpers::WriteLine(const FString& In)
	{
		OutputDebugStringW(FTCHARToWChar(*FString::Printf(TEXT("%s\n\t"), *In)).Get());
	}

#endif
