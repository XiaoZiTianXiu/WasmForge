// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NodeMaterial.h"
#include "NodeSkeletalMesh.h"
#include "HAL/Platform.h"
#include "MuR/Ptr.h"
#include "MuT/Node.h"
#include "MuT/NodeAnimClass.h"
#include "MuT/NodeLOD.h"


#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	class NodeSkeletalMeshModify : public NodeSkeletalMesh
	{
	public:

		// A single material slot override. The slot is targeted either by name or by index.
		struct FSlotMaterial
		{
			// Slot name to override. Used when SlotIndex is INDEX_NONE.
			FName SlotName;

			// Slot index to override. INDEX_NONE means target the slot by SlotName instead.
			int32 SlotIndex = INDEX_NONE;

			// Material assigned to the targeted slot. Null leaves the material of the slot unchanged.
			Ptr<NodeMaterial> Material;

			// Overlay material assigned to the targeted slot. Null leaves the overlay material of the slot unchanged.
			Ptr<NodeMaterial> OverlayMaterial;
		};

		// Skeletal mesh whose slots we want to override
		Ptr<NodeSkeletalMesh> SkeletalMesh;

		// Overlay material of the mesh. Null leaves it unchanged.
		Ptr<NodeMaterial> OverlayMaterial;

		// List of slot overrides. Each entry targets a slot by name or by index and assigns it a Material, an Overlay Material or both.
		TArray<FSlotMaterial> SlotMaterials;

		// Replaces the Post Process Anim Blueprint of the skeletal mesh when set.
		Ptr<NodeAnimClass> PostProcessAnimClass;

		// Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }
	
	protected:
		virtual ~NodeSkeletalMeshModify() override {}

	private:
		static UE_API FNodeType StaticType;
	};
}


#undef UE_API