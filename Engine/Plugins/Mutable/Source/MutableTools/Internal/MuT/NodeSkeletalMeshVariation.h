// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeSkeletalMesh.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{
	class NodeSkeletalMeshVariation : public NodeSkeletalMesh
	{
	public:

		Ptr<NodeSkeletalMesh> DefaultSkeletalMesh;

		struct FVariation
		{
			Ptr<NodeSkeletalMesh> SkeletalMesh;
			FString Tag;
		};

		TArray<FVariation> Variations;
		
		
		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeSkeletalMeshVariation() = default;

	private:

		static UE_API FNodeType StaticType;

	};
}

#undef UE_API
