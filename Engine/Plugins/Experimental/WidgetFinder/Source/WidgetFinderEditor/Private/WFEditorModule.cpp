// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "SDocumentationToolTip.h"
#include "Styling/AppStyle.h"
#include "UObject/NameTypes.h"
#include "WFCoreRecord.h"
#include "WFExtensions.h"
#include "WFSubsystem.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SToolTip.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "WFEditorModule"

namespace UE::WidgetFinderEditor::Private
{
	static const FName TabId = "WidgetFinder";

	static TSharedRef<SDockTab> SpawnPanelTab(const FSpawnTabArgs& /*Args*/)
	{
		UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get();
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				Subsystem ? Subsystem->CreatePanel() : SNullWidget::NullWidget
			];
	}

	/**
	 * A second source for the `tooltiptext` key the runtime module's universal extractor fills from a plain
	 * SToolTip. A documentation tooltip is an SToolTip wrapping an SDocumentationToolTip, whose text lives on
	 * the *content* widget while the wrapper's own is empty. That wrapped type comes from the editor-only
	 * Documentation module, which is why this half lives here.
	 *
	 * Emits only where the plain-SToolTip path found nothing, so the two never both write the key.
	 */
	static void ExtractDocumentationTooltipText(const SWidget& Widget, WidgetFinder::FTraitOutput& Out)
	{
		using namespace UE::WidgetFinder;

		static const FLazyName NAME_SToolTip = "SToolTip";
		static const FLazyName NAME_SDocumentationToolTip = "SDocumentationToolTip";

		// GetToolTip is non-const but only reads metadata, so this cast mutates nothing.
		const TSharedPtr<IToolTip> ToolTip = const_cast<SWidget&>(Widget).GetToolTip();
		if (!ToolTip.IsValid() || ToolTip->IsEmpty())
		{
			return;
		}

		const TSharedRef<SWidget> ContentWidget = ToolTip->GetContentWidget();
		if (ContentWidget->GetType() != NAME_SDocumentationToolTip)
		{
			return;
		}

		// Mirrors the runtime extractor's test: a wrapper carrying text already emitted the key.
		const TSharedRef<SWidget> ToolTipWidget = ToolTip->AsWidget();
		if (ToolTipWidget->GetType() == NAME_SToolTip
			&& !static_cast<SToolTip&>(ToolTipWidget.Get()).GetTextTooltip().IsEmpty())
		{
			return;
		}

		const FText TooltipText = static_cast<SDocumentationToolTip&>(ContentWidget.Get()).GetTextTooltip();
		if (!TooltipText.IsEmpty())
		{
			Out.Emplace(Meta::TooltipText, TooltipText.ToString());
		}
	}

	/**
	 * Editor-only front end. Owns how the tool is surfaced, the Window > Developer Tools > Debug nomad tab,
	 * and contributes the traits only readable through editor-only types. Everything else is runtime code in
	 * WidgetFinder, which never depends on this module.
	 */
	class FWidgetFinderEditorModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override
		{
			using namespace UE::WidgetFinder;

			FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
				TabId,
				FOnSpawnTab::CreateStatic(&SpawnPanelTab))
				.SetDisplayName(LOCTEXT("TabTitle", "Widget Finder"))
				.SetTooltipText(LOCTEXT("TabTooltip", "Browse and query the live Slate widget tree."))
				.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"))
				.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory());

			// The subsystem is created during engine init, after this module starts in the editor.
			if (UWidgetFinderSubsystem::Get())
			{
				BindPanelSurfaceHandler();
			}
			else
			{
				PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FWidgetFinderEditorModule::BindPanelSurfaceHandler);
			}

			// The runtime module owns the term, this only adds another source for it.
			PRAGMA_DISABLE_INTERNAL_WARNINGS
			checkf(IsMetaQueryTermRegistered(Meta::TooltipText),
				TEXT("WidgetFinder must register the '%s' term before an extractor is added for it."), *Meta::TooltipText.ToString());
			TooltipExtractorHandle = RegisterWidgetTraitExtractor(
				"SWidget", &ExtractDocumentationTooltipText, /*bIncludeSubclasses=*/true);
			PRAGMA_ENABLE_INTERNAL_WARNINGS
		}

		virtual void ShutdownModule() override
		{
			if (FSlateApplication::IsInitialized())
			{
				FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
			}

			FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);

			// The panel handler must stop claiming to surface, so the subsystem falls back to its own window.
			if (UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get())
			{
				Subsystem->SetPanelSurfaceHandler(UWidgetFinderSubsystem::FOnSurfaceWidgetFinderPanel());
			}

			// The extractor's code lives in this module's image, so it must go before we unload.
			if (FModuleManager::Get().IsModuleLoaded("WidgetFinder"))
			{
				PRAGMA_DISABLE_INTERNAL_WARNINGS
				WidgetFinder::UnregisterWidgetTraitExtractor(TooltipExtractorHandle);
				PRAGMA_ENABLE_INTERNAL_WARNINGS
			}
		}

	private:
		/** So WidgetFinder.Open focuses this panel instead of opening a second one in its own window. */
		void BindPanelSurfaceHandler()
		{
			if (UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get())
			{
				Subsystem->SetPanelSurfaceHandler(UWidgetFinderSubsystem::FOnSurfaceWidgetFinderPanel::CreateLambda([]
				{
					FGlobalTabmanager::Get()->TryInvokeTab(TabId);
				}));
			}
		}

		/** Removes ExtractDocumentationTooltipText from the runtime module's registry on shutdown. */
		WidgetFinder::FTraitExtractorHandle TooltipExtractorHandle;

		/** Defers BindPanelSurfaceHandler until the engine, and so the subsystem, exists. */
		FDelegateHandle PostEngineInitHandle;
	};
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(UE::WidgetFinderEditor::Private::FWidgetFinderEditorModule, WidgetFinderEditor);
