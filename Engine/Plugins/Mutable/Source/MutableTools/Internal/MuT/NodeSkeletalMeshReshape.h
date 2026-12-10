// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NodeSkeletalMesh.h"
#include "MuR/Ptr.h"
#include "MuR/Mesh.h"
#include "MuT/Node.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{
	/** Node that reshapes a base skeletal mesh from a base shape towards a target shape. */
	class NodeSkeletalMeshReshape : public NodeSkeletalMesh
	{
	public:

		Ptr<NodeSkeletalMesh> Base;
		Ptr<NodeSkeletalMesh> BaseShape;
		Ptr<NodeSkeletalMesh> TargetShape;

		bool bReshapeVertices = true;
		bool bRecomputeNormals = false;
		bool bApplyLaplacian = false;
		bool bReshapeSkeleton = false;
		bool bReshapePhysicsVolumes = false;
		bool bReshapeSkeletonInvertSelection = false;
		bool bReshapePhysicsVolumesInvertSelection = false;

		EVertexColorUsage ColorRChannelUsage = EVertexColorUsage::None;
		EVertexColorUsage ColorGChannelUsage = EVertexColorUsage::None;
		EVertexColorUsage ColorBChannelUsage = EVertexColorUsage::None;
		EVertexColorUsage ColorAChannelUsage = EVertexColorUsage::None;

		TArray<FName> BonesToDeform;
		TArray<FName> PhysicsToDeform;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeSkeletalMeshReshape() = default;

	private:

		static UE_API FNodeType StaticType;

	};
}

#undef UE_API
