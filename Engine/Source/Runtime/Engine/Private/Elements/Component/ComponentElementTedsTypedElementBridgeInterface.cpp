// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Component/ComponentElementTedsTypedElementBridgeInterface.h"

#include "DataStorage/Features.h"
#include "Elements/Component/ComponentElementData.h"
#include "Elements/Interfaces/TypedElementDataStorageCompatibilityInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ComponentElementTedsTypedElementBridgeInterface)

FTedsRowHandle UComponentElementTedsTypedElementBridgeInterface::GetRowHandle(const FTypedElementHandle& InElementHandle) const
{
	const UActorComponent* Component = ComponentElementDataUtil::GetComponentFromHandle(InElementHandle);

	using namespace UE::Editor::DataStorage;
	const ICompatibilityProvider* CompatibilityProvider = GetMutableDataStorageFeature<ICompatibilityProvider>(CompatibilityFeatureName);
	const RowHandle Handle = CompatibilityProvider ? CompatibilityProvider->FindRowWithCompatibleObject(Component) : InvalidRowHandle;

	return FTedsRowHandle(Handle);
}
