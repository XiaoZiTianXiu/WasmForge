// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"

class FDragDropOperation;
class UWidget;

class IWidgetDragDropExtension
{
public:
	virtual ~IWidgetDragDropExtension() = default;

	virtual bool ShouldPreventDropOnTarget(const UWidget* Target, const TSharedPtr<FDragDropOperation>& DragDropOp) const = 0;
	virtual FText GetDropFailureText(const UWidget* Target, const TSharedPtr<FDragDropOperation>& DragDropOp) const = 0;
};

/**
 * Drag & drop extensibility manager holds a list of registered drag and drop extensions.
 */
class FWidgetDragDropExtensibilityManager
{
public:
	void AddExtension(const TSharedRef<IWidgetDragDropExtension>& Extension)
	{
		if (ensure(!Extensions.Contains(Extension)))
		{
			Extensions.Add(Extension);
		}
	}

	void RemoveExtension(const TSharedRef<IWidgetDragDropExtension>& Extension)
	{
		int32 NumRemoved = Extensions.RemoveSingleSwap(Extension);
		ensure(NumRemoved == 1);
	}

	TArrayView<const TSharedPtr<IWidgetDragDropExtension>> GetExtensions() const
	{
		return Extensions;
	}

private:
	TArray<TSharedPtr<IWidgetDragDropExtension>> Extensions;
};

/** Indicates that a class can extend drag & drop functionality */
class IHasWidgetDragDropExtensibility
{
public:
	virtual TSharedPtr<FWidgetDragDropExtensibilityManager> GetWidgetDragDropExtensibilityManager() = 0;
};
