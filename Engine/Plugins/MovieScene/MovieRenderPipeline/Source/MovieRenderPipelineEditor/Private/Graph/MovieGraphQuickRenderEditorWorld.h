// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MovieRenderPipeline::Private
{
	/**
	 * Whether Quick Render's UI offers the Editor World (no PIE) render mode (MoviePipeline.QuickRender.EnableEditorWorldMode). While it is off,
	 * the UI hides the mode and its renders use Play In Editor; settings that code passes to BeginQuickRender can still use Editor World.
	 */
	bool IsQuickRenderEditorWorldModeEnabled();
}
