// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateBlueprintableTaskInstanceCustomization.h"
#include "PropertyHandle.h"
#include "SceneStateBlueprintEditorUtils.h"
#include "Tasks/SceneStateBlueprintableTaskWrapper.h"

namespace UE::SceneState::Editor
{

void FBlueprintableTaskInstanceCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
}

void FBlueprintableTaskInstanceCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	TSharedPtr<IPropertyHandle> TaskHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FSceneStateBlueprintableTaskInstance, Task));
	if (TaskHandle.IsValid())
	{
		CustomizeTask(TaskHandle.ToSharedRef(), InChildBuilder);
	}
}

void FBlueprintableTaskInstanceCustomization::CustomizeTask(const TSharedRef<IPropertyHandle>& InTaskHandle, IDetailChildrenBuilder& InChildBuilder)
{
	InTaskHandle->MarkHiddenByCustomization();
	AssignBindingId(InTaskHandle, FindTaskId(InTaskHandle));
	AddObjectProperties(InTaskHandle, InChildBuilder);
}

} // UE::SceneState::Editor
