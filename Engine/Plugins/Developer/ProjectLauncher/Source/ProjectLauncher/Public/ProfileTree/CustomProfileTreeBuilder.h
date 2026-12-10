// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProfileTree/GenericProfileTreeBuilder.h"

#define UE_API PROJECTLAUNCHER_API

namespace ProjectLauncher
{
	class FCustomProfileTreeBuilder : public FGenericProfileTreeBuilder
	{
	public:
		UE_API FCustomProfileTreeBuilder( const ILauncherProfileRef& Profile, const TSharedRef<FModel>& InModel );
		virtual ~FCustomProfileTreeBuilder() = default;

		UE_API virtual void Construct() override;

		virtual FString GetName() const override
		{
			return TEXT("CustomProfile");
		}
	};


	class FCustomProfileTreeBuilderFactory : public ILaunchProfileTreeBuilderFactory
	{
	public:
		UE_API virtual TSharedPtr<ILaunchProfileTreeBuilder> TryCreateTreeBuilder( const ILauncherProfileRef& Profile, const TSharedRef<FModel>& InModel ) override;

		virtual bool IsProfileTypeSupported(EProfileType ProfileType ) const override { return ProfileType == EProfileType::Custom; }

	};

}

#undef UE_API
