// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SWindow.h"

#if WITH_EDITOR

class SRenderDocPluginHelpWindow : public SWindow
{
public:
	SLATE_BEGIN_ARGS(SRenderDocPluginHelpWindow)
	{
	}
	SLATE_END_ARGS()

	SRenderDocPluginHelpWindow() {}

	/** Widget constructor */
	void Construct(const FArguments& Args);

private:
	FReply Close();
};

#endif
