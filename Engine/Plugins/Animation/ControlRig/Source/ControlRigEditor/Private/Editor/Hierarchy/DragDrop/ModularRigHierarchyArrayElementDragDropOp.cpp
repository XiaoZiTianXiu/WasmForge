// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularRigHierarchyArrayElementDragDropOp.h"

#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ModularRigHierarchyArrayElementDragDropOp"

TSharedRef<FModularRigHierarchyArrayElementDragDropOp> FModularRigHierarchyArrayElementDragDropOp::New(
	const FName& InModuleName, 
	const FString& InConnectorName, 
	const int32 InDragFromIndex)
{
	const TSharedRef<FModularRigHierarchyArrayElementDragDropOp> Operation = MakeShared<FModularRigHierarchyArrayElementDragDropOp>();
	Operation->ModuleName = InModuleName;
	Operation->ConnectorName = InConnectorName;
	Operation->DragFromIndex = InDragFromIndex;
	Operation->Construct();

	return Operation;
}

TSharedPtr<SWidget> FModularRigHierarchyArrayElementDragDropOp::GetDefaultDecorator() const
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Menu.Background"))
		[
			SNew(STextBlock)
			.Text(FText::Format(FText::FromString(TEXT("{0} [{1}]")), FText::FromString(ConnectorName), DragFromIndex))
		];
}

#undef LOCTEXT_NAMESPACE
