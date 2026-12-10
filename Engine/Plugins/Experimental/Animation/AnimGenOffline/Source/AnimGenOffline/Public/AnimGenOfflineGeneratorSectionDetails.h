// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "IDetailCustomization.h"
#include "Input/Reply.h"

struct FAssetData;
class IDetailLayoutBuilder;
class UAnimGenOfflineGeneratorSection;
class ISequencer;
class USkeleton;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineGeneratorSectionDetails final : public IDetailCustomization
	{
	public:
		// Creates a new instance of this detail layout class for a specific detail view requesting it.
		static TSharedRef<IDetailCustomization> MakeInstance(const TWeakPtr<ISequencer>& Sequencer);

		//~ Begin ILayoutDetails overrides.
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
		//~ End ILayoutDetails overrides.

	private:
		void OnSaveRetargetersClicked(UAnimGenOfflineGeneratorSection& GeneratorSection) const;
		bool FilterAnimSequences(const FAssetData& AssetData, const USkeleton* Skeleton) const;
		static void OnCreateNewButtonClicked(UAnimGenOfflineGeneratorSection& GeneratorSection);

	private:
		TWeakPtr<ISequencer> Sequencer;
	};
} // namespace UE::AnimGenOffline
