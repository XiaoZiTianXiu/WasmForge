// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class FUICommandList;
class SWidget;

namespace UE::SceneState::Editor
{
	/** Creates the toolbar widget for the debug controls tab */
	TSharedRef<SWidget> CreateDebugControlsToolbar(const TSharedRef<FUICommandList>& InCommandList);

} // UE::SceneState::Editor
