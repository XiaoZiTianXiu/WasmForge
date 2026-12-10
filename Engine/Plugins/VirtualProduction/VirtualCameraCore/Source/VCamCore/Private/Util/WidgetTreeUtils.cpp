// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Util/WidgetTreeUtils.h"

#include "UI/VCamWidget.h"

#include "Blueprint/WidgetTree.h"

#if WITH_EDITOR
#include "BaseWidgetBlueprint.h"
#endif

namespace UE::VCamCore
{
	void ForEachWidgetToConsiderForVCam(UUserWidget& Widget, TFunctionRef<void(UWidget* Widget)> Callback)
	{
		if (!Widget.WidgetTree)
		{
			return;
		}

		Callback(&Widget);
					
		TQueue<UWidgetTree*> SearchQueue;
		SearchQueue.Enqueue(Widget.WidgetTree);
		UWidgetTree* CurrentTree;
		while (SearchQueue.Dequeue(CurrentTree))
		{
			CurrentTree->ForEachWidget([&SearchQueue, Callback](UWidget* Widget)
			{
				Callback(Widget);
				if (UUserWidget* UserWidget = Cast<UUserWidget>(Widget); UserWidget && UserWidget->WidgetTree)
				{
					SearchQueue.Enqueue(UserWidget->WidgetTree);
				}
			});
		}
	}

#if WITH_EDITOR
	UWidgetTree* GetWidgetTreeThroughBlueprintAsset(UUserWidget& Widget)
	{
		UObject* Blueprint = Widget.GetClass()->ClassGeneratedBy;
		UBaseWidgetBlueprint* WidgetBlueprint = Cast<UBaseWidgetBlueprint>(Blueprint);
		return WidgetBlueprint
			? WidgetBlueprint->WidgetTree
			: nullptr;
	}
#endif
}
