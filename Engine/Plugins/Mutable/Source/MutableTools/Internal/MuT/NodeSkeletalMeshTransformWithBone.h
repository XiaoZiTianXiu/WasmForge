// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeSkeletalMesh.h"

#include "HAL/Platform.h"
#include "MuT/NodeMatrix.h"
#include "MuR/Ptr.h"
#include "MuT/Node.h"
#include "MuT/NodeLOD.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	class NodeSkeletalMeshTransformWithBone : public NodeSkeletalMesh
	{
	public:
		FName BoneName = NAME_None;
		
		float ThresholdFactor = 0.0f;

		bool bTransformBonePose = false;

		Ptr<NodeSkeletalMesh> Source;

		Ptr<NodeMatrix> MatrixNode;

		// Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }
	
	protected:
		virtual ~NodeSkeletalMeshTransformWithBone() override {}

	private:
		static UE_API FNodeType StaticType;
	};
}


#undef UE_API