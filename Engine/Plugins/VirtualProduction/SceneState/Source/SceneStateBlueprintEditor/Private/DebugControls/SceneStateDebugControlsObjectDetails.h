// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtr.h"

class FReply;
class IPropertyHandle;
class USceneStateDebugControlsObject;
class USceneStateObject;
struct FSceneStateEventTemplate;

namespace UE::SceneState::Editor
{

/** Details customization for USceneStateDebugControlsObject */
class FDebugControlsObjectDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FDebugControlsObjectDetails>();
	}

	//~ Begin IDetailCustomization
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	//~ End IDetailCustomization

private:
	void CustomizeEventDetails(IDetailLayoutBuilder& InDetailBuilder);

	TArray<TWeakObjectPtr<USceneStateDebugControlsObject>> DebugControls;
};

} // UE::SceneState::Editor
