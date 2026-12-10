// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtr.h"

class UUAFRigVMAssetEditorData;
class IDetailLayoutBuilder;

namespace UE::UAF::Editor
{

class FUAFRigVMAssetEditorDataCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

private:
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;

	TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData;
	TWeakPtr<IDetailLayoutBuilder> WeakLayoutBuilder;
};

}
