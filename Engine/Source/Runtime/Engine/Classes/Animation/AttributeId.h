// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BoneIndices.h"
#include "UObject/NameTypes.h"

namespace UE
{
	namespace Anim
	{
		static FLazyName BoneAttributeNamespace("bone");
		struct FAttributeId
		{
			FAttributeId(const FName& InName, const FCompactPoseBoneIndex& InCompactBoneIndex) : Namespace(BoneAttributeNamespace.Resolve()), Name(InName), Index(InCompactBoneIndex.GetInt()) {}
			FAttributeId(const FName& InName, int32 InIndex, const FName& InNamespace) : Namespace(InNamespace), Name(InName), Index(InIndex) {}

			FAttributeId() = default;

			bool operator==(const FAttributeId& Other) const
			{
				return Index == Other.Index && Name == Other.Name && Namespace == Other.Namespace;
			}

			int32 GetIndex() const { return Index; }
			const FName& GetName() const { return Name; }
			const FName& GetNamespace() const { return Namespace; }	

			friend inline uint32 GetTypeHash(const FAttributeId& AttributeId)
			{
				return HashCombine(HashCombine(GetTypeHash(AttributeId.Namespace), GetTypeHash(AttributeId.Name)), GetTypeHash(AttributeId.Index));
			}

		protected:
			FName Namespace = NAME_None;
			FName Name = NAME_None;
			int32 Index = INDEX_NONE;
		};
	}
}
