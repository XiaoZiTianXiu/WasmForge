// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NodeBool.h"
#include "MuR/Ptr.h"
#include "MuT/NodeSkeletalMesh.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{
	class NodeSkeletalMeshConditional : public NodeSkeletalMesh
	{
	public:

		Ptr<NodeBool> Condition;

		Ptr<NodeSkeletalMesh> True;

		Ptr<NodeSkeletalMesh> False;

	public:
		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeSkeletalMeshConditional() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
