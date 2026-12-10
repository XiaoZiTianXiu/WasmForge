// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CatSoundWaveContainerAsset.h"

#include "CatSoundWaveContainer.h"

REGISTER_METASOUND_DATATYPE(
	MetasoundCatExperimental::FSoundWaveContainerAsset,
	"CatExperimental::SoundWaveContainerAsset",
	Metasound::ELiteralType::UObjectProxy,
	UCatSoundWaveContainer);

namespace MetasoundCatExperimental
{
	FSoundWaveContainerAsset::FSoundWaveContainerAsset(const TSharedPtr<Audio::IProxyData>& InData)
	{
		if (InData.IsValid() && InData->CheckTypeCast<FCatSoundWaveContainerProxy>())
		{
			Proxy = StaticCastSharedPtr<FCatSoundWaveContainerProxy>(InData);
		}
	}

	TSharedPtr<const FCatSoundWaveContainerProxy> FSoundWaveContainerAsset::GetLatest() const
	{
		if (Proxy.IsValid() && !Proxy->IsLatest())
		{
			Proxy = Proxy->GetLatest();
		}
		return Proxy;
	}
}
