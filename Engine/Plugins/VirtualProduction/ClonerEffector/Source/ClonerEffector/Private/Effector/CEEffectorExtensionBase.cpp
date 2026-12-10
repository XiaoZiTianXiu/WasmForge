// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Effector/CEEffectorExtensionBase.h"

#include "Effector/CEEffectorComponent.h"

#if WITH_EDITOR
FCEExtensionSection UCEEffectorExtensionBase::GetExtensionSection() const
{
	return UE::ClonerEffector::EditorSection::GetExtensionSectionFromClass(GetClass());
}
#endif

UCEEffectorComponent* UCEEffectorExtensionBase::GetEffectorComponent() const
{
	return GetTypedOuter<UCEEffectorComponent>();
}

void UCEEffectorExtensionBase::UpdateExtensionParameters(bool bInUpdateLinkedCloners)
{
	if (!IsExtensionActive())
	{
		return;
	}

	if (UCEEffectorComponent* EffectorComponent = GetEffectorComponent())
	{
		if (!EffectorComponent->GetEnabled())
		{
			return;
		}

		OnExtensionParametersChanged(EffectorComponent);

		if (bInUpdateLinkedCloners)
		{
			EffectorComponent->RequestClonerUpdate(/** Immediate */false);
		}
	}
}

void UCEEffectorExtensionBase::ActivateExtension()
{
	if (!bExtensionActive)
	{
		bExtensionActive = true;
		OnExtensionActivated();
		UpdateExtensionParameters();
	}
}

void UCEEffectorExtensionBase::DeactivateExtension()
{
	if (bExtensionActive)
	{
		bExtensionActive = false;
		OnExtensionDeactivated();
	}
}

void UCEEffectorExtensionBase::PostEditImport()
{
	Super::PostEditImport();

	UpdateExtensionParameters();
}

void UCEEffectorExtensionBase::OnExtensionPropertyChanged()
{
	UpdateExtensionParameters();
}
