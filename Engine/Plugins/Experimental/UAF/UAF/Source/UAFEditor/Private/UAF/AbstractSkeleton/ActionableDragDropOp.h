// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "UAFStyle.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/SRichTextBlock.h"

namespace UE::UAF::Editor
{
	// A drag-drop operation with a static payload but can represent different actions depending on its context.
	// This drag-drop on has two visual states, the 'non-action' state that displays a payload widget, and an
	// 'action' state that displays a description of the action to be performed.
	// Allows for greater drag-drop op reuse and consistency.
	class FActionableDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FActionableDragDropOp, FDecoratedDragDropOp)

		struct FDropActionDescription
		{
			const FSlateBrush* Icon = nullptr;
			FText Description;
		};

		void SetDropActionDescription(FDropActionDescription InDropActionDescription)
		{
			DropActionDescription.Set(InDropActionDescription);
		}

		void ClearDropActionDescription()
		{
			DropActionDescription = TAttribute<FDropActionDescription>();
		}

	protected:
		virtual TSharedRef<SWidget> GetNonActionDecorator() const = 0;
		virtual TSharedRef<SWidget> GetActionDecorator(const TAttribute<FDropActionDescription>& InActionDescription) const;

	private:
		TSharedPtr<SWidget> GetDefaultDecorator() const override
		{
			return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			.Padding(FMargin(8.0f, 4.0f))
			[
				SNew(SWidgetSwitcher)
				.WidgetIndex_Lambda([this]()
				{
					return DropActionDescription.IsSet() ? 1 : 0;
				})
				+ SWidgetSwitcher::Slot()
				[
					GetNonActionDecorator()					
				]
				+ SWidgetSwitcher::Slot()
				[
					GetActionDecorator(DropActionDescription)
				]
			];
		}

		TAttribute<FDropActionDescription> DropActionDescription;
	};
}