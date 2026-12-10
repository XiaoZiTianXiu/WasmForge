// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/Promises/Derivation/RigPromisePostConstructDerivation.h"

#include "ControlRig.h"
#include "ModularRig.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"

namespace UE::ControlRigEditor::Promises::Private
{
	/** Derives the promise a static element yields, covering exactly one element and carrying no spawn site. */
	[[nodiscard]] static FRigPromise DeriveStaticPromise(
		const URigHierarchy& InHierarchy,
		const FRigBaseElement& InElement)
	{
		FRigPromise Promise;
		Promise.Key.ID = UE::ControlRig::Promises::FindStaticElementPromiseID(InHierarchy, InElement.GetKey());
		Promise.Label = InElement.GetFName();
		Promise.ElementType = InElement.GetType();
		Promise.MinCount = 1;
		Promise.MaxCount = 1;

		return Promise;
	}
}

namespace UE::ControlRigEditor::Promises
{
	FRigPromisePostConstructDerivation::FRigPromisePostConstructDerivation(const UControlRig& InConstructedRig)
		: ConstructedRig(InConstructedRig)
	{
	}

	FRigPromisePostConstructDerivationResult FRigPromisePostConstructDerivation::Compute() const
	{
		using namespace UE::ControlRigEditor::Promises::Private;

		FRigPromisePostConstructDerivationResult Result;

		const URigHierarchy* const Hierarchy = ConstructedRig.GetHierarchy();
		if (!Hierarchy)
		{
			return Result;
		}

		// A rig module's static elements aren't promised for now.
		if (ConstructedRig.IsRigModule())
		{
			return Result;
		}

		const bool bIsModularRig = ConstructedRig.IsModularRig();

		for (const FRigBaseElement* const Element : Hierarchy->GetElements())
		{
			if (!Element || !UE::ControlRig::Promises::IsPromisableElementType(Element->GetType()))
			{
				continue;
			}

			if (Element->IsProcedural())
			{
				continue;
			}

			// A module's own static elements aren't promised, so a modular rig passes over them too.
			const bool bOwnedByModule =
				bIsModularRig &&
				!Hierarchy->GetNameMetadata(Element->GetKey(), URigHierarchy::ModuleMetadataName, NAME_None).IsNone();
			if (bOwnedByModule)
			{
				continue;
			}

			Result.Promises.Add(DeriveStaticPromise(*Hierarchy, *Element));
		}

		return Result;
	}
}
