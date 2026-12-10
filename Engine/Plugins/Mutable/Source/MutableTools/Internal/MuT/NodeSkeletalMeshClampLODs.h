// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeSkeletalMesh.h"

#include "MuR/Operations.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	/** This node restricts the range of LODs generated for a Skeletal Mesh to the ones between the
	  * min and the max LOD indices, both included. */
	class NodeSkeletalMeshClampLODs : public NodeSkeletalMesh
	{
	public:

		Ptr<NodeSkeletalMesh> Source;

		/** First LOD index of the resulting range. It is included in it. */
		uint8 MinLODIndex = 0;

		/** Last LOD index of the resulting range. It is included in it. */
		uint8 MaxLODIndex = MUTABLE_MAX_LOD_INDEX;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeSkeletalMeshClampLODs() override = default;

	private:

		static UE_API FNodeType StaticType;

	};
}


#undef UE_API
