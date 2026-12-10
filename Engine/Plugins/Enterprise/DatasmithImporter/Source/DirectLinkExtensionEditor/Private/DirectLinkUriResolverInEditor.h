// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DirectLinkUriResolver.h"

#include "DirectLinkExtensionEditorModule.h"
#include "DirectLinkExternalSource.h"

namespace UE::DatasmithImporter
{
	class FDirectLinkUriResolverInEditor : public FDirectLinkUriResolver
	{
	public:
		// IUriResolver interface begin
		virtual TSharedPtr<FExternalSource> BrowseExternalSource(const FSourceUri& DefaultSourceUri) const override
		{
			return IDirectLinkExtensionEditorModule::Get().DisplayDirectLinkSourcesDialog();
		}
		// IUriResolver interface end
	};
}