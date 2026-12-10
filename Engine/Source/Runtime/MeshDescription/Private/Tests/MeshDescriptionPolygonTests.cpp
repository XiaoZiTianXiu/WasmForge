// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshDescription.h"
#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Templates/Function.h"
#include "Tests/EnsureScope.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MeshDescription::Private
{
	constexpr EAutomationTestFlags PolygonTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** Creates a unit quad with four vertex instances in the given mesh and returns the vertex instance IDs. */
	static TArray<FVertexInstanceID> CreateQuadVertexInstances(FMeshDescription& MeshDescription)
	{
		const FVector3f Positions[4] =
		{
			FVector3f(0.0f, 0.0f, 0.0f),
			FVector3f(1.0f, 0.0f, 0.0f),
			FVector3f(1.0f, 1.0f, 0.0f),
			FVector3f(0.0f, 1.0f, 0.0f)
		};

		TVertexAttributesRef<FVector3f> VertexPositions = MeshDescription.GetVertexPositions();

		TArray<FVertexInstanceID> VertexInstanceIDs;
		for (const FVector3f& Position : Positions)
		{
			const FVertexID VertexID = MeshDescription.CreateVertex();
			VertexPositions[VertexID] = Position;
			VertexInstanceIDs.Add(MeshDescription.CreateVertexInstance(VertexID));
		}
		return VertexInstanceIDs;
	}

	/**
	 * Lets every ensure fire again. An ensure reports once per call site and process, so without this a duplicate
	 * group reference would go unnoticed if the same ensure had already fired earlier in the session.
	 */
	static void ResetEnsureStateForTest()
	{
		IConsoleObject* ConsoleObject = IConsoleManager::Get().FindConsoleObject(TEXT("core.ResetEnsureState"));
		if (IConsoleCommand* ResetCommand = ConsoleObject ? ConsoleObject->AsCommand() : nullptr)
		{
			ResetCommand->Execute(TArray<FString>(), nullptr, *GLog);
		}
	}
}

