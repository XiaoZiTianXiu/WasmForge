// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Interfaces/ToolMode.h"

namespace BuildPatchTool
{
	class FMockToolMode
		: public IToolMode
	{
	public:

		virtual ~FMockToolMode() {}

		virtual EReturnCode Execute() override
		{
			return EReturnCode::OK;
		}
	};
}
