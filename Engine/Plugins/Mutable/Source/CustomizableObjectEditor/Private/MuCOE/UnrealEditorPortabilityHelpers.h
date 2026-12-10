// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCO/UnrealPortabilityHelpers.h"

#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Subsystems/AssetEditorSubsystem.h"

#include "DragAndDrop/AssetDragDropOp.h"
#include "Materials/Material.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/DataTable.h"
#include "Engine/Texture.h"
#include "Misc/EngineVersionComparison.h"


//---------------------------------------------------------------
// Helpers to ease portability across unreal engine versions
//---------------------------------------------------------------

#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 1, 0)

#define UE_MUTABLE_GET_BRUSH			FAppStyle::GetBrush
#define UE_MUTABLE_GET_FLOAT			FAppStyle::GetFloat
#define UE_MUTABLE_GET_MARGIN			FAppStyle::GetMargin
#define UE_MUTABLE_GET_FONTSTYLE		FAppStyle::GetFontStyle
#define UE_MUTABLE_GET_WIDGETSTYLE		FAppStyle::GetWidgetStyle
#define UE_MUTABLE_GET_COLOR			FAppStyle::GetColor
#define UE_MUTABLE_GET_SLATECOLOR		FAppStyle::GetSlateColor

#elif UE_VERSION_NEWER_THAN_OR_EQUAL(5, 0, 0) && UE_VERSION_OLDER_THAN(5, 1, 0)

#define UE_MUTABLE_GET_BRUSH			FAppStyle::Get().GetBrush
#define UE_MUTABLE_GET_FLOAT			FAppStyle::Get().GetFloat
#define UE_MUTABLE_GET_MARGIN			FAppStyle::Get().GetMargin
#define UE_MUTABLE_GET_FONTSTYLE		FAppStyle::Get().GetFontStyle
#define UE_MUTABLE_GET_WIDGETSTYLE		FAppStyle::Get().GetWidgetStyle
#define UE_MUTABLE_GET_COLOR			FAppStyle::Get().GetColor
#define UE_MUTABLE_GET_SLATECOLOR		FAppStyle::Get().GetSlateColor

#endif


inline FString Helper_GetPinName(const UEdGraphPin* Pin)
{
	return Pin ? Pin->PinName.ToString() : FString();
}
