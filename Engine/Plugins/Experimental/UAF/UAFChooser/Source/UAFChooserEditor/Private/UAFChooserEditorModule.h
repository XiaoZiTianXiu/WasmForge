// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "UObject/TopLevelAssetPath.h"

class SWidget;

namespace UE::UAF::Editor
{
	class IDebugObjectSelector;
}

namespace UE::UAF::ChooserEditor
{

class FModule : public IModuleInterface
{
private:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// Removes bindings whose chooser view has closed, or every binding when bRemoveAll is set
	void UnregisterDebugObjectChangedBindings(bool bRemoveAll);

	FTopLevelAssetPath ChooserClassPath;
	FTopLevelAssetPath ProxyClassPath;
	FTopLevelAssetPath AnimChooserTableClassPath;

	// Workspace debug object selectors outlive this module's chooser views, and the bound lambdas live in this
	// module's code, so the bindings are tracked to be removed when the view closes or the module shuts down
	struct FDebugObjectChangedBinding
	{
		TWeakPtr<Editor::IDebugObjectSelector> DebugObjectSelector;
		TWeakPtr<SWidget> ChooserTableView;
		FDelegateHandle Handle;
	};
	TArray<FDebugObjectChangedBinding> DebugObjectChangedBindings;
};

}
