// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class IPlugin;

namespace UE::Core
{
	class FVersePath;
}

/** Interface to manage project references to external content */
class IProjectExternalContentInterface
{
public:
	IProjectExternalContentInterface() = default;
	IProjectExternalContentInterface(const IProjectExternalContentInterface&) = delete;
	virtual ~IProjectExternalContentInterface() = default;

	IProjectExternalContentInterface& operator=(const IProjectExternalContentInterface&) = delete;

	/** Return whether the project can reference external content */
	virtual bool IsEnabled() const = 0;

	UE_DEPRECATED(5.8, "No longer used.")
	virtual bool HasExternalContent(const FString& VersePath) const { return false; }

	UE_DEPRECATED(5.8, "No longer used.")
	virtual bool IsExternalContentLoaded(const FString& VersePath) const { return false; }

	UE_DEPRECATED(5.8, "No longer used.")
	virtual TArray<FString> GetExternalContentVersePaths() const { return {}; }

	/**
	 * Result passed to FOnAddExternalContentComplete upon AddExternalContent completion.
	 * Declared as a struct so it can be extended without changing the delegate signature.
	 */
	struct FAddExternalContentResult
	{
		/** Whether the external content was successfully added to the project */
		bool bSuccess = false;

		/** Whether the external content was already referenced by the project (no new reference was added) */
		bool bAlreadyExists = false;

		/** List of loaded plugins hosting the external content */
		TArray<TSharedRef<IPlugin>> Plugins;
	};

	/**
	 * Called upon AddExternalContent completion
	 * @param Result See FAddExternalContentResult
	 */
	DECLARE_DELEGATE_OneParam(FOnAddExternalContentComplete, const FAddExternalContentResult& /*Result*/);

	/**
	 * Called periodically while AddExternalContent downloads/loads the external content.
	 * Set bOutShouldCancel to true to cancel the request.
	 * @param Message Localized progress message
	 * @param Progress Progress ratio in the [0, 1] range
	 * @param bOutShouldCancel Set to true to cancel this AddExternalContent request
	 */
	DECLARE_DELEGATE_ThreeParams(FOnAddExternalContentProgress, const FText& /*Message*/, float /*Progress*/, bool& /*bOutShouldCancel*/);

	/** Input parameters for AddExternalContent (declared as a struct so it can be extended without changing the signature) */
	struct FAddExternalContentParams
	{
		/** Plugin that should reference the external content, or unset if unspecified */
		TSharedPtr<IPlugin> ReferencingPlugin;

		/** Called upon completion; see FOnAddExternalContentComplete */
		FOnAddExternalContentComplete OnComplete;

		/** Called periodically while downloading/loading; see FOnAddExternalContentProgress (can cancel the request) */
		FOnAddExternalContentProgress OnProgress;
	};

	/**
	 * Add a reference to external content to the project and asynchronously downloads/loads the external content
	 * @param VersePath External content Verse path
	 * @param Params See FAddExternalContentParams
	 */
	virtual void AddExternalContent(const UE::Core::FVersePath& VersePath, FAddExternalContentParams Params = {})
	{
		Params.OnComplete.ExecuteIfBound(FAddExternalContentResult{});
	}

	/**
	 * Called upon AddExternalContent completion
	 * @param bSuccess Whether the external content was successfully added to the project
	 * @param Plugins List of loaded plugins hosting the external content
	 */
	DECLARE_DELEGATE_TwoParams(FAddExternalContentComplete, bool /*bSuccess*/, const TArray<TSharedRef<IPlugin>>& /*Plugins*/);

	UE_DEPRECATED(5.8, "Use the FVersePath AddExternalContent overload that takes an FAddExternalContentParams.")
	virtual void AddExternalContent(const FString& VersePath, FAddExternalContentComplete CompleteCallback = FAddExternalContentComplete())
	{
		CompleteCallback.ExecuteIfBound(false, /*Plugins=*/{});
	}

	UE_DEPRECATED(5.8, "No longer used.")
	DECLARE_DELEGATE_OneParam(FRemoveExternalContentComplete, bool /*bSuccess*/);

	PRAGMA_DISABLE_DEPRECATION_WARNINGS

	UE_DEPRECATED(5.8, "No longer used.")
	virtual void RemoveExternalContent(TConstArrayView<FString> VersePaths, FRemoveExternalContentComplete CompleteCallback = FRemoveExternalContentComplete())
	{
		CompleteCallback.ExecuteIfBound(false);
	}

	UE_DEPRECATED(5.8, "No longer used.")
	void RemoveExternalContent(const FString& VersePath, FRemoveExternalContentComplete CompleteCallback = FRemoveExternalContentComplete())
	{
		RemoveExternalContent(MakeArrayView(&VersePath, 1), MoveTemp(CompleteCallback));
	}

	PRAGMA_ENABLE_DEPRECATION_WARNINGS
};
