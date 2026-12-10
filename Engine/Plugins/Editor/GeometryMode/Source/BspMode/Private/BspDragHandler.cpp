// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BspDragHandler.h"
#include "EditorClassUtils.h"
#include "BspModeModule.h"
#include "DragAndDrop/BrushBuilderDragDropOp.h"

FBspDragHandler::FBspDragHandler()
{
}

void FBspDragHandler::Initialize( TSharedRef<FBspBuilderType> BspBuilder )
{
	ToolTip = FEditorClassUtils::GetTooltip(ABrush::StaticClass(), BspBuilder->ToolTipText );
	IconBrush = BspBuilder->Icon; 
	
	GetContentToDrag.BindLambda( [ BspBuilder ] ()
	{
		const bool bIsAdditive = true;
		
		const TWeakObjectPtr<UBrushBuilder> ActiveBrushBuilder = GEditor->FindBrushBuilder(BspBuilder->BuilderClass.Get());
		return FBrushBuilderDragDropOp::New( ActiveBrushBuilder, BspBuilder->Icon, bIsAdditive );
	});
}