// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


namespace EAutomationEventName
{
	enum Type
	{
		FPSCapture,
		AutomationTestResults,

		NUM_ENGINE_EVENT_NAMES
	};
}


namespace EAutomationAnalyticParam
{
	enum Type
	{
		MapName,
		TimeStamp,
		Platform,
		Spec,
		CL,
		FPS,
		BuildConfiguration,
		AverageFrameTime,
		AverageGameThreadTime,
		AverageRenderThreadTime,
		AverageGPUTime,
		PercentOfFramesAtLeast30FPS,
		PercentOfFramesAtLeast60FPS,

		TestName,
		BeautifiedName,
		ExecutionCount,
		IsSuccess,
		Duration,
		ErrorCount,
		WarningCount,

		NUM_ENGINE_PARAMS
	};
}
