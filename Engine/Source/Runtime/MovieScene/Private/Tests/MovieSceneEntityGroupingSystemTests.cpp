// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Map.h"
#include "EntitySystem/MovieSceneEntityGroupingSystem.h"
#include "EntitySystem/MovieSceneEntityIDs.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneTestObjects.h"
#include "Templates/Tuple.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace UE::MovieScene::Private::GroupingSystemTests
{

/** Groups by bound object and property name, the same way the property instantiator does */
struct FObjectPropertyGroupingPolicy
{
	using GroupKeyType = TTuple<UObject*, FName>;

	bool GetGroupKey(UObject* Object, FName PropertyName, GroupKeyType& OutGroupKey)
	{
		OutGroupKey = MakeTuple(Object, PropertyName);
		return true;
	}

	bool OnObjectsReplaced(GroupKeyType& InOutKey, const TMap<UObject*, UObject*>& ReplacementMap)
	{
		if (UObject* const* Replacement = ReplacementMap.Find(InOutKey.Key))
		{
			InOutKey.Key = *Replacement;
			return true;
		}
		return false;
	}
};

/** Exposes the handler's key maps so the tests can set up and inspect groups without running a linker */
struct FTestGroupingHandler : TEntityGroupingHandler<FObjectPropertyGroupingPolicy, UObject*, FName>
{
	using Super = TEntityGroupingHandler<FObjectPropertyGroupingPolicy, UObject*, FName>;
	using FGroupKey = FObjectPropertyGroupingPolicy::GroupKeyType;

	FTestGroupingHandler()
		: Super(FObjectPropertyGroupingPolicy(), TComponentTypeID<UObject*>(), TComponentTypeID<FName>())
	{
	}

	void AddGroup(const FGroupKey& Key, int32 GroupIndex)
	{
		GroupKeyToIndex.Add(Key, GroupIndex);
		IndexToGroupKey.Add(GroupIndex, Key);
	}

	const int32* FindKeyOwner(const FGroupKey& Key) const
	{
		return GroupKeyToIndex.Find(Key);
	}

	const FGroupKey* FindGroupKey(int32 GroupIndex) const
	{
		return IndexToGroupKey.Find(GroupIndex);
	}

	bool IsEmpty() const
	{
		return GroupKeyToIndex.IsEmpty() && IndexToGroupKey.IsEmpty() && SharedKeyGroups.IsEmpty();
	}
};

bool IsKeyOwnedBy(const FTestGroupingHandler& Handler, const FTestGroupingHandler::FGroupKey& Key, int32 GroupIndex)
{
	const int32* Owner = Handler.FindKeyOwner(Key);
	return Owner && *Owner == GroupIndex;
}

bool HasGroupKey(const FTestGroupingHandler& Handler, int32 GroupIndex, const FTestGroupingHandler::FGroupKey& Key)
{
	const FTestGroupingHandler::FGroupKey* GroupKey = Handler.FindGroupKey(GroupIndex);
	return GroupKey && *GroupKey == Key;
}

} // namespace UE::MovieScene::Private::GroupingSystemTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneEntityGroupingReplaceObjectTest,
		"System.Engine.Sequencer.EntitySystem.Grouping.ReplaceObject",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneEntityGroupingReplaceObjectTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Private::GroupingSystemTests;

	UObject* OldObject = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ReplacementObject = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	const FName PropertyName("RenderOpacity");

	FTestGroupingHandler Handler;
	Handler.AddGroup(MakeTuple(OldObject, PropertyName), 0);

	TMap<UObject*, UObject*> ReplacementMap;
	ReplacementMap.Add(OldObject, ReplacementObject);
	Handler.OnObjectsReplaced(ReplacementMap);

	TestNull(TEXT("The old key is released"), Handler.FindKeyOwner(MakeTuple(OldObject, PropertyName)));
	TestTrue(TEXT("The new key maps to the existing group"), IsKeyOwnedBy(Handler, MakeTuple(ReplacementObject, PropertyName), 0));
	TestTrue(TEXT("The group uses the new key"), HasGroupKey(Handler, 0, MakeTuple(ReplacementObject, PropertyName)));

	Handler.OnGroupIndexFreed(0);
	TestTrue(TEXT("Freeing the group releases its key"), Handler.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneEntityGroupingReplaceObjectCollisionTest,
		"System.Engine.Sequencer.EntitySystem.Grouping.ReplaceObjectCollision",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneEntityGroupingReplaceObjectCollisionTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Private::GroupingSystemTests;

	UObject* OldObject = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ReplacementObject = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	const FName PropertyName("RenderOpacity");

	TMap<UObject*, UObject*> ReplacementMap;
	ReplacementMap.Add(OldObject, ReplacementObject);

	// The replacement object already has its own group for the same property when the old object is replaced.
	// Free the two groups in both orders.
	for (const bool bFreeReplacedGroupFirst : { true, false })
	{
		FTestGroupingHandler Handler;
		Handler.AddGroup(MakeTuple(OldObject, PropertyName), 0);
		Handler.AddGroup(MakeTuple(ReplacementObject, PropertyName), 1);

		Handler.OnObjectsReplaced(ReplacementMap);

		TestNull(TEXT("The old key is released"), Handler.FindKeyOwner(MakeTuple(OldObject, PropertyName)));
		TestTrue(TEXT("The new key stays with the group that already owned it"), IsKeyOwnedBy(Handler, MakeTuple(ReplacementObject, PropertyName), 1));
		TestTrue(TEXT("The replaced group uses the new key"), HasGroupKey(Handler, 0, MakeTuple(ReplacementObject, PropertyName)));
		TestTrue(TEXT("The owning group keeps its key"), HasGroupKey(Handler, 1, MakeTuple(ReplacementObject, PropertyName)));

		if (bFreeReplacedGroupFirst)
		{
			Handler.OnGroupIndexFreed(0);
			TestTrue(TEXT("Freeing the sharing group leaves the owner in place"), IsKeyOwnedBy(Handler, MakeTuple(ReplacementObject, PropertyName), 1));
			Handler.OnGroupIndexFreed(1);
		}
		else
		{
			Handler.OnGroupIndexFreed(1);
			TestTrue(TEXT("Freeing the owner hands the key to the sharing group"), IsKeyOwnedBy(Handler, MakeTuple(ReplacementObject, PropertyName), 0));
			Handler.OnGroupIndexFreed(0);
		}
		TestTrue(TEXT("Freeing both groups releases every key"), Handler.IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneEntityGroupingReplaceObjectChainTest,
		"System.Engine.Sequencer.EntitySystem.Grouping.ReplaceObjectChain",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneEntityGroupingReplaceObjectChainTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Private::GroupingSystemTests;

	UObject* ObjectA = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ObjectB = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ObjectC = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	const FName PropertyName("RenderOpacity");

	FTestGroupingHandler Handler;
	Handler.AddGroup(MakeTuple(ObjectA, PropertyName), 0);
	Handler.AddGroup(MakeTuple(ObjectB, PropertyName), 1);

	TMap<UObject*, UObject*> ReplacementMap;
	ReplacementMap.Add(ObjectA, ObjectB);
	ReplacementMap.Add(ObjectB, ObjectC);
	Handler.OnObjectsReplaced(ReplacementMap);

	TestNull(TEXT("The first key is released"), Handler.FindKeyOwner(MakeTuple(ObjectA, PropertyName)));
	TestTrue(TEXT("The first group owns the middle key"), IsKeyOwnedBy(Handler, MakeTuple(ObjectB, PropertyName), 0));
	TestTrue(TEXT("The second group owns the last key"), IsKeyOwnedBy(Handler, MakeTuple(ObjectC, PropertyName), 1));
	TestTrue(TEXT("The first group uses the middle key"), HasGroupKey(Handler, 0, MakeTuple(ObjectB, PropertyName)));
	TestTrue(TEXT("The second group uses the last key"), HasGroupKey(Handler, 1, MakeTuple(ObjectC, PropertyName)));

	Handler.OnGroupIndexFreed(1);
	Handler.OnGroupIndexFreed(0);
	TestTrue(TEXT("Freeing both groups releases every key"), Handler.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneEntityGroupingReplaceObjectsWithNullTest,
		"System.Engine.Sequencer.EntitySystem.Grouping.ReplaceObjectsWithNull",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneEntityGroupingReplaceObjectsWithNullTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Private::GroupingSystemTests;

	// The Blueprint reinstancer replaces subobjects it cannot match with null, so several animated objects
	// can end up with the same key.
	UObject* ObjectA = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ObjectB = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ObjectC = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	const FName PropertyName("RenderOpacity");

	FTestGroupingHandler Handler;
	Handler.AddGroup(MakeTuple(ObjectA, PropertyName), 0);
	Handler.AddGroup(MakeTuple(ObjectB, PropertyName), 1);
	Handler.AddGroup(MakeTuple(ObjectC, PropertyName), 2);

	TMap<UObject*, UObject*> ReplacementMap;
	ReplacementMap.Add(ObjectA, nullptr);
	ReplacementMap.Add(ObjectB, nullptr);
	ReplacementMap.Add(ObjectC, nullptr);
	Handler.OnObjectsReplaced(ReplacementMap);

	const FTestGroupingHandler::FGroupKey NullKey = MakeTuple(static_cast<UObject*>(nullptr), PropertyName);
	const int32* NullKeyOwner = Handler.FindKeyOwner(NullKey);
	TestNotNull(TEXT("One group owns the null key"), NullKeyOwner);
	for (int32 GroupIndex = 0; GroupIndex < 3; ++GroupIndex)
	{
		TestTrue(TEXT("Every group uses the null key"), HasGroupKey(Handler, GroupIndex, NullKey));
	}

	// Free the owning group in the middle so that one shared group is freed before it and one after it.
	const int32 OwnerGroupIndex = NullKeyOwner ? *NullKeyOwner : 0;
	const int32 FirstSharedGroupIndex = (OwnerGroupIndex + 1) % 3;
	const int32 SecondSharedGroupIndex = (OwnerGroupIndex + 2) % 3;
	Handler.OnGroupIndexFreed(FirstSharedGroupIndex);
	TestTrue(TEXT("Freeing a sharing group leaves the owner in place"), IsKeyOwnedBy(Handler, NullKey, OwnerGroupIndex));
	Handler.OnGroupIndexFreed(OwnerGroupIndex);
	TestTrue(TEXT("Freeing the owner hands the key to the remaining group"), IsKeyOwnedBy(Handler, NullKey, SecondSharedGroupIndex));
	Handler.OnGroupIndexFreed(SecondSharedGroupIndex);
	TestTrue(TEXT("Freeing every group releases every key"), Handler.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneEntityGroupingReplaceSharedKeyTest,
		"System.Engine.Sequencer.EntitySystem.Grouping.ReplaceSharedKey",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneEntityGroupingReplaceSharedKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Private::GroupingSystemTests;

	UObject* ObjectA = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ObjectB = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	UObject* ObjectC = NewObject<UTestMovieSceneSection>(GetTransientPackage());
	const FName PropertyName("RenderOpacity");

	// Group 0 is added first so that it is visited before the owning group 1.
	FTestGroupingHandler Handler;
	Handler.AddGroup(MakeTuple(ObjectA, PropertyName), 0);
	Handler.AddGroup(MakeTuple(ObjectB, PropertyName), 1);

	TMap<UObject*, UObject*> FirstReplacementMap;
	FirstReplacementMap.Add(ObjectA, ObjectB);
	Handler.OnObjectsReplaced(FirstReplacementMap);
	TestTrue(TEXT("Group 1 owns the shared key"), IsKeyOwnedBy(Handler, MakeTuple(ObjectB, PropertyName), 1));

	TMap<UObject*, UObject*> SecondReplacementMap;
	SecondReplacementMap.Add(ObjectB, ObjectC);
	Handler.OnObjectsReplaced(SecondReplacementMap);

	TestNull(TEXT("The shared key is released"), Handler.FindKeyOwner(MakeTuple(ObjectB, PropertyName)));
	TestTrue(TEXT("The owner of the shared key owns its replacement"), IsKeyOwnedBy(Handler, MakeTuple(ObjectC, PropertyName), 1));
	TestTrue(TEXT("The sharing group uses the replacement key"), HasGroupKey(Handler, 0, MakeTuple(ObjectC, PropertyName)));

	Handler.OnGroupIndexFreed(1);
	TestTrue(TEXT("Freeing the owner hands the key to the sharing group"), IsKeyOwnedBy(Handler, MakeTuple(ObjectC, PropertyName), 0));
	Handler.OnGroupIndexFreed(0);
	TestTrue(TEXT("Freeing both groups releases every key"), Handler.IsEmpty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
