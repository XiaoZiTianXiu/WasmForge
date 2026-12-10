// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Modules/ModuleInterface.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/WeakObjectPtrTemplates.h"

struct FGraphPanelNodeFactory;
struct FGraphPanelPinConnectionFactory;
struct FGraphPanelPinFactory;

namespace UE::UAF
{
class UUAFAnimTree;
}

namespace UE::UAF::UncookedOnly::AnimTreeGraph
{
enum class ECompileReason : uint8;
}

namespace UE::UAF::AnimNodeEditor
{

class FModule : public IModuleInterface
{
private:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// Registers the anim tree asset as a graph document, along with the graph's visuals and compile status.
	void RegisterAnimTreeGraphEditor();
	void UnregisterAnimTreeGraphEditor();

	// Queues a check of the InputKind asset registry tag of AnimTree for the next tick.
	// The pickers read the input kind from the tag.
	void HandleInputKindChanged(UUAFAnimTree& AnimTree, UncookedOnly::AnimTreeGraph::ECompileReason Reason);

	// Refreshes the InputKind asset registry tag of each queued anim tree whose tag is stale.
	bool CheckAnimTreeRegistryTags(float DeltaTime);

	// Removes the pending check, so that the core ticker holds no binding to this module after shutdown.
	void CancelAnimTreeRegistryTagChecks();

	FTopLevelAssetPath AnimSequenceClassPath;
	FTopLevelAssetPath AnimCompositeClassPath;
	FTopLevelAssetPath BlendSpaceClassPath;
	FTopLevelAssetPath UAFAnimTreeClassPath;
	FTopLevelAssetPath UAFAnimTreeAssetPath;
	FTopLevelAssetPath UAFAnimTreeEdGraphPath;
	FTopLevelAssetPath UAFAnimTreeEdGraphNodePath;

	TSharedPtr<FGraphPanelNodeFactory> AnimTreeNodeFactory;
	TSharedPtr<FGraphPanelPinFactory> AnimTreePinFactory;
	TSharedPtr<FGraphPanelPinConnectionFactory> AnimTreeConnectionFactory;

	TArray<FName> PropertiesToUnregisterOnShutdown;
	TArray<FName> ClassesToUnregisterOnShutdown;

	// Binds HandleInputKindChanged to FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.
	FDelegateHandle InputKindChangedHandle;

	// The anim trees whose asset registry tag the next tick checks.
	TArray<TWeakObjectPtr<UUAFAnimTree>> AnimTreesToCheck;

	// The core ticker entry that runs CheckAnimTreeRegistryTags.
	FTSTicker::FDelegateHandle RegistryTagCheckHandle;
};

}
