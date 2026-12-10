// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/Graph/SMessagingGraph.h"



#define LOCTEXT_NAMESPACE "SMessagingGraph"


/* SMessagingGraph interface
 *****************************************************************************/

void SMessagingGraph::Construct(const FArguments& InArgs, const TSharedRef<ISlateStyle>& InStyle)
{
	ChildSlot
	[
		SNullWidget::NullWidget
//		SAssignNew(GraphEditor, SGraphEditor)
	];
}


#undef LOCTEXT_NAMESPACE
