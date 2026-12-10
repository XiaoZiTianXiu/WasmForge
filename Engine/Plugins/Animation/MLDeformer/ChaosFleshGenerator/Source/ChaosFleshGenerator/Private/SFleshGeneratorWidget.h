// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Widgets/SCompoundWidget.h"

class UFleshGeneratorProperties;
class IDetailsView;
namespace UE::Chaos::FleshGenerator
{
	class FChaosFleshGenerator;

	class SFleshGeneratorWidget : public SCompoundWidget
	{
		SLATE_BEGIN_ARGS(SFleshGeneratorWidget) 
		{}
		SLATE_END_ARGS()

	public:
		void Construct(const FArguments& InArgs);
		TWeakObjectPtr<UFleshGeneratorProperties> GetProperties() const;

	private:
		TSharedPtr<IDetailsView> DetailsView;
		TSharedPtr<FChaosFleshGenerator> ChaosFleshGenerator;
	};

	class FFleshGeneratorDetails : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance();
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	};
};