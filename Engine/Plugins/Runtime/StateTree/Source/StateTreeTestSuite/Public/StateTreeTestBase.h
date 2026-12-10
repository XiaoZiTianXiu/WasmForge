// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma  once

#include "AITestsCommon.h"

#include "StateTree.h"
#include "StateTreePropertyBindings.h"

class UStateTreeEditorData;
namespace UE::StateTree::Tests
{
	
/**
 * Base class for StateTree test
 */
struct FStateTreeTestBase : public FAITestBase
{
protected:
	UStateTree& NewStateTree() const;
	static FStateTreePropertyPathBinding MakeBinding(const FGuid& SourceID, const FStringView Source, const FGuid& TargetID, const FStringView Target, const bool bInIsOutputBinding = false);
	static FGameplayTag GetTestTag1();
	static FGameplayTag GetTestTag2();
	static FGameplayTag GetTestTag3();
	static FGameplayTag GetTestTag4();
	static FGameplayTag GetTestTag5();
	static FGameplayTag GetTestTag6();
	FInstancedPropertyBag& GetRootPropertyBag(UStateTreeEditorData& EditorData) const;
};

} // namespace UE::StateTree::Tests