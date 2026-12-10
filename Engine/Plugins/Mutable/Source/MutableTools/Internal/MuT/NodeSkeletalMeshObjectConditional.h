// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeSkeletalMeshObject.h"
#include "MuT/NodeBool.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** This node selects an output Skeletal Mesh Object between two options based on a boolean condition. */
	class NodeSkeletalMeshObjectConditional : public NodeSkeletalMeshObject
	{
	public:

		Ptr<NodeBool> Condition;

		Ptr<NodeSkeletalMeshObject> True;

		Ptr<NodeSkeletalMeshObject> False;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeSkeletalMeshObjectConditional() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
