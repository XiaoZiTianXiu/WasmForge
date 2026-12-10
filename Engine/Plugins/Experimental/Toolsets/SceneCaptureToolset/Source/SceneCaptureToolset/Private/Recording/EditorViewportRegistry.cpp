// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Recording/EditorViewportRegistry.h"

#if WITH_EDITOR

#include "Editor.h"
#include "EditorViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformTime.h"
#include "ILevelEditor.h"
#include "Layout/Children.h"
#include "Layout/WidgetPath.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "LevelViewportType.h"
#include "Math/Vector2D.h"
#include "Modules/ModuleManager.h"
#include "Recording/EditorViewportIds.h"
#include "SceneCaptureRecordingTypes.h"
#include "SEditorViewport.h"
#include "SLevelViewport.h"
#include "Slate/SceneViewport.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "ViewportToolbar/UnrealEdViewportToolbar.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"

namespace UE::SceneCaptureToolset::Recording
{
	namespace
	{
		TEditorViewportIds<SEditorViewport> ViewportIds;
		TWeakPtr<SEditorViewport> LastInteractedViewport;
		FDelegateHandle FocusChangingHandle;

		struct FViewportDescription
		{
			TSharedPtr<FSceneViewport> SceneViewport;
			ESceneCaptureViewportKind Kind = ESceneCaptureViewportKind::AssetEditor;
			FString DisplayName;
			FString AssetPath;
		};

		/** Clicking or tabbing into a viewport focuses its SViewport, so the focus path then contains its SEditorViewport. */
		void HandleFocusChanging(const FFocusEvent& FocusEvent, const FWeakWidgetPath& OldWidgetPath, const TSharedPtr<SWidget>& OldFocusedWidget,
			const FWidgetPath& NewWidgetPath, const TSharedPtr<SWidget>& NewFocusedWidget)
		{
			if (!GEditor || !NewFocusedWidget)
			{
				return;
			}
			for (const FEditorViewportClient* Client : GEditor->GetAllViewportClients())
			{
				const TSharedPtr<SEditorViewport> Widget = Client ? Client->GetEditorViewportWidget() : nullptr;
				if (Widget && NewWidgetPath.ContainsWidget(Widget.Get()))
				{
					LastInteractedViewport = Widget;
					return;
				}
			}
		}

		TArray<TSharedPtr<SLevelViewport>> GetLevelViewports()
		{
			// Not GetModuleChecked: an editor binary run with -game has no level editor loaded.
			FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
			const TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
			return LevelEditor ? LevelEditor->GetViewports() : TArray<TSharedPtr<SLevelViewport>>();
		}

		/** SEditorViewport::IsVisible's threshold, which the engine keeps as a local constant. */
		constexpr double ViewportTickRecencySeconds = 0.25;

		/** Widget as one of LevelViewports, found by identity rather than by cast; null for any other viewport. */
		const SLevelViewport* FindLevelViewport(const SEditorViewport& Widget, const TArray<TSharedPtr<SLevelViewport>>& LevelViewports)
		{
			const TSharedPtr<SLevelViewport>* Found = LevelViewports.FindByPredicate([&Widget](const TSharedPtr<SLevelViewport>& LevelViewport)
			{
				return static_cast<const SEditorViewport*>(LevelViewport.Get()) == &Widget;
			});
			return Found ? Found->Get() : nullptr;
		}

		/**
		 * SEditorViewport::IsVisible is true when Slate ticked the widget in the last 0.25 s of wall time, which it does
		 * only while painting it, and also before its first paint; a zero size rules that case out, as a painted widget
		 * has one. Once Slate's own last tick began more than 0.25 s ago it is false for every viewport, painted or not.
		 * That is the normal state of a backgrounded editor, which throttles to about 3 fps, not only a hitch. Then only
		 * the size and window checks still tell anything, plus, for a level viewport, whether its tab is in front.
		 */
		bool IsViewportShown(const TSharedRef<SEditorViewport>& Widget, const TArray<TSharedPtr<SLevelViewport>>& LevelViewports)
		{
			const FVector2D LocalSize(Widget->GetTickSpaceGeometry().GetLocalSize());
			if (LocalSize.X <= 0.0 || LocalSize.Y <= 0.0 || !FSlateApplication::IsInitialized())
			{
				return false;
			}
			if (!Widget->IsVisible())
			{
				if (FPlatformTime::Seconds() - FSlateApplication::Get().GetCurrentTime() <= ViewportTickRecencySeconds)
				{
					return false;
				}
				const SLevelViewport* LevelViewport = FindLevelViewport(*Widget, LevelViewports);
				if (LevelViewport && !LevelViewport->IsInForegroundTab())
				{
					return false;
				}
			}
			const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget);
			return Window && Window->IsVisible() && !Window->IsWindowMinimized();
		}

		/**
		 * The viewport used with no ViewportId: the level viewport GetActiveEditorView snapshots, so the two agree. It
		 * may be hidden; callers refuse it then rather than switching to another viewport.
		 */
		TSharedPtr<SEditorViewport> GetDefaultViewport()
		{
			if (GCurrentLevelEditingViewportClient)
			{
				if (const TSharedPtr<SEditorViewport> Widget = GCurrentLevelEditingViewportClient->GetEditorViewportWidget())
				{
					return Widget;
				}
			}
			FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
			return LevelEditorModule ? LevelEditorModule->GetFirstActiveLevelViewport() : nullptr;
		}

		/**
		 * What bIsLastInteracted marks: the last viewport interacted with while it is still shown, else the default,
		 * which may itself be hidden.
		 */
		TSharedPtr<SEditorViewport> GetLastInteractedViewport(const TArray<TSharedPtr<SLevelViewport>>& LevelViewports)
		{
			const TSharedPtr<SEditorViewport> LastInteracted = LastInteractedViewport.Pin();
			if (LastInteracted && IsViewportShown(LastInteracted.ToSharedRef(), LevelViewports))
			{
				return LastInteracted;
			}
			return GetDefaultViewport();
		}

		/** Hidden layout panes, such as the unused three of a maximized quad layout, have no size or no window. */
		bool IsLevelViewportListable(SLevelViewport& LevelViewport)
		{
			const TSharedPtr<FSceneViewport> SceneViewport = LevelViewport.GetSharedActiveViewport();
			const FIntPoint Size = SceneViewport ? SceneViewport->GetSizeXY() : FIntPoint::ZeroValue;
			return Size.X > 0 && Size.Y > 0 && FSlateApplication::IsInitialized()
				&& FSlateApplication::Get().FindWidgetWindow(LevelViewport.AsShared()).IsValid();
		}

		/**
		 * "Level Viewport (Perspective)", by the view the user sees, numbered when recordable viewports share a view.
		 * Hidden panes are skipped when counting, so the names match what ListEditorViewports shows.
		 */
		FString GetLevelViewportName(const SLevelViewport& Target, const TArray<TSharedPtr<SLevelViewport>>& LevelViewports)
		{
			const TSharedPtr<FEditorViewportClient> TargetClient = Target.GetViewportClient();
			const ELevelViewportType TargetType = TargetClient ? TargetClient->GetViewportType() : LVT_Perspective;
			int32 Ordinal = 0;
			int32 SameTypeCount = 0;
			for (const TSharedPtr<SLevelViewport>& LevelViewport : LevelViewports)
			{
				const TSharedPtr<FEditorViewportClient> Client = LevelViewport ? LevelViewport->GetViewportClient() : nullptr;
				if (!Client || Client->GetViewportType() != TargetType || (LevelViewport.Get() != &Target && !IsLevelViewportListable(*LevelViewport)))
				{
					continue;
				}
				++SameTypeCount;
				if (LevelViewport.Get() == &Target)
				{
					Ordinal = SameTypeCount;
				}
			}
			// The label the viewport's own toolbar shows.
			const FString Label = UE::UnrealEd::GetCameraSubmenuLabelFromViewportType(TargetType).ToString();
			return SameTypeCount > 1 ? FString::Printf(TEXT("Level Viewport (%s %d)"), *Label, Ordinal) : FString::Printf(TEXT("Level Viewport (%s)"), *Label);
		}

		/**
		 * The tab showing Widget. A tab's content is not its child: it sits in the enclosing SDockingTabStack, which
		 * shows only its foreground tab's content, so the stack's foreground tab is the one.
		 */
		TSharedPtr<SDockTab> FindHostTab(const TSharedRef<SWidget>& Widget)
		{
			static const FName DockingTabStackType("SDockingTabStack");
			static const FName DockTabType("SDockTab");
			TSharedPtr<SWidget> Stack = Widget->GetParentWidget();
			while (Stack && Stack->GetType() != DockingTabStackType)
			{
				Stack = Stack->GetParentWidget();
			}
			if (!Stack)
			{
				return nullptr;
			}
			TArray<TSharedRef<SWidget>> Pending = { Stack.ToSharedRef() };
			for (int32 Index = 0; Index < Pending.Num(); ++Index)
			{
				const TSharedRef<SWidget> Current = Pending[Index];
				if (Current->GetType() == DockTabType)
				{
					const TSharedRef<SDockTab> Tab = StaticCastSharedRef<SDockTab>(Current);
					if (Tab->IsForeground())
					{
						return Tab;
					}
					continue;
				}
				if (Current == Widget)
				{
					continue;
				}
				FChildren* Children = Current->GetChildren();
				for (int32 ChildIndex = 0; Children && ChildIndex < Children->Num(); ++ChildIndex)
				{
					Pending.Add(Children->GetChildAt(ChildIndex));
				}
			}
			return nullptr;
		}

		/** The asset whose editor spawned the tab showing Widget. Unknown while the tab is in the background, whose content is detached. */
		void DescribeAssetEditorViewport(const TSharedRef<SEditorViewport>& Widget, FString& OutDisplayName, FString& OutAssetPath)
		{
			const TSharedPtr<SDockTab> Tab = FindHostTab(Widget);
			const TSharedPtr<FTabManager> TabManager = Tab ? Tab->GetTabManagerPtr() : nullptr;
			UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
			if (TabManager && AssetEditorSubsystem)
			{
				for (UObject* Asset : AssetEditorSubsystem->GetAllEditedAssets())
				{
					for (IAssetEditorInstance* Editor : AssetEditorSubsystem->FindEditorsForAsset(Asset))
					{
						if (Asset && Editor && Editor->GetAssociatedTabManager() == TabManager)
						{
							OutAssetPath = Asset->GetPathName();
							OutDisplayName = FString::Printf(TEXT("%s (%s)"), *Asset->GetName(), *FName::NameToDisplayString(Editor->GetEditorName().ToString(), false));
							return;
						}
					}
				}
			}
			OutDisplayName = Tab ? FString::Printf(TEXT("%s (asset editor)"), *Tab->GetTabLabel().ToString()) : FString(TEXT("Asset editor viewport"));
		}

