// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaLogger.h"
#include "UbaObjectFile.h"
#include "UbaStringBuffer.h"

namespace uba
{
	class ObjectFile;
	
	class ImportLibWriter
	{
	public:
		bool Write(Logger& logger, const Vector<ObjectFile*>& objFiles, const char* libName, const tchar* libFile);
		bool Write(Logger& logger, const UnorderedExports& exports, const char* libName, const tchar* libFile);
	};
}
