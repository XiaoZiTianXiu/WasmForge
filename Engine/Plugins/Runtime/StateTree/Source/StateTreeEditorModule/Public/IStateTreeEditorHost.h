// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "IStateTreeEditorHost.generated.h"

namespace UE::StateTreeEditor
{
	class FWorkspaceTabHost;
}

class UStateTree;
class IMessageLogListing;
class IDetailsView;

// Interface required for re-using StateTreeEditor mode across different AssetEditors
class IStateTreeEditorHost : public TSharedFromThis<IStateTreeEditorHost>
{
public:
	IStateTreeEditorHost() = default;
	virtual ~IStateTreeEditorHost() = default;

	virtual FName GetCompilerLogName() const = 0;
	virtual FName GetCompilerTabName() const = 0;
	virtual bool ShouldShowCompileButton() const = 0;
	virtual bool CanToolkitSpawnWorkspaceTab() const = 0;
	virtual bool ShouldCreateDefaultToolkitTab() const = 0;

	// Lets a host handle compilation itself, return true to skip the default StateTree compile.
	virtual bool HandleCompile() { return false; }

	virtual UStateTree* GetStateTree() const = 0;
	virtual FSimpleMulticastDelegate& OnStateTreeChanged() = 0;

	virtual TSharedPtr<IDetailsView> GetAssetDetailsView() = 0;
	virtual TSharedPtr<IDetailsView> GetDetailsView() = 0;
	virtual TSharedPtr<UE::StateTreeEditor::FWorkspaceTabHost> GetTabHost() const = 0;
};

UCLASS(MinimalAPI)
class UStateTreeEditorContext : public UObject
{
	GENERATED_BODY()
public:
	TSharedPtr<IStateTreeEditorHost> EditorHostInterface;
};

