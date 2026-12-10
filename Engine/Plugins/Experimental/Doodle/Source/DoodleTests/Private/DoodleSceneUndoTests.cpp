// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "DoodlePrimitiveTestUtils.h"
#include "DoodleScene.h"
#include "DoodleSceneChange.h"
#include "DoodleSceneFunctions.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/Change.h"
#include "Misc/Guid.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Doodle
{
namespace Tests
{
namespace Private
{
namespace
{

bool AreScenesIdentical(const FDoodleScene& InScene, const FDoodleScene& InOtherScene)
{
	return FDoodleScene::StaticStruct()->CompareScriptStruct(&InScene, &InOtherScene, PPF_None);
}

FDoodleScene MakeScene()
{
	FDoodleScene Scene;
	Scene.Lines = MakeLines();
	Scene.FreeLines = MakeFreeLines();
	Scene.Lassos = MakeLassos();
	Scene.Ellipses = MakeEllipses();
	Scene.Rectangles = MakeRectangles();
	Scene.Triangles = MakeTriangles();
	Scene.Arrows = MakeArrows();
	Scene.MarkDirty();
	return Scene;
}

} // Anonymous namespace
} // Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleSceneChangeTest, "VirtualProduction.Doodle.Scene.Change", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleSceneChangeTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	UDoodleSceneObject* const SceneObject = NewObject<UDoodleSceneObject>(GetTransientPackage());
	SceneObject->GetSceneMutable() = Private::MakeScene();

	const FDoodleScene SceneBefore = SceneObject->GetScene();
	FSceneChange Change(CopyTemp(SceneBefore));

	TSet<FGuid> PrimitiveIds;
	PrimitiveIds.Add(SceneBefore.Lines.GetPrimitiveIds()[0]);
	PrimitiveIds.Add(SceneBefore.FreeLines.GetPrimitiveIds()[0]);

	// Several modifications after storing the change, like when moving a selection
	FDoodleScene& Scene = SceneObject->GetSceneMutable();
	OffsetPrimitives(Scene, FScenePrimitiveIndices::Find(Scene, PrimitiveIds), FVector2f(10.f, 20.f));
	Scene.MarkDirty();

	const FDoodleScene SceneAfter = SceneObject->GetScene();
	bResult &= TestFalse(TEXT("Modifications changed the scene"), Private::AreScenesIdentical(SceneAfter, SceneBefore));

	const TUniquePtr<FChange> RedoChange = Change.Execute(SceneObject);
	bResult &= TestTrue(TEXT("Executing the undo change restores the stored scene"), Private::AreScenesIdentical(SceneObject->GetScene(), SceneBefore));
	if (!TestTrue(TEXT("Executing the undo change returns a valid redo change"), RedoChange.IsValid()))
	{
		return false;
	}

	const TUniquePtr<FChange> UndoChange = RedoChange->Execute(SceneObject);
	bResult &= TestTrue(TEXT("Executing the redo change restores the modified scene"), Private::AreScenesIdentical(SceneObject->GetScene(), SceneAfter));
	if (!TestTrue(TEXT("Executing the redo change returns a valid undo change"), UndoChange.IsValid()))
	{
		return false;
	}

	bResult &= TestTrue(TEXT("Executing the change without an object returns a valid opposite change"), UndoChange->Execute(nullptr).IsValid());
	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