/**
 * Regression test for UE-411080: rebuilding a polygon's triangles (SetPolygonVertexInstances / ReversePolygonFacing)
 * must not register the polygon a second time in its polygon group index.
 *
 * The indexer rejects a duplicate reference without changing its count, so the group counts alone cannot detect the
 * regression. Each regenerating call is therefore also checked for the duplicate-reference ensure it would trigger.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshDescriptionPolygonRetriangulateKeepsGroupIndexTest, TEXT("System.MeshDescription.Polygon.RetriangulateKeepsGroupIndex"), UE::MeshDescription::Private::PolygonTestFlags)
bool FMeshDescriptionPolygonRetriangulateKeepsGroupIndexTest::RunTest(const FString& Parameters)
{
	using namespace UE::MeshDescription::Private;

	auto RunWithoutEnsure = [this](const TCHAR* What, TFunctionRef<void()> Operation)
	{
		ResetEnsureStateForTest();
		FEnsureScope EnsureScope;
		Operation();
		TestEqual(FString::Printf(TEXT("No ensure fired during %s"), What), EnsureScope.GetCount(), 0);
	};

	FMeshDescription MeshDescription;

	const FPolygonGroupID GroupA = MeshDescription.CreatePolygonGroup();
	const FPolygonGroupID GroupB = MeshDescription.CreatePolygonGroup();

	const TArray<FVertexInstanceID> VertexInstanceIDs = CreateQuadVertexInstances(MeshDescription);
	FPolygonID PolygonID;
	RunWithoutEnsure(TEXT("CreatePolygon"), [&MeshDescription, &PolygonID, GroupA, &VertexInstanceIDs]()
	{
		PolygonID = MeshDescription.CreatePolygon(GroupA, VertexInstanceIDs);
	});

	TestEqual(TEXT("Polygon group A has one polygon after CreatePolygon"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 1);
	TestEqual(TEXT("Polygon has two triangles after CreatePolygon"), MeshDescription.GetPolygonTriangles(PolygonID).Num(), 2);

	// Same vertex instances again: this path used to re-add the polygon to the group and trip the duplicate-reference ensure.
	RunWithoutEnsure(TEXT("SetPolygonVertexInstances"), [&MeshDescription, PolygonID, &VertexInstanceIDs]()
	{
		MeshDescription.SetPolygonVertexInstances(PolygonID, VertexInstanceIDs);
	});
	TestEqual(TEXT("Polygon group A still has one polygon after SetPolygonVertexInstances"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 1);
	TestEqual(TEXT("Polygon still has two triangles after SetPolygonVertexInstances"), MeshDescription.GetPolygonTriangles(PolygonID).Num(), 2);

	RunWithoutEnsure(TEXT("ReversePolygonFacing"), [&MeshDescription, PolygonID]()
	{
		MeshDescription.ReversePolygonFacing(PolygonID);
	});
	TestEqual(TEXT("Polygon group A still has one polygon after ReversePolygonFacing"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 1);
	TestEqual(TEXT("Polygon still has two triangles after ReversePolygonFacing"), MeshDescription.GetPolygonTriangles(PolygonID).Num(), 2);
	TestEqual(TEXT("Polygon group A still has two triangles after ReversePolygonFacing"), MeshDescription.GetNumPolygonGroupTriangles(GroupA), 2);

	RunWithoutEnsure(TEXT("ReverseAllPolygonFacing"), [&MeshDescription]()
	{
		MeshDescription.ReverseAllPolygonFacing();
	});
	TestEqual(TEXT("Polygon group A still has one polygon after ReverseAllPolygonFacing"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 1);

	RunWithoutEnsure(TEXT("ComputePolygonTriangulation"), [&MeshDescription, PolygonID]()
	{
		MeshDescription.ComputePolygonTriangulation(PolygonID);
	});
	TestEqual(TEXT("Polygon group A still has one polygon after ComputePolygonTriangulation"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 1);

	// Moving the polygon to another group and then re-triangulating must follow the polygon to the new group.
	MeshDescription.SetPolygonPolygonGroup(PolygonID, GroupB);
	RunWithoutEnsure(TEXT("SetPolygonVertexInstances after group change"), [&MeshDescription, PolygonID, &VertexInstanceIDs]()
	{
		MeshDescription.SetPolygonVertexInstances(PolygonID, VertexInstanceIDs);
	});
	TestEqual(TEXT("Polygon group A is empty after moving polygon to group B"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 0);
	TestEqual(TEXT("Polygon group B has one polygon after moving polygon to group B"), MeshDescription.GetNumPolygonGroupPolygons(GroupB), 1);
	TestEqual(TEXT("Polygon reports group B"), MeshDescription.GetPolygonPolygonGroup(PolygonID), GroupB);
	TestEqual(TEXT("Polygon group B has two triangles"), MeshDescription.GetNumPolygonGroupTriangles(GroupB), 2);

	// Deleting a polygon and recreating it with the same ID in a different group must land it in exactly that group.
	MeshDescription.DeletePolygon(PolygonID);
	TestEqual(TEXT("Polygon group B is empty after DeletePolygon"), MeshDescription.GetNumPolygonGroupPolygons(GroupB), 0);

	RunWithoutEnsure(TEXT("CreatePolygonWithID"), [&MeshDescription, PolygonID, GroupA, &VertexInstanceIDs]()
	{
		MeshDescription.CreatePolygonWithID(PolygonID, GroupA, VertexInstanceIDs);
	});
	TestEqual(TEXT("Polygon group A has one polygon after CreatePolygonWithID"), MeshDescription.GetNumPolygonGroupPolygons(GroupA), 1);
	TestEqual(TEXT("Polygon group B is still empty after CreatePolygonWithID"), MeshDescription.GetNumPolygonGroupPolygons(GroupB), 0);
	TestEqual(TEXT("Recreated polygon reports group A"), MeshDescription.GetPolygonPolygonGroup(PolygonID), GroupA);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
