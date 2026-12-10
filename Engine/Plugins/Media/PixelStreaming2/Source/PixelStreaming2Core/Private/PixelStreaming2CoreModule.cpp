// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

namespace UE::PixelStreaming2
{
	class FPixelStreaming2CoreModule : public IModuleInterface
	{
	public:
		virtual ~FPixelStreaming2CoreModule() = default;
	};
} // namespace UE::PixelStreaming2

IMPLEMENT_MODULE(UE::PixelStreaming2::FPixelStreaming2CoreModule, PixelStreaming2Core)