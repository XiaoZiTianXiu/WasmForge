// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/Viewport/UAFViewportControllerBase.h"

namespace UE::UAF::LayeringEditor
{
	class FLayerStackViewportController : public Editor::FUAFViewportControllerBase
	{
	protected:
		virtual bool ApplyAsset(UUAFComponent* InComponent, UObject* InAsset) const override;
	};
}