		/** False when Widget presents no scene viewport. */
		bool DescribeViewport(const TSharedRef<SEditorViewport>& Widget, const TArray<TSharedPtr<SLevelViewport>>& LevelViewports, FViewportDescription& OutDescription)
		{
			const int32 LevelIndex = LevelViewports.IndexOfByPredicate([&Widget](const TSharedPtr<SLevelViewport>& LevelViewport)
			{
				return static_cast<const SEditorViewport*>(LevelViewport.Get()) == &Widget.Get();
			});
			if (LevelIndex != INDEX_NONE)
			{
				OutDescription.Kind = ESceneCaptureViewportKind::LevelEditor;
				// The active viewport, which is the game's while PIE plays inside this level viewport.
				OutDescription.SceneViewport = LevelViewports[LevelIndex]->GetSharedActiveViewport();
				OutDescription.DisplayName = GetLevelViewportName(*LevelViewports[LevelIndex], LevelViewports);
			}
			else
			{
				OutDescription.Kind = ESceneCaptureViewportKind::AssetEditor;
				OutDescription.SceneViewport = Widget->GetSceneViewport();
				DescribeAssetEditorViewport(Widget, OutDescription.DisplayName, OutDescription.AssetPath);
			}
			return OutDescription.SceneViewport.IsValid();
		}

	}

	void StartTrackingEditorViewportInteraction()
	{
		if (FSlateApplication::IsInitialized() && !FocusChangingHandle.IsValid())
		{
			FocusChangingHandle = FSlateApplication::Get().OnFocusChanging().AddStatic(&HandleFocusChanging);
		}
	}

	void StopTrackingEditorViewportInteraction()
	{
		if (FocusChangingHandle.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().OnFocusChanging().Remove(FocusChangingHandle);
		}
		FocusChangingHandle.Reset();
		LastInteractedViewport.Reset();
	}

	TArray<FSceneCaptureEditorViewport> ListEditorViewports()
	{
		check(IsInGameThread());
		TArray<FSceneCaptureEditorViewport> Viewports;
		if (!GEditor)
		{
			return Viewports;
		}
		const TArray<TSharedPtr<SLevelViewport>> LevelViewports = GetLevelViewports();
		const TSharedPtr<SEditorViewport> LastInteracted = GetLastInteractedViewport(LevelViewports);
		for (const FEditorViewportClient* Client : GEditor->GetAllViewportClients())
		{
			const TSharedPtr<SEditorViewport> Widget = Client ? Client->GetEditorViewportWidget() : nullptr;
			FViewportDescription Description;
			if (!Widget || !DescribeViewport(Widget.ToSharedRef(), LevelViewports, Description))
			{
				continue;
			}
			// Background-tab asset editors stay listed with bIsVisible false, so the agent can ask the user to show them.
			if (Description.Kind == ESceneCaptureViewportKind::LevelEditor && !IsLevelViewportListable(*StaticCastSharedPtr<SLevelViewport>(Widget)))
			{
				continue;
			}
			FSceneCaptureEditorViewport& Viewport = Viewports.AddDefaulted_GetRef();
			Viewport.ViewportId = ViewportIds.FindOrAdd(Widget.ToSharedRef());
			Viewport.Kind = Description.Kind;
			Viewport.DisplayName = MoveTemp(Description.DisplayName);
			Viewport.AssetPath = MoveTemp(Description.AssetPath);
			Viewport.Size = Description.SceneViewport->GetSizeXY();
			Viewport.bIsLastInteracted = Widget == LastInteracted;
			Viewport.bIsVisible = IsViewportShown(Widget.ToSharedRef(), LevelViewports);
		}
		return Viewports;
	}

	bool ResolveEditorViewport(const FGuid& ViewportId, FResolvedEditorViewport& OutViewport, FString& OutError)
	{
		check(IsInGameThread());
		OutViewport = FResolvedEditorViewport();
		const TArray<TSharedPtr<SLevelViewport>> LevelViewports = GetLevelViewports();
		TSharedPtr<SEditorViewport> Widget;
		if (ViewportId.IsValid())
		{
			Widget = ViewportIds.Find(ViewportId);
			if (!Widget)
			{
				OutError = FString::Printf(TEXT("No open editor viewport has the ViewportId '%s'; it may have been closed, or be from an earlier editor session. Call ListEditorViewports for the current ids."),
					*ViewportId.ToString(EGuidFormats::DigitsWithHyphens));
				return false;
			}
		}
		else
		{
			Widget = GetDefaultViewport();
			if (!Widget)
			{
				OutError = TEXT("Found no editor viewport: no level editor viewport is active. Pass a ViewportId from ListEditorViewports.");
				return false;
			}
		}
		FViewportDescription Description;
		if (!DescribeViewport(Widget.ToSharedRef(), LevelViewports, Description))
		{
			OutError = FString::Printf(TEXT("The editor viewport %s has no scene to capture."), *Description.DisplayName);
			return false;
		}
		OutViewport.Widget = MoveTemp(Widget);
		OutViewport.SceneViewport = MoveTemp(Description.SceneViewport);
		OutViewport.DisplayName = MoveTemp(Description.DisplayName);
		OutViewport.bIsShown = IsViewportShown(OutViewport.Widget.ToSharedRef(), LevelViewports);
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS
	TSharedPtr<SEditorViewport> FindEditorViewportForTesting(const FGuid& ViewportId)
	{
		return ViewportIds.Find(ViewportId);
	}
#endif
}

#endif // WITH_EDITOR
