// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"

class FDragDropEvent;
class FReply;
enum class EItemDropZone;
struct FGeometry;
struct FPointerEvent;
template<typename OptionalType> struct TOptional;

/** Extension for a View Model that can handle drag / drop operations */
class IAvaTransitionDragDropExtension
{
public:
	UE_AVA_TYPE(IAvaTransitionDragDropExtension)

	virtual TOptional<EItemDropZone> OnCanAcceptDrop(const FDragDropEvent& InDragDropEvent, EItemDropZone InDropZone) = 0;

	virtual FReply OnAcceptDrop(const FDragDropEvent& InDragDropEvent, EItemDropZone InDropZone) = 0;

	virtual FReply OnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) = 0;
};
