// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IAudioParameterInterfaceRegistry.h"
#include "Interfaces/MetasoundFrontendInterfaceRegistry.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundFrontendTransform.h"


namespace Metasound::Engine
{
	// Entry for registered interface.
	class FInterfaceRegistryEntry : public Frontend::IInterfaceRegistryEntry
	{
	public:
		FInterfaceRegistryEntry(FMetasoundFrontendInterface&& InInterface, FName InRouterName = IDataReference::RouterName, bool bInIsDeprecated = false);
		FInterfaceRegistryEntry(const FMetasoundFrontendInterface& InInterface, FName InRouterName = IDataReference::RouterName, bool bInIsDeprecated = false);
		FInterfaceRegistryEntry(FMetasoundFrontendInterface InInterface, TUniquePtr<Frontend::IBuilderVersionTransform>&& InUpdateTransform, FName InRouterName, bool bInIsDeprecated = false);

		// Ctor is here for back compat.  Future registry entries that provide update transforms should use overload providing builder version transform
		FInterfaceRegistryEntry(const FMetasoundFrontendInterface& InInterface, TUniquePtr<Frontend::IDocumentTransform>&& InUpdateTransform, FName InRouterName = IDataReference::RouterName, bool bInIsDeprecated = false);

		virtual FName GetRouterName() const override;
		virtual const FMetasoundFrontendInterface& GetInterface() const override;
		virtual bool IsDeprecated() const override;
		UE_DEPRECATED_OVERRIDE(5.7, "Transform accessor must be thread safe, and thus a shared pointer is passed via 'GetUpdateTransform'")
		virtual bool UpdateRootGraphInterface(Frontend::FDocumentHandle InDocument) const override;
		UE_DEPRECATED_OVERRIDE(5.8, "Transform accessor must be thread safe, and thus a shared pointer is passed via 'GetUpdateTransform'")
		virtual bool UpdateRootGraphInterface(FMetaSoundFrontendDocumentBuilder& InDocumentBuilder) const override;
		virtual TSharedRef<Frontend::IBuilderVersionTransform> GetUpdateTransform() const override;

	private:
		FMetasoundFrontendInterface Interface;
		TSharedPtr<Frontend::IBuilderVersionTransform> UpdateTransform;
		FName RouterName;
		bool bIsDeprecated = false;
	};

	void RegisterInterfaces();
} // namespace Metasound::Engine
