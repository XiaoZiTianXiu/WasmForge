// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class FName;
class IDetailLayoutBuilder;
class ITargetPlatformSettings;

enum EShaderPlatform : uint16;

namespace UE::ShaderPlatformConfigEditor
{
	SHADERPLATFORMCONFIGEDITOR_API void AddShaderPlatformConfig(IDetailLayoutBuilder& DetailBuilder, EShaderPlatform ShaderPlatform);
	SHADERPLATFORMCONFIGEDITOR_API void AddShaderPlatformConfig(IDetailLayoutBuilder& DetailBuilder, FName ShaderFormat);

	// Shortcuts for adding all shader formats/platforms based on ITargetPlatformSettings
	SHADERPLATFORMCONFIGEDITOR_API void AddShaderPlatformConfigs(IDetailLayoutBuilder& DetailBuilder, const ITargetPlatformSettings* TargetPlatformSettings);
	SHADERPLATFORMCONFIGEDITOR_API void AddShaderPlatformConfigsFromSettingsModule(IDetailLayoutBuilder& DetailBuilder, FName SettingsModuleName);
}
