// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Elements/Framework/TypedElementRowHandleArray.h"
#include "Input/DragAndDrop.h"

#define UE_API TEDSOPERATIONS_API

namespace UE::Editor::DataStorage::Widgets
{
	// TEDS UI TODO: Instead of using a decorated operation use a default one and allow decorator customization using TEDS UI
	class FTedsDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FTedsDragDropOp, FDecoratedDragDropOp)

		UE_API static TSharedRef<FTedsDragDropOp> New(FRowHandleArray InDraggedRows);

		FRowHandleArrayView    GetRows() const     { return DraggedRows.GetRows(); }
		FRowHandleArray&       GetRowArray()       { return DraggedRows; }
		const FRowHandleArray& GetRowArray() const { return DraggedRows; }
		
	protected:
		void Init(FRowHandleArray InDraggedRows);
		
	protected:
		FRowHandleArray DraggedRows;
	};
}

#undef UE_API