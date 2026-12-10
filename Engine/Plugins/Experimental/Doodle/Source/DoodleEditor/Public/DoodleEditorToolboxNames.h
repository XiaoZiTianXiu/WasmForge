// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

#define UE_API DOODLEEDITOR_API

namespace UE::Doodle
{

/** Name of the toolbox toolbar (UToolMenu) */
UE_API extern const FLazyName ToolboxName;

/** Name of the tools section in the toolbox */
UE_API extern const FLazyName ToolsSectionName;

/** Name of the style section in the toolbox */
UE_API extern const FLazyName StyleSectionName;

/** Name of the misc section in the toolbox */
UE_API extern const FLazyName MiscSectionName;

/** Name of the exit section in the toolbox */
UE_API extern const FLazyName ExitSectionName;

/** Tool subsections */
UE_API extern const FLazyName FreeDrawToolsSectionName;
UE_API extern const FLazyName FreeDrawSettingsSectionName;
UE_API extern const FLazyName LineDrawToolsSectionName;
UE_API extern const FLazyName LineDrawSettingsSectionName;
UE_API extern const FLazyName ShapeDrawToolsSectionName;
UE_API extern const FLazyName ShapeDrawSettingsSectionName;
UE_API extern const FLazyName EraserToolsSectionName;
UE_API extern const FLazyName EraserSizesSectionName;
UE_API extern const FLazyName EraserSettingsSectionName;

/** Brush Style subsections */
UE_API extern const FLazyName BrushSizesSectionName;

} // UE::Doodle

#undef UE_API
