// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EdGraphUtilities.h"
#include "K2Node_ExecuteSubsonicEvent.h"
#include "K2Node_ExecuteSubsonicEventCustomization.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "SubsonicEventCollectionViews.h"
#include "SubsonicGeneratorSourceContextCustomization.h"
#include "SubsonicGeneratorSourceParameterStore.h"
#include "SubsonicGraphPanelPinFactory.h"
#include "SubsonicParameterStore.h"
#include "SubsonicParameterStoreCustomization.h"
#include "SubsonicSlateStyle.h"


#define LOCTEXT_NAMESPACE "SubsonicEditor"

namespace UE::Subsonic::Editor
{
	class FModule : public IModuleInterface
	{
		struct ICollectionViewEntryBase { virtual ~ICollectionViewEntryBase() = default; };
		using FViewEntryPtr = TUniquePtr<ICollectionViewEntryBase>;

		template <typename TViewClass, typename TCustomizationClass>
		class FCollectionViewEntry : public ICollectionViewEntryBase
		{
			FName ClassName;

			FCollectionViewEntry(FPropertyEditorModule& PropertyModule)
			{
				UClass* ViewClass = TViewClass::StaticClass();
				check(ViewClass);
				ClassName = ViewClass->GetFName();
				PropertyModule.RegisterCustomClassLayout(
					ClassName,
					FOnGetDetailCustomizationInstance::CreateLambda([]() { return MakeShared<TCustomizationClass>(); }));
			}

		public:
			~FCollectionViewEntry()
			{
				if (FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
				{
					PropertyModule->UnregisterCustomClassLayout(ClassName);
				}
			}

			static FViewEntryPtr Register(FPropertyEditorModule& PropertyModule)
			{
				return FViewEntryPtr(new FCollectionViewEntry<TViewClass, TCustomizationClass>(PropertyModule));
			}
		};

		TArray<FViewEntryPtr> CollectionViewEntries;

	public:
		virtual void StartupModule() override
		{
			FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

			// Register Custom Collection Class Views
			CollectionViewEntries.Add(FCollectionViewEntry<USubsonicEventTreeDetailsView, FEventTreeSelectionDetailCustomization>::Register(PropertyModule));
			CollectionViewEntries.Add(FCollectionViewEntry<USubsonicCollectionParametersView, FCollectionParametersDetailCustomization>::Register(PropertyModule));

			// Register Property Type Customizations
			PropertyModule.RegisterCustomPropertyTypeLayout(
				FSubsonicParameterStore::StaticStruct()->GetFName(),
				FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSubsonicParameterStoreCustomization::MakeInstance));

			PropertyModule.RegisterCustomPropertyTypeLayout(
				FGeneratorSourceContext::StaticStruct()->GetFName(),
				FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FGeneratorSourceContextCustomization::MakeInstance));

			PropertyModule.RegisterCustomClassLayout(
				UK2Node_ExecuteSubsonicEvent::StaticClass()->GetFName(),
				FOnGetDetailCustomizationInstance::CreateStatic(&FK2Node_ExecuteSubsonicEventCustomization::MakeInstance));

			// Register the pin factory that swaps in the Event-name dropdown
			// for UK2Node_ExecuteSubsonicEvent's Event pin when the bound
			// Collection is resolved.
			PinFactory = MakeShared<FSubsonicGraphPanelPinFactory>();
			FEdGraphUtilities::RegisterVisualPinFactory(PinFactory);

			StyleSet = MakeShared<FSlateStyle>();
		}

		virtual void ShutdownModule() override
		{
			if (FModuleManager::Get().IsModuleLoaded("PropertyEditor") && UObjectInitialized() && !IsEngineExitRequested())
			{
				FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
				PropertyModule.UnregisterCustomPropertyTypeLayout(
					FSubsonicParameterStore::StaticStruct()->GetFName());
				PropertyModule.UnregisterCustomPropertyTypeLayout(
					FGeneratorSourceContext::StaticStruct()->GetFName());
				PropertyModule.UnregisterCustomClassLayout(
					UK2Node_ExecuteSubsonicEvent::StaticClass()->GetFName());
			}

			if (PinFactory.IsValid())
			{
				FEdGraphUtilities::UnregisterVisualPinFactory(PinFactory);
				PinFactory.Reset();
			}

			CollectionViewEntries.Reset();
			StyleSet.Reset();
		}

		TSharedPtr<FSlateStyleSet> StyleSet;
		TSharedPtr<FGraphPanelPinFactory> PinFactory;
	};
} // namespace UE::Subsonic::Editor

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(UE::Subsonic::Editor::FModule, SubsonicEditor);
