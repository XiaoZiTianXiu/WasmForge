// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeEditorTypes.h"
#include "UObject/PropertyAccessUtil.h"

namespace UE::StateTree::Tests
{

struct FStateTreeTest_EditorColorScriptAccess : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FProperty* ColorRefProperty = FindFProperty<FProperty>(FStateTreeEditorColor::StaticStruct(), GET_MEMBER_NAME_CHECKED(FStateTreeEditorColor, ColorRef));
		AITEST_NOT_NULL(TEXT("ColorRef should be reflected"), ColorRefProperty);
		AITEST_FALSE(TEXT("ColorRef should be readable from script, so a state can be pointed at a palette entry"),
			EnumHasAnyFlags(PropertyAccessUtil::CanGetPropertyValue(ColorRefProperty), EPropertyAccessResultFlags::PermissionDenied));
		// Same flags gate Python's set_editor_property applies; the palette entry is never a template.
		AITEST_TRUE(TEXT("ColorRef should be read-only, since it keys the palette set"),
			EnumHasAnyFlags(PropertyAccessUtil::CanSetPropertyValue(ColorRefProperty, PropertyAccessUtil::EditorReadOnlyFlags, /*bOwnerIsTemplate*/false), EPropertyAccessResultFlags::ReadOnly));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_EditorColorScriptAccess, "System.StateTree.EditorColorScriptAccess");

} // namespace UE::StateTree::Tests

#endif // WITH_EDITOR
