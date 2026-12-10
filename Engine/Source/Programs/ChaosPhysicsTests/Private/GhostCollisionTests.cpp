// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CoreMinimal.h"
#include "Chaos/Box.h"
#include "Chaos/Core.h"
#include "Chaos/ImplicitObject.h"
#include "Chaos/Collision/ContactPoint.h"
#include "Chaos/Collision/PBDCollisionConstraint.h"
#include "Chaos/TriangleMeshImplicitObject.h"
#include "ChaosTestHarness.h"

// For testing: uncomment to confirm test fails without the fix
//#define CHECK_TEST_FAILS_WITHOUT_FIX
#ifdef CHECK_TEST_FAILS_WITHOUT_FIX
#include "ScopedCVar.h"
#endif

namespace Chaos
{
	namespace Collisions
	{
		void ConstructPlanarConvexTriMeshOneShotManifold(
			const FImplicitObject& Convex,
			const FRigidTransform3& ConvexTransform,
			const FImplicitObject& InMesh,
			const FRigidTransform3& MeshTransform,
			FPBDCollisionConstraint& Constraint);
	}
}

// Regression test for prevention of ghost collisions between boxes and on long shared triangle mesh edges.
//
// Reproducing case involves two long adjacent and near-coplanar triangles sharing an internal edge. On such a long edge
// an EdgeEdge contact whose position lands just-interior can be mis-categorized as FaceInterior by GetTriangleEdgeVerticesAtPosition()
// in FMeshContactGenerator::AddTriangleContacts(), so FMeshContactGenerator::FixContactNormal() can't detect it as edge contact and the contact's
// undesired sideways normal from the edge /edge collision survives, leading to ghost collisions (snagging behavior).
// The fix (see cvar "p.Chaos.MeshContactGenerator.GuaranteeEdgeContactClassification") ensures truthful edge classification by surfacing information from
// the underlying intersection function and effectively prevents ghost collisions in this case either via re-orientation of the normal to align it with one of the triangle face normals,
// or by disabling the contact (if it's too far out of the face normal fan; see cvar "p.Chaos.Collision.MeshContactNormalRejectionThreshold").
//
TEST_CASE("GhostCollisionTests - Box vs. Triangle Mesh - Needle Triangles with Shared Edge", "[Chaos][Collision][unit]")
{
	using namespace Chaos;

#ifdef CHECK_TEST_FAILS_WITHOUT_FIX
	FCVarScopeGuard PinGuarantee(TEXT("p.Chaos.MeshContactGenerator.GuaranteeEdgeContactClassification"), 0);
#endif

	// Create the problematic mesh portion: two triangles with a long internal, shared edge
	FTriangleMeshImplicitObject::ParticlesType P(
		{
			{   0.0000f,    0.0000f,   0.0000f},	// 0  v11 (shared edge)
			{ 182.7453f, -209.9289f,  47.7746f},	// 1  v12 (shared edge)
			{  29.4446f, -223.1344f,   0.0000f},	// 2  v2
			{ 151.4750f,   27.1391f,  47.7746f}		// 3  v3
		});
	TArray<TVec3<int32>> Indices;
	Indices.Emplace(1, 0, 2);	// tri32 (v12,v11,v2) N=(-0.294,-0.039,0.955)
	Indices.Emplace(0, 1, 3);	// tri34 (v11,v12,v3) shares edge 0-1, near-coplanar
	TArray<uint16> Materials;
	Materials.Emplace(0);
	Materials.Emplace(0);

	const FImplicitObjectPtr ImplicitObjectRef = new FTriangleMeshImplicitObject(MoveTemp(P), MoveTemp(Indices), MoveTemp(Materials));
	const FTriangleMeshImplicitObject* TriMesh = ImplicitObjectRef->GetObject<FTriangleMeshImplicitObject>();
	const FRigidTransform3 TriMeshTM = FRigidTransform3::Identity;

	FTriangle Tri0; int32 TV0, TV1, TV2;
	TriMesh->GetTransformedTriangle(0, TriMeshTM, Tri0, TV0, TV1, TV2);
	// Triangle face normal (Note: both triangles are near-coplanar)
	const FVec3 FaceNormal = Tri0.GetNormal();

	// Box resting on the shared internal edge such that the
	// box-vs-edge EdgeEdge contact position lands just-interior on the long edge. Without the
	// fix this is mis-categorized FaceInterior and FixContactNormal leaves a tilted (sideways) normal, resulting in
	// a ghost collision. With the fix it is classified as an edge and clamped to the adjacent face normal.
	const FImplicitBox3 Box(FVec3(-50, -50, -50), FVec3(50, 50, 50));
	const FRigidTransform3 BoxTM(FVec3(91.37f, -104.96f, 68.89f), FRotation3::Identity);

	FPBDCollisionConstraint Constraint;
	Collisions::ConstructPlanarConvexTriMeshOneShotManifold(Box, BoxTM, *TriMesh, TriMeshTM, Constraint);

	// Inspect the manifold: every internal-edge (EdgeEdge) contact must have a normal within the fan
	// of the two near-coplanar adjacent faces, i.e. roughly the face normal. The pre-fix bug leaves a tilted
	// (sideways) normal on such contacts. Mesh is at identity, so ShapeContactNormal is the world normal.
	int32 NumEdgeContacts = 0;
	for (int32 i = 0; i < Constraint.NumManifoldPoints(); ++i)
	{
		const FContactPointf& CP = Constraint.GetManifoldPoint(i).ContactPoint;
		if (CP.ContactType != EContactPointType::EdgeEdge)
		{
			continue;
		}
		// else:

		++NumEdgeContacts;
		const FReal Dot = FVec3::DotProduct(FVec3(CP.ShapeContactNormal), FaceNormal);
		CAPTURE(i, CP.ShapeContactNormal.X, CP.ShapeContactNormal.Y, CP.ShapeContactNormal.Z, Dot);
		// Fan of the two near-coplanar faces is ~0 wide, so a correctly classified edge normal must be roughly the face normal.
		// Pre-fix ("p.Chaos.MeshContactGenerator.GuaranteeEdgeContactClassification 0") the normal is >~20 deg off (dot < ~0.93) and this fails.
		CHECK(Dot > 0.99);
	}

	// Expect at least one internal edge contact.
	CHECK(NumEdgeContacts > 0);
}
