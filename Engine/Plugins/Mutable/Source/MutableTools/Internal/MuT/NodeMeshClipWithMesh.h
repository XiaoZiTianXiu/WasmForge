// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/Types.h"
#include "MuT/Node.h"
#include "MuT/NodeMesh.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

    //! This node applies a geometric transform represented by a 4x4 matrix to a mesh
	//! \ingroup model
    class NodeMeshClipWithMesh : public NodeMesh
	{
	public:

		Ptr<NodeMesh> Source;
    	
		Ptr<NodeMesh> ClipMesh;

    	EFaceCullStrategy FaceCullStrategy = EFaceCullStrategy::AllVerticesCulled;
    	
		// Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		inline ~NodeMeshClipWithMesh() = default;

	private:

		static UE_API FNodeType StaticType;

	};


}

#undef UE_API
