// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// .
#include "DragAndDrop/TedsDragDropOp.h"

namespace UE::Editor::DataStorage::Widgets
{
	void FTedsDragDropOp::Init(FRowHandleArray InDraggedRows)
	{
		DraggedRows = MoveTemp(InDraggedRows);
	}
	
	TSharedRef<FTedsDragDropOp> FTedsDragDropOp::New(FRowHandleArray InDraggedRows)
	{
		TSharedRef<FTedsDragDropOp> Operation = MakeShareable(new FTedsDragDropOp);
		Operation->Init(MoveTemp(InDraggedRows));
		Operation->Construct();
		return Operation;
	}
}
