// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraitInterfaces/IAttributeProvider.h"

#include "TraitCore/ExecutionContext.h"

namespace UE::UAF
{
	AUTO_REGISTER_ANIM_TRAIT_INTERFACE(IAttributeProvider)

#if WITH_EDITOR
	const FText& IAttributeProvider::GetDisplayName() const
	{
		static FText InterfaceName = NSLOCTEXT("TraitInterfaces", "TraitInterface_IAttributeProvider_Name", "AttributeProvider");
		return InterfaceName;
	}
	const FText& IAttributeProvider::GetDisplayShortName() const
	{
		static FText InterfaceShortName = NSLOCTEXT("TraitInterfaces", "TraitInterface_IAttributeProvider_ShortName", "ATP");
		return InterfaceShortName;
	}
#endif // WITH_EDITOR

	FOnExtractRootMotionAttribute IAttributeProvider::GetOnExtractRootMotionAttribute(FExecutionContext& Context, const TTraitBinding<IAttributeProvider>& Binding) const
	{
		TTraitBinding<IAttributeProvider> SuperBinding;
		if (Binding.GetStackInterfaceSuper(SuperBinding))
		{
			return SuperBinding.GetOnExtractRootMotionAttribute(Context);
		}

		return FOnExtractRootMotionAttribute();
	}
}
