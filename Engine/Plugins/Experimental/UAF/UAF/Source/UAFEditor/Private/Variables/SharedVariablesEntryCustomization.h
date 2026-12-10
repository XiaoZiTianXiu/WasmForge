// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"

class UUAFRigVMAssetEditorData;
class UUAFSharedVariablesEntry;
class IDetailCategoryBuilder;
class IDetailLayoutBuilder;
class SWidget;

namespace UE::UAF::Editor
{

class FSharedVariablesEntryCustomization : public IDetailCustomization
{
friend class FUAFRigVMAssetEditorDataCustomization;
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	static void RegisterToolMenus();

protected:
	static void BuildSharedVariableReferencesCategory(IDetailCategoryBuilder& Category, TConstArrayView<UUAFRigVMAssetEditorData*> EditorDatas, TConstArrayView<FSoftObjectPath> FocusedEntryPaths, TWeakPtr<IDetailLayoutBuilder> WeakLayoutBuilder);

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;

	static TSharedRef<SWidget> BuildPillWidget(const UUAFSharedVariablesEntry* Entry, bool bIsFocused);
	static TSharedRef<SWidget> BuildAddPicker(TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData);
	static void OnRemoveReferenceClicked(TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData, FSoftObjectPath ReferencePath, TWeakPtr<IDetailLayoutBuilder> WeakLayoutBuilder);

	TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData;
	TWeakPtr<IDetailLayoutBuilder> WeakLayoutBuilder;

	static FName AddSharedVariablesContextMenuName;
};

}
