// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Preview/PreviewMode.h"
#include "Blueprint/UserWidget.h"

namespace UE::UMG::Editor
{

void FPreviewMode::SetSelectedObject(TArray<TWeakObjectPtr<UObject>> Objects)
{
	SelectedObjects = MoveTemp(Objects);
	SelectedObjectChangedDelegate.Broadcast();
}

void FPreviewMode::SetSelectedObject(TArrayView<UObject*> Objects)
{
	SelectedObjects.Reset(Objects.Num());
	for (UObject* Obj : Objects)
	{
		SelectedObjects.Emplace(Obj);
	}
	SelectedObjectChangedDelegate.Broadcast();
}

TArray<UObject*> FPreviewMode::GetSelectedObjectList() const
{
	TArray<UObject*> Result;
	Result.Reset(SelectedObjects.Num());
	for (TWeakObjectPtr<UObject> Obj : SelectedObjects)
	{
		if (UObject* Ptr = Obj.Get())
		{
			Result.Add(Ptr);
		}
	}
	return Result;
}

void FPreviewMode::SetPreviewWidget(UUserWidget* Widget)
{
	UUserWidget* Previous = PreviewWidget.Get();
	if (Previous != Widget)
	{
		PreviewWidget = Widget;
		PreviewWidgetChangedDelegate.Broadcast();
		if (SelectedObjects.ContainsByPredicate([Previous](const TWeakObjectPtr<UObject>& Other){ return Other.Get() == Previous; }))
		{
			SelectedObjects.Reset();
			SelectedObjectChangedDelegate.Broadcast();
		}
	}
}

} // namespace UE::UMG
