// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FJsonObject;
class IDataLinkEditorMenuContext;
class UToolMenu;
struct FJsonObjectWrapper;
struct FToolMenuContext;
template<typename BaseStructT> struct TConstStructView;

namespace UE::DataLinkJsonEditor
{
	void RegisterMenus();

	void PopulateToolbar(UToolMenu* InToolMenu);

	TConstStructView<FJsonObjectWrapper> GetPreviewOutputDataView(const IDataLinkEditorMenuContext& InMenuContext);

	bool CanMakeStructsFromJson(const FToolMenuContext& InMenuContext);

	void MakeStructsFromJson(const FToolMenuContext& InMenuContext);
}
