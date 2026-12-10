// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSceneReview.h"

#include "Async/Async.h"
#include "AssetThumbnail.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/PrimitiveComponent.h"
#include "ContentBrowserModule.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "ILevelEditor.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasBridgeStyle.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "PrimitiveSceneProxy.h"
#include "SLevelViewport.h"
#include "SWebBrowser.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SToolTip.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasSceneReview"

namespace UE::UnrealCanvasBridge::Private::SceneReview
{
	// Payloads come from page script, so everything stored or rendered is capped.
	namespace Limits
	{
		constexpr int32 MessageLength = 1024 * 1024;
		constexpr int32 Requests = 64;
		constexpr int32 TargetPaths = 20;
		constexpr int32 IdLength = 256;
		constexpr int32 KeyLength = 20000;
		constexpr int32 LabelLength = 100;
		constexpr int32 TextLength = 240;
		constexpr int32 NoteLength = 3500;
		constexpr int32 Chips = 9;
	}

	constexpr double DeliveryTimeoutSeconds = 30.0;
	constexpr double ViewportPollSeconds = 0.25;

	// Slots 0 and 1 are the editor's own selection colors; the rest map onto FSceneView::AdditionalSelectionOutlineColors.
	constexpr uint8 FirstOutlineSlot = 2;
	constexpr uint8 EndOutlineSlot = FirstOutlineSlot + sizeof(FSceneView::AdditionalSelectionOutlineColors) / sizeof(FLinearColor);

	const TCHAR* const ScenePrefix = UE::UnrealCanvas::ExternalNames::PageSceneReviewPrefix;
	const TCHAR* const OutlineColorsCVarName = TEXT("r.Viewport.EnableSelectionOutlineColors");

	FString GetStringField(const FJsonObject& Object, const TCHAR* Key, int32 MaxLength = MAX_int32)
	{
		FString Value;
		Object.TryGetStringField(Key, Value);
		return Value.Left(MaxLength);
	}

	bool GetBoolField(const FJsonObject& Object, const TCHAR* Key)
	{
		bool bValue = false;
		Object.TryGetBoolField(Key, bValue);
		return bValue;
	}

	double GetNumberField(const FJsonObject& Object, const TCHAR* Key)
	{
		double Value = 0.0;
		Object.TryGetNumberField(Key, Value);
		return Value;
	}

	// Identity arrays must remain lossless. Display-only chips opt into their own limits.
	TArray<FString> GetStringArrayField(const FJsonObject& Object, const TCHAR* Key, int32 MaxItems = MAX_int32, int32 MaxLength = MAX_int32)
	{
		TArray<FString> Values;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (Object.TryGetArrayField(Key, Array))
		{
			for (const TSharedPtr<FJsonValue>& Item : *Array)
			{
				FString Value;
				if (Values.Num() < MaxItems && Item->TryGetString(Value))
				{
					Values.Add(Value.Left(MaxLength));
				}
			}
		}
		return Values;
	}

	UWorld* GetEditorWorld()
	{
		return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	}

	TSharedPtr<ILevelEditor> GetLevelEditor()
	{
		FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
		return LevelEditorModule ? LevelEditorModule->GetLevelEditorInstance().Pin() : nullptr;
	}

	/** Read live: the server can restart on a different ephemeral port while the panel stays open. */
	uint16 GetMCPServerPort()
	{
		const FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		return Module ? Module->GetMCPServerPort() : 0;
	}

	bool HasVisibleLevelViewport()
	{
		if (!GEditor || GEditor->PlayWorld)
		{
			return false;
		}
		for (const FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
		{
			if (Client && !Client->IsInGameView())
			{
				return true;
			}
		}
		return false;
	}

	/** Bound the additive component envelope before any native widget is constructed. */
	bool SupportsFeedback(const FJsonObject& Feedback, const FString& ChatId, const TArray<FString>& Paths)
	{
		const TArray<TSharedPtr<FJsonValue>>* Components = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Targets = nullptr;
		if (GetNumberField(Feedback, TEXT("version")) != 1 || GetStringField(Feedback, TEXT("id")).IsEmpty()
			|| GetStringField(Feedback, TEXT("chatId")) != ChatId
			|| !Feedback.TryGetArrayField(TEXT("components"), Components) || Components->IsEmpty() || Components->Num() > 12
			|| !Feedback.TryGetArrayField(TEXT("targets"), Targets) || Targets->Num() != Paths.Num()) return false;
		TSet<FString> TargetIds;
		for (const auto& Value : *Targets)
		{
			if (!Value.IsValid() || Value->Type != EJson::Object) return false;
			const auto Target = Value->AsObject();
			const FString Id = GetStringField(*Target, TEXT("id"));
			if (Id.IsEmpty() || TargetIds.Contains(Id) || GetStringField(*Target, TEXT("kind")) != TEXT("unreal")
				|| !Paths.Contains(GetStringField(*Target, TEXT("path")))) return false;
			TargetIds.Add(Id);
		}
		TSet<FString> ComponentIds;
		for (const auto& Value : *Components)
		{
			if (!Value.IsValid() || Value->Type != EJson::Object) return false;
			const auto Component = Value->AsObject();
			const FString Id = GetStringField(*Component, TEXT("id"));
			const FString Kind = GetStringField(*Component, TEXT("kind"));
			if (Id.IsEmpty() || ComponentIds.Contains(Id) || GetStringField(*Component, TEXT("label")).Len() > 240) return false;
			ComponentIds.Add(Id);
			if (Kind == TEXT("text"))
			{
				const double Max = GetNumberField(*Component, TEXT("maxLength"));
				if (Max < 1 || Max > 8000) return false;
			}
			else if (Kind == TEXT("value"))
			{
				const double Min = GetNumberField(*Component, TEXT("min")), Max = GetNumberField(*Component, TEXT("max")), Step = GetNumberField(*Component, TEXT("step"));
				if (!FMath::IsFinite(Min) || !FMath::IsFinite(Max) || !FMath::IsFinite(Step) || Min >= Max || Step <= 0 || Step > Max - Min) return false;
			}
			else if (Kind == TEXT("pick"))
			{
				if (Component->HasField(TEXT("frames"))) return false;
				const auto Ids = GetStringArrayField(*Component, TEXT("targetIds"));
				if (Ids.IsEmpty() || Ids.Num() > 20) return false;
				for (const FString& TargetId : Ids) if (!TargetIds.Contains(TargetId)) return false;
			}
			else if (Kind == TEXT("choice") || Kind == TEXT("scale"))
			{
				const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
				if (!Component->TryGetArrayField(TEXT("options"), Options) || Options->Num() < 2 || Options->Num() > 20) return false;
				TSet<FString> OptionIds;
				for (const auto& Option : *Options)
				{
					if (!Option.IsValid() || Option->Type != EJson::Object) return false;
					const FString OptionId = GetStringField(*Option->AsObject(), TEXT("id"));
					if (OptionId.IsEmpty() || OptionIds.Contains(OptionId) || GetStringField(*Option->AsObject(), TEXT("label")).Len() > 240) return false;
					OptionIds.Add(OptionId);
				}
			}
			else return false;
		}
		return true;
	}

	// Mirrors Unreal Canvas's index.css, NodeAgentActivity.css and AgentAttentionPreview.css.
	// CSS colors are sRGB; keep surface alpha opaque when mixing an agent's tint.
	namespace Appearance
	{
		FLinearColor Hex(const TCHAR* Value)
		{
			return FLinearColor::FromSRGBColor(FColor::FromHex(Value));
		}

		const FLinearColor Surface = Hex(TEXT("#1e1e1e"));
		const FLinearColor Input = Hex(TEXT("#0f0f0f"));
		const FLinearColor Border = Hex(TEXT("#383838"));
		const FLinearColor Text = Hex(TEXT("#c0c0c0"));
		const FLinearColor Secondary = Hex(TEXT("#a1a1aa"));
		const FLinearColor Muted = Hex(TEXT("#808080"));
		const FLinearColor Accent = Hex(TEXT("#c4b5fd"));
		const FLinearColor Purple = Hex(TEXT("#6d28d9"));

		/** Mixes in sRGB space to match CSS color-mix(). */
		FLinearColor Mix(const FLinearColor& Base, const FLinearColor& Tint, float Amount)
		{
			const FColor BaseSRGB = Base.ToFColorSRGB();
			const FColor TintSRGB = Tint.ToFColorSRGB();
			const auto MixChannel = [Amount](uint8 From, uint8 To)
			{
				return static_cast<uint8>(FMath::RoundToInt(FMath::Lerp(static_cast<float>(From), static_cast<float>(To), Amount)));
			};
			return FLinearColor::FromSRGBColor(
				FColor(MixChannel(BaseSRGB.R, TintSRGB.R), MixChannel(BaseSRGB.G, TintSRGB.G), MixChannel(BaseSRGB.B, TintSRGB.B), 255));
		}

		/** Slate font sizes are points at 96 DPI; the CSS sizes being mirrored are pixels. */
		FSlateFontInfo Font(float Pixels)
		{
			return FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), Pixels * 0.75f);
		}

		FButtonStyle MakeButtonStyle(const FLinearColor& Fill, const FLinearColor& Outline, float Radius = 5.0f)
		{
			return FButtonStyle()
				.SetNormal(FSlateRoundedBoxBrush(Fill, Radius, Outline, 1.0f))
				.SetHovered(FSlateRoundedBoxBrush(Mix(Fill, FLinearColor::White, 0.07f), Radius, Outline, 1.0f))
				.SetPressed(FSlateRoundedBoxBrush(Mix(Fill, FLinearColor::White, 0.10f), Radius, Outline, 1.0f))
				.SetDisabled(FSlateRoundedBoxBrush(Fill, Radius, Outline, 1.0f))
				.SetNormalPadding(FMargin(0))
				.SetPressedPadding(FMargin(0));
		}

		struct FStyle
		{
			FSlateRoundedBoxBrush Card{Surface, 8.0f, Border, 1.0f};
			FButtonStyle Choice = MakeButtonStyle(Surface, Hex(TEXT("#3f3f46")));
			FButtonStyle SelectedChoice = MakeButtonStyle(Mix(Surface, Accent, 0.13f), Accent);
			FButtonStyle Send = MakeButtonStyle(Purple, Mix(Purple, Accent, 0.6f));
			FButtonStyle Close = MakeButtonStyle(Surface, Surface, 4.0f);
			FEditableTextBoxStyle Editor;

			FStyle()
			{
				Editor = FAppStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
				Editor.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Input, 4.0f, Border, 1.0f))
					.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Input, 4.0f, Muted, 1.0f))
					.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Input, 4.0f, Hex(TEXT("#0070e0")), 1.0f))
					.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(Input, 4.0f, Border, 1.0f))
					.SetBackgroundColor(FLinearColor::White)
					.SetForegroundColor(Text)
					.SetPadding(FMargin(8, 6))
					.SetTextStyle(FTextBlockStyle().SetFont(Font(13)).SetColorAndOpacity(Text));
			}
		};
	}

	/** Animation state of the agent glyph, mirroring Unreal Canvas's agent activity icon. */
	enum class EIconState : uint8
	{
		Static,
		Notification,
		Idle,
		Working,
		Thinking,
	};

	EIconState ParseIconState(const FString& Value, bool bDeferred)
	{
		if (Value.IsEmpty())
		{
			return bDeferred ? EIconState::Idle : EIconState::Notification;
		}
		if (Value == TEXT("notification"))
		{
			return EIconState::Notification;
		}
		if (Value == TEXT("idle"))
		{
			return EIconState::Idle;
		}
		if (Value == TEXT("working"))
		{
			return EIconState::Working;
		}
		if (Value == TEXT("thinking"))
		{
			return EIconState::Thinking;
		}
		return EIconState::Static;
	}

	using FRenderableComponents = TArray<TPair<TWeakObjectPtr<UPrimitiveComponent>, const FPrimitiveSceneProxy*>>;

	/** Changes to target visibility or render proxies must refresh even an empty highlight set. */
	struct FOutlineEligibility
	{
		bool bHadVisibleBounds = false;
		FRenderableComponents RenderableComponents;

		/** Returns true when the snapshot differs from the previous one. */
		bool Update(bool bHasVisibleBounds, FRenderableComponents Components)
		{
			const bool bChanged = bHadVisibleBounds != bHasVisibleBounds || RenderableComponents != Components;
			bHadVisibleBounds = bHasVisibleBounds;
			RenderableComponents = MoveTemp(Components);
			return bChanged;
		}
	};

	/** Order-independent key so requests targeting the same actor set share one badge anchor. */
	FString MakeTargetKey(TArray<FString> Paths)
	{
		Paths.Sort();
		return FString::Join(Paths, TEXT("\n"));
	}

	struct FRequest
	{
		FString Id;
		FString Key;
		FString TargetKey;
		/** Bound once on creation. Unresolved paths stay null so a map switch or deletion never retargets a draft. */
		TArray<TWeakObjectPtr<AActor>> Actors;
		/** A request is either bound to actors or an ordered set of exact asset object paths. */
		TArray<FString> AssetPaths;
		bool bActivityOnly = false;

		FString Name;
		FString Summary;
		FText Status;
		FText RequestLabel;
		EIconState IconState = EIconState::Notification;
		FLinearColor Color = FLinearColor::Transparent;

		TSharedPtr<FJsonObject> Feedback;
		TSharedPtr<FJsonObject> Answers = MakeShared<FJsonObject>();
		TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
		TMap<FString, TSharedPtr<FAssetThumbnail>> Thumbnails;

		FString Note;
		FString Decision;
		/** Not editable natively, but round-tripped with each draft so the web UI keeps them. */
		TArray<FString> Chips;
		int32 Rating = 0;
		int64 DraftRevision = 0;

		FText Error;
		FText DeliveryError;
		double SendStartedSeconds = 0.0;
		bool bReady = false;
		bool bBusy = false;
		bool bHasDraft = false;
		bool bCanRecover = false;
		bool bStorageIssue = false;

		FOutlineEligibility OutlineEligibility;

		// Widgets hold raw pointers to these, so they live with the request.
		FButtonStyle BadgeStyle;
		FButtonStyle ActiveBadgeStyle;
		FButtonStyle LabelStyle;
		FSlateRoundedBoxBrush Dot{FLinearColor::White, 5.0f, Appearance::Surface, 2.0f};
		FSlateRoundedBoxBrush Tooltip{Appearance::Surface, 6.0f};

		void UpdateStyle()
		{
			using namespace Appearance;
			BadgeStyle = MakeButtonStyle(Mix(Surface, Color, 0.08f), Mix(Surface, Color, 0.55f), 8.0f);
			ActiveBadgeStyle = MakeButtonStyle(Mix(Surface, Color, 0.16f), Color, 8.0f);
			BadgeStyle.SetHovered(ActiveBadgeStyle.Normal).SetPressed(ActiveBadgeStyle.Normal);
			LabelStyle = MakeButtonStyle(Surface, Color);
			Dot = FSlateRoundedBoxBrush(Color, 5.0f, Surface, 2.0f);
			Tooltip = FSlateRoundedBoxBrush(Surface, 6.0f, Color, 1.0f);
		}

		bool CanEdit() const
		{
			return bReady && !bBusy;
		}

		bool CanSend() const
		{
			return CanEdit() && ((Feedback.IsValid() && !Answers->Values.IsEmpty()) || !Decision.IsEmpty() || Rating > 0 || !Chips.IsEmpty() || !Note.TrimStartAndEnd().IsEmpty());
		}

		bool IsAsset() const
		{
			return !AssetPaths.IsEmpty();
		}

		/** False unless every target is alive, visible and in the current editor world. */
		bool TryGetBounds(FBox& OutBox) const
		{
			OutBox = FBox(ForceInit);
			if (!GEditor || GEditor->PlayWorld || Actors.IsEmpty())
			{
				return false;
			}
			const UWorld* World = GetEditorWorld();
			for (const TWeakObjectPtr<AActor>& WeakActor : Actors)
			{
				const AActor* Actor = WeakActor.Get();
				if (!Actor || Actor->GetWorld() != World || Actor->IsHiddenEd())
				{
					return false;
				}
				OutBox += Actor->GetComponentsBoundingBox(true);
			}
			return OutBox.IsValid != 0;
		}

		/** Returns true when outlines need rebuilding because visibility or render proxies changed. */
		bool RefreshOutlineEligibility()
		{
			FBox Bounds;
			const bool bHasVisibleBounds = TryGetBounds(Bounds);
			FRenderableComponents Components;
			if (bHasVisibleBounds)
			{
				for (const TWeakObjectPtr<AActor>& WeakActor : Actors)
				{
					for (UActorComponent* ActorComponent : WeakActor.Get()->GetComponents())
					{
						UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(ActorComponent);
						if (Primitive && Primitive->SceneProxy)
						{
							Components.Emplace(Primitive, Primitive->SceneProxy);
						}
					}
				}
			}
			return OutlineEligibility.Update(bHasVisibleBounds, MoveTemp(Components));
		}
	};

	/** Groups by target in request id order so badge stacks stay stable across rebuilds. */
	TMap<FString, TArray<TSharedPtr<FRequest>>> GroupRequests(const TMap<FString, TSharedPtr<FRequest>>& Requests)
	{
		TArray<FString> RequestIds;
		Requests.GetKeys(RequestIds);
		RequestIds.Sort();
		TMap<FString, TArray<TSharedPtr<FRequest>>> Groups;
		for (const FString& RequestId : RequestIds)
		{
			const TSharedPtr<FRequest>& Request = Requests[RequestId];
			Groups.FindOrAdd(Request->TargetKey).Add(Request);
		}
		return Groups;
	}

	/** Applies agent outline colors to real Level Editor views only, never capture or preview views. */
	class FOutlinePalette : public FSceneViewExtensionBase
	{
	public:
		FOutlinePalette(const FAutoRegister& AutoRegister)
			: FSceneViewExtensionBase(AutoRegister)
		{
		}

		/** Outline slot -> color. Game thread only, as is SetupView. */
		TMap<uint8, FLinearColor> Colors;

		virtual void SetupView(FSceneViewFamily& Family, FSceneView& View) override
		{
			if (Colors.IsEmpty() || !GEditor || GEditor->PlayWorld || !Family.EngineShowFlags.Editor)
			{
				return;
			}
			for (const FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
			{
				if (Client && Client->Viewport == Family.RenderTarget && !Client->IsInGameView())
				{
					for (const TPair<uint8, FLinearColor>& Pair : Colors)
					{
						View.AdditionalSelectionOutlineColors[Pair.Key - FirstOutlineSlot] = Pair.Value;
					}
					return;
				}
			}
		}
	};

	/** A primitive we outlined; Applied* detect when another editor feature has since taken it over. */
	struct FHighlight
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		uint8 AppliedSlot = 0;
		const FPrimitiveSceneProxy* AppliedProxy = nullptr;
	};

	struct FProjection
	{
		uint64 Frame = MAX_uint64;
		FMatrix WorldToClip = FMatrix::Identity;
		FIntRect ViewRect;
	};

	struct FOverlay
	{
		TWeakPtr<SLevelViewport> Viewport;
		TSharedPtr<SConstraintCanvas> Widget;
	};

	struct FPresenter
	{
		TWeakPtr<SWebBrowser> Browser;
		TMap<FString, TSharedPtr<FRequest>> Requests;
		TMap<FString, TArray<TSharedPtr<FRequest>>> AssetActivities;
		TSharedRef<bool> Alive = MakeShared<bool>(true);
		TWeakObjectPtr<UUnrealCanvasAssetReviewSubsystem> AssetReviewSubsystem;
		TSharedPtr<SWindow> AssetReviewWindow;
		FString AssetReviewId;
		FString AssetReviewKey;
		FDelegateHandle AssetReviewForegroundHandle;
		TArray<FOverlay> Overlays;
		/** Per-frame memo; badge attributes project the same viewport many times per paint. */
		mutable TMap<const SLevelViewport*, FProjection> Projections;
		TArray<FHighlight> Highlights;
		TSharedPtr<FOutlinePalette, ESPMode::ThreadSafe> Palette;
		Appearance::FStyle Style;
		FString ActiveId;
		TWeakPtr<SLevelViewport> ActiveViewport;
		FTSTicker::FDelegateHandle TickHandle;
		int32 PreviousOutlineSetting = 0;
		EConsoleVariableFlags OutlineSettingPriority = ECVF_SetByConstructor;
		bool bOwnOutlineSetting = false;
		bool bRebuild = true;
		bool bHighlightsDirty = true;
		bool bHadVisibleView = false;
		double LastViewportPollSeconds = 0.0;

		explicit FPresenter(TSharedPtr<SWebBrowser> InBrowser)
			: Browser(InBrowser)
			, Palette(FSceneViewExtensions::NewExtension<FOutlinePalette>())
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPresenter::Tick));
			if (GEditor)
			{
				AssetReviewSubsystem = GEditor->GetEditorSubsystem<UUnrealCanvasAssetReviewSubsystem>();
				if (UUnrealCanvasAssetReviewSubsystem* Subsystem = AssetReviewSubsystem.Get())
				{
					Subsystem->RegisterPresenter(this);
				}
			}
		}

		~FPresenter()
		{
			*Alive = false;
			if (UUnrealCanvasAssetReviewSubsystem* Subsystem = AssetReviewSubsystem.Get())
			{
				Subsystem->UnregisterPresenter(this);
			}
			CloseAssetReview();
			FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
			RemoveOverlays();
			RestoreHighlights();
		}

		void Emit(const TSharedRef<FJsonObject>& Message) const
		{
			if (TSharedPtr<SWebBrowser> Page = Browser.Pin())
			{
				FString Json;
				FJsonSerializer::Serialize(Message, TJsonWriterFactory<>::Create(&Json));
				Page->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('%s',{detail:%s}));"), UE::UnrealCanvas::ExternalNames::PageNativeReviewEvent, *Json));
			}
		}

		static TSharedRef<FJsonObject> MakeEvent(const TCHAR* Type, const FRequest& Request)
		{
			TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
			Message->SetStringField(TEXT("type"), Type);
			Message->SetStringField(TEXT("chatId"), Request.Id);
			Message->SetStringField(TEXT("requestKey"), Request.Key);
			return Message;
		}

		void EmitEvent(const TCHAR* Type, const FRequest& Request) const
		{
			Emit(MakeEvent(Type, Request));
		}

		/** Sends the event with the current draft; each one bumps the revision so stale upserts are ignored. */
		void EmitDraft(const TCHAR* Type, FRequest& Request) const
		{
			TSharedRef<FJsonObject> Message = MakeEvent(Type, Request);
			Message->SetStringField(TEXT("note"), Request.Note);
			Message->SetStringField(TEXT("decision"), Request.Decision);
			Message->SetNumberField(TEXT("rating"), Request.Rating);
			TArray<TSharedPtr<FJsonValue>> Chips;
			for (const FString& Chip : Request.Chips)
			{
				Chips.Add(MakeShared<FJsonValueString>(Chip));
			}
			Message->SetArrayField(TEXT("chips"), Chips);
			Message->SetNumberField(TEXT("draftRevision"), ++Request.DraftRevision);
			if (Request.Feedback.IsValid())
			{
				TSharedRef<FJsonObject> Draft = MakeShared<FJsonObject>();
				Draft->SetStringField(TEXT("requestId"), GetStringField(*Request.Feedback, TEXT("id")));
				Draft->SetNumberField(TEXT("revision"), Request.DraftRevision);
				Draft->SetStringField(TEXT("note"), Request.Note);
				Draft->SetObjectField(TEXT("answers"), Request.Answers);
				Message->SetObjectField(TEXT("feedbackDraft"), Draft);
			}
			Request.bHasDraft = true;
			Emit(Message);
		}

		void RestoreHighlights()
		{
			for (const FHighlight& Highlight : Highlights)
			{
				UPrimitiveComponent* Primitive = Highlight.Component.Get();
				// Another editor feature may have taken ownership since our last update.
				if (!Primitive || Primitive->SelectionOutlineColorIndex != Highlight.AppliedSlot)
				{
					continue;
				}
				// Only untouched primitives are highlighted, so slot 0 with no editor effects is the prior state,
				// unless an overlay color was applied while we owned the outline; keep that feature's effects alive.
				const bool bHasOverlayColor = Primitive->OverlayColor != FColor(ForceInitToZero);
				Primitive->SetSelectionOutlineColorIndex(0);
				if (bHasOverlayColor)
				{
					if (Primitive->SceneProxy)
					{
						Primitive->SceneProxy->SetSelectionOverride_GameThread(true);
					}
				}
				else
				{
					Primitive->bWantsEditorEffects = false;
				}
				Primitive->PushSelectionToProxy();
			}
			Highlights.Empty();
			Palette->Colors.Empty();
			if (bOwnOutlineSetting)
			{
				IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(OutlineColorsCVarName);
				// Leave the setting alone if someone changed it while we owned it.
				if (CVar && CVar->GetInt() == 1 && (CVar->GetFlags() & ECVF_SetByMask) == OutlineSettingPriority)
				{
					CVar->Set(PreviousOutlineSetting, OutlineSettingPriority);
				}
				bOwnOutlineSetting = false;
			}
		}

		void UpdateHighlights()
		{
			RestoreHighlights();
			UWorld* World = GetEditorWorld();
			if (Requests.IsEmpty() || !World || !HasVisibleLevelViewport())
			{
				return;
			}

			TSet<uint8> UsedSlots;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				for (UActorComponent* Component : It->GetComponents())
				{
					const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
					if (Primitive && Primitive->SelectionOutlineColorIndex >= FirstOutlineSlot)
					{
						UsedSlots.Add(Primitive->SelectionOutlineColorIndex);
					}
				}
			}

			TArray<FString> RequestIds;
			Requests.GetKeys(RequestIds);
			RequestIds.Sort();
			// The open request owns shared actors when multiple agents target the same object.
			if (RequestIds.Remove(ActiveId))
			{
				RequestIds.Insert(ActiveId, 0);
			}

			TMap<FLinearColor, uint8> SlotsByColor;
			TSet<const UPrimitiveComponent*> Assigned;
			for (const FString& Id : RequestIds)
			{
				FRequest& Request = *Requests[Id];
				FBox Bounds;
				if (!Request.TryGetBounds(Bounds))
				{
					continue;
				}
				uint8 Slot = SlotsByColor.FindRef(Request.Color);
				if (Slot == 0)
				{
					for (uint8 Candidate = FirstOutlineSlot; Candidate < EndOutlineSlot; ++Candidate)
					{
						if (!UsedSlots.Contains(Candidate))
						{
							Slot = Candidate;
							break;
						}
					}
					if (Slot == 0)
					{
						Request.Error = LOCTEXT("OutlineColorsInUse",
							"All editor outline colors are in use. This request's badge remains available.");
						continue;
					}
					UsedSlots.Add(Slot);
					SlotsByColor.Add(Request.Color, Slot);
					Palette->Colors.Add(Slot, Request.Color);
				}

				for (const TWeakObjectPtr<AActor>& WeakActor : Request.Actors)
				{
					for (UActorComponent* Component : WeakActor.Get()->GetComponents())
					{
						UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
						if (!Primitive || !Primitive->SceneProxy || Assigned.Contains(Primitive)
							|| Primitive->SelectionOutlineColorIndex != 0 || Primitive->bWantsEditorEffects)
						{
							continue;
						}
						Assigned.Add(Primitive);
						Highlights.Add({Primitive, Slot, Primitive->SceneProxy});
						Primitive->SetSelectionOutlineColorIndex(Slot);
						// Render-only selection supplies the silhouette stencil. Editor selection/gizmos stay untouched.
						Primitive->SceneProxy->SetSelection_GameThread(true, false);
					}
				}
			}

			if (!Highlights.IsEmpty())
			{
				if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(OutlineColorsCVarName))
				{
					PreviousOutlineSetting = CVar->GetInt();
					OutlineSettingPriority = static_cast<EConsoleVariableFlags>(CVar->GetFlags() & ECVF_SetByMask);
					// An explicit priority is required even when the setting still has its constructor default.
					CVar->Set(1, OutlineSettingPriority);
					bOwnOutlineSetting = PreviousOutlineSetting != 1 && CVar->GetInt() == 1;
				}
			}
		}

		static bool IsViewportVisible(const SLevelViewport& Viewport)
		{
			return GEditor && !GEditor->PlayWorld && !Viewport.GetLevelViewportClient().IsInGameView();
		}

		/** Projects the top of the request's bounds into viewport-local space, clamped so the badge stays on screen. */
		bool Project(const FRequest& Request, const TWeakPtr<SLevelViewport>& WeakViewport, FVector2D& OutPosition) const
		{
			const TSharedPtr<SLevelViewport> Viewport = WeakViewport.Pin();
			FBox Bounds;
			if (!Viewport || !IsViewportVisible(*Viewport) || !Request.TryGetBounds(Bounds))
			{
				return false;
			}
			FLevelEditorViewportClient& Client = Viewport->GetLevelViewportClient();
			if (!Client.Viewport)
			{
				return false;
			}
			const FIntPoint Size = Client.Viewport->GetSizeXY();
			if (Size.X <= 0 || Size.Y <= 0)
			{
				return false;
			}

			FProjection& Projection = Projections.FindOrAdd(Viewport.Get());
			if (Projection.Frame != GFrameCounter)
			{
				FSceneViewFamilyContext Family(
					FSceneViewFamily::ConstructionValues(Client.Viewport, Client.GetScene(), Client.EngineShowFlags).SetRealtimeUpdate(true));
				const FSceneView* View = Client.CalcSceneView(&Family);
				if (!View)
				{
					return false;
				}
				Projection.WorldToClip = View->ViewMatrices.GetWorldToClip();
				Projection.ViewRect = View->UnscaledViewRect;
				Projection.Frame = GFrameCounter;
			}

			const FVector Anchor(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z);
			if (!FSceneView::ProjectWorldToScreen(Anchor, Projection.ViewRect, Projection.WorldToClip, OutPosition)
				|| OutPosition.X < 0 || OutPosition.Y < 0 || OutPosition.X > Size.X || OutPosition.Y > Size.Y)
			{
				return false;
			}
			const FVector2D LocalSize = FVector2D(Viewport->GetCachedGeometry().GetLocalSize());
			OutPosition *= LocalSize / FVector2D(Size);
			OutPosition.X = FMath::Clamp(OutPosition.X + 12.0, 4.0, FMath::Max(4.0, LocalSize.X - 244.0));
			OutPosition.Y = FMath::Clamp(OutPosition.Y - 36.0, 40.0, FMath::Max(40.0, LocalSize.Y - 50.0));
			return true;
		}

		/** A stale request for an earlier instance of a map must not hide a newer live request at the same path. */
		bool ProjectFirstVisible(const TArray<TSharedPtr<FRequest>>& RequestsAtAnchor, const TWeakPtr<SLevelViewport>& WeakViewport,
			FVector2D& OutPosition) const
		{
			for (const TSharedPtr<FRequest>& Request : RequestsAtAnchor)
			{
				if (Project(*Request, WeakViewport, OutPosition))
				{
					return true;
				}
			}
			return false;
		}

		/** Opens the card without moving the camera; only explicit Focus work reframes the viewport. */
		FText Open(FRequest& Request, const TSharedPtr<SLevelViewport>& Viewport, bool bFocusWork = false)
		{
			FBox Bounds;
			if (!Viewport || !Request.TryGetBounds(Bounds))
			{
				return LOCTEXT("ActorsUnavailable", "The requested actors are unavailable in the current editor world.");
			}
			FLevelEditorViewportClient& Client = Viewport->GetLevelViewportClient();
			if (Client.IsInGameView())
			{
				return LOCTEXT("GameViewEnabled",
					"Game View is enabled. Press G in the viewport to show agent feedback, then open the request again.");
			}

			// The request may be opened from a Unreal Canvas tab hiding the viewport. Reveal the
			// owning viewport tab before framing, without moving or closing the Unreal Canvas tab.
			static const FName DockTabType("SDockTab");
			for (TSharedPtr<SWidget> Parent = Viewport; Parent; Parent = Parent->GetParentWidget())
			{
				if (Parent->GetType() == DockTabType)
				{
					const TSharedRef<SDockTab> Tab = StaticCastSharedRef<SDockTab>(Parent.ToSharedRef());
					Tab->ActivateInParent(ETabActivationCause::SetDirectly);
					if (TSharedPtr<FTabManager> TabManager = Tab->GetTabManagerPtr())
					{
						TabManager->DrawAttention(Tab);
					}
					break;
				}
			}

			ActiveId = Request.Id;
			ActiveViewport = Viewport;
			bRebuild = true;
			bHighlightsDirty = true;

			// Widen the framing bounds to the right to leave room for the feedback card.
			const FVector Right = FRotationMatrix(Client.GetViewRotation()).GetScaledAxis(EAxis::Y);
			FBox Framing = Bounds;
			Framing += Bounds.GetCenter() + Right * Bounds.GetExtent().Size() * 1.2;
			if (bFocusWork)
			{
				Client.FocusViewportOnBox(Framing);
			}

			if (TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Viewport.ToSharedRef()))
			{
				Window->BringToFront();
			}
			Viewport->SetKeyboardFocusToThisViewport();
			EmitEvent(TEXT("opened"), Request);
			return FText::GetEmpty();
		}

		void RemoveOverlays()
		{
			for (const FOverlay& Overlay : Overlays)
			{
				if (TSharedPtr<SLevelViewport> Viewport = Overlay.Viewport.Pin())
				{
					Viewport->RemoveOverlayWidget(Overlay.Widget.ToSharedRef());
				}
			}
			Overlays.Empty();
			Projections.Empty();
		}

		void RefreshAssetIndicators()
		{
			if (UUnrealCanvasAssetReviewSubsystem* Subsystem = AssetReviewSubsystem.Get())
			{
				Subsystem->RefreshIndicators();
			}
		}

		void ResetRequests()
		{
			CloseAssetReview();
			Requests.Empty();
			AssetActivities.Empty();
			ActiveId.Empty();
			bRebuild = true;
			RestoreHighlights();
			RefreshAssetIndicators();
		}

		static TSharedRef<SWidget> Glyph(const TSharedPtr<FRequest>& Request, float Size)
		{
			const FSlateStyleSet& UnrealCanvasStyle = FUnrealCanvasBridgeStyle::Get();
			// Separate layers preserve Unreal Canvas's white highlights and dark eyes when tinted.
			TSharedRef<SOverlay> Layers = SNew(SOverlay);
			Layers->AddSlot()
			[
				SNew(SImage).Image(UnrealCanvasStyle.GetBrush("UnrealCanvasBridge.AgentReview.Body")).ColorAndOpacity(Request->Color)
			];
			Layers->AddSlot()
			[
				SNew(SImage)
				.Image(UnrealCanvasStyle.GetBrush("UnrealCanvasBridge.AgentReview.Arm"))
				.ColorAndOpacity(Request->Color)
				.Visibility_Lambda([Request]
				{
					return Request->IconState == EIconState::Notification ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
				})
			];
			Layers->AddSlot()
			[
				SNew(SImage)
				.Image(UnrealCanvasStyle.GetBrush("UnrealCanvasBridge.AgentReview.Wave"))
				.ColorAndOpacity(Request->Color)
				.Visibility_Lambda([Request]
				{
					return Request->IconState == EIconState::Notification ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
				})
				// Shoulder joint in the 24x24 SVG.
				.RenderTransformPivot(FVector2D(18.2 / 24.0, 13.6 / 24.0))
				.RenderTransform_Lambda([]
				{
					// Two waves then a rest, matching the CSS keyframes.
					constexpr double Period = 2.8;
					constexpr float KeyframeSpacing = 0.12f;
					constexpr float Angles[] = {0.0f, -18.0f, 20.0f, -18.0f, 20.0f, 0.0f};
					constexpr int32 LastSegment = UE_ARRAY_COUNT(Angles) - 2;
					const float Phase = static_cast<float>(FMath::Fmod(FPlatformTime::Seconds(), Period) / Period);
					const float Step = FMath::Min(Phase / KeyframeSpacing, static_cast<float>(LastSegment + 1));
					const int32 Segment = FMath::Min(FMath::FloorToInt(Step), LastSegment);
					const float Blend = 0.5f - 0.5f * FMath::Cos((Step - Segment) * UE_PI);
					return TOptional<FSlateRenderTransform>(
						FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(FMath::Lerp(Angles[Segment], Angles[Segment + 1], Blend)))));
				})
			];
			Layers->AddSlot()
			[
				SNew(SImage).Image(UnrealCanvasStyle.GetBrush("UnrealCanvasBridge.AgentReview.Details"))
			];
			Layers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Top)
			[
				SNew(STextBlock)
				.Text(INVTEXT("\u2022\u2022\u2022"))
				.Font(Appearance::Font(8))
				.ColorAndOpacity(Request->Color)
				.RenderTransform(FSlateRenderTransform(FVector2D(0, -5)))
				.Visibility_Lambda([Request]
				{
					return Request->IconState == EIconState::Thinking ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
				})
			];
			return SNew(SBox)
				.WidthOverride(Size)
				.HeightOverride(Size)
				.RenderTransformPivot(FVector2D(0.5, 0.8))
				.RenderTransform_Lambda([Request, Size]() -> TOptional<FSlateRenderTransform>
				{
					const double Time = FPlatformTime::Seconds();
					if (Request->IconState == EIconState::Working)
					{
						const float Bounce = 0.5f - 0.5f * FMath::Cos(static_cast<float>(Time * UE_TWO_PI / 0.4));
						return FSlateRenderTransform(FScale2D(1.04f - 0.07f * Bounce, 0.96f + 0.07f * Bounce),
							FVector2D(0, -1.2f * Bounce * Size / 24.0f));
					}
					if (Request->IconState == EIconState::Idle)
					{
						const float Breath = 0.5f - 0.5f * FMath::Cos(static_cast<float>(Time * UE_TWO_PI / 4.0));
						return FSlateRenderTransform(FScale2D(1.0f + 0.015f * Breath, 1.0f + 0.025f * Breath),
							FVector2D(0, -0.3f * Breath * Size / 24.0f));
					}
					return FSlateRenderTransform();
				})
				[
					Layers
				];
		}

		TSharedRef<SWidget> Badge(const TSharedPtr<FRequest>& Request, const TWeakPtr<SLevelViewport>& WeakViewport)
		{
			const auto OnClicked = [this, Request, WeakViewport]
			{
				Request->Error = Open(*Request, WeakViewport.Pin());
				return FReply::Handled();
			};

			TSharedRef<SVerticalBox> TooltipContent = SNew(SVerticalBox);
			TooltipContent->AddSlot().AutoHeight().Padding(0, 0, 0, 3)
			[
				SNew(STextBlock)
				.Text_Lambda([Request]
				{
					return FText::FromString(Request->Name);
				})
				.Font(Appearance::Font(12)).ColorAndOpacity(Request->Color).AutoWrapText(true)
			];
			TooltipContent->AddSlot().AutoHeight()
			[
				SNew(STextBlock)
				.Text_Lambda([Request]
				{
					return FText::Format(LOCTEXT("BadgeTooltip", "{0}\n{1}"), Request->Status, FText::FromString(Request->Summary));
				})
				.Font(Appearance::Font(12)).ColorAndOpacity(Appearance::Text).AutoWrapText(true)
			];
			TSharedRef<SToolTip> Tooltip = SNew(SToolTip)
				.BorderImage(&Request->Tooltip)
				.TextMargin(FMargin(11, 9))
				[
					SNew(SBox).MaxDesiredWidth(260)
					[
						TooltipContent
					]
				];

			TSharedRef<SOverlay> Character = SNew(SOverlay);
			Character->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				Glyph(Request, 26)
			];
			Character->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(1)
			[
				SNew(SBox).WidthOverride(10).HeightOverride(10).Visibility(EVisibility::HitTestInvisible)
				[
					SNew(SImage).Image(&Request->Dot)
				]
			];

			TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
			Row->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 6, 0)
			[
				SNew(SButton).ButtonStyle(&Request->LabelStyle).ContentPadding(FMargin(8, 5)).OnClicked_Lambda(OnClicked).ToolTip(Tooltip)
				[
					SNew(STextBlock).Font(Appearance::Font(10)).ColorAndOpacity(Request->Color)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([Request]
					{
						return Request->Status;
					})
				]
			];
			Row->AddSlot().AutoWidth()
			[
				SNew(SBox).WidthOverride(34).HeightOverride(34)
				[
					SNew(SButton)
					.ButtonStyle(ActiveId == Request->Id ? &Request->ActiveBadgeStyle : &Request->BadgeStyle)
					.ContentPadding(0).ToolTip(Tooltip).OnClicked_Lambda(OnClicked)
					[
						Character
					]
				]
			];
			return Row;
		}

		TArray<TSharedPtr<FRequest>> FindAssetRequests(const FString& ObjectPath) const
		{
			TArray<TSharedPtr<FRequest>> Matches;
			for (const TPair<FString, TSharedPtr<FRequest>>& Pair : Requests)
			{
				if (Pair.Value->AssetPaths.Contains(ObjectPath))
				{
					Matches.Add(Pair.Value);
				}
			}
			for (const TPair<FString, TArray<TSharedPtr<FRequest>>>& Pair : AssetActivities)
			{
				for (const TSharedPtr<FRequest>& Activity : Pair.Value)
				{
					if (!Activity->AssetPaths.Contains(ObjectPath))
					{
						continue;
					}
					const bool bHasReview = Matches.ContainsByPredicate([&Activity](const TSharedPtr<FRequest>& Request)
					{
						return Request->Id == Activity->Id;
					});
					if (!bHasReview)
					{
						Matches.Add(Activity);
					}
				}
			}
			Matches.Sort([](const TSharedPtr<FRequest>& LeftRequest, const TSharedPtr<FRequest>& RightRequest)
			{
				return LeftRequest->Id < RightRequest->Id;
			});
			return Matches;
		}

		bool IsCurrentAssetRequest(const TSharedPtr<FRequest>& Request) const
		{
			if (!Request->bActivityOnly)
			{
				return Requests.FindRef(Request->Id) == Request;
			}
			const TArray<TSharedPtr<FRequest>>* Activities = AssetActivities.Find(Request->Id);
			return Activities && Activities->Contains(Request);
		}

		void CloseAssetReview(const FString& Id = FString(), const FString& Key = FString())
		{
			if (!Id.IsEmpty() && (AssetReviewId != Id || AssetReviewKey != Key))
			{
				return;
			}
			FSlateApplication::Get().OnPostTick().Remove(AssetReviewForegroundHandle);
			AssetReviewForegroundHandle.Reset();
			if (AssetReviewWindow.IsValid())
			{
				AssetReviewWindow->SetOnWindowClosed(FOnWindowClosed());
				AssetReviewWindow->SetContent(SNullWidget::NullWidget);
				AssetReviewWindow->RequestDestroyWindow();
			}
			AssetReviewWindow.Reset();
			AssetReviewId.Empty();
			AssetReviewKey.Empty();
		}

		FText FocusAssetPath(const FRequest& Request, const FString& Path)
		{
			UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *Path);
			if (!Asset || !GEditor || !GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset))
			{
				return LOCTEXT("AssetUnavailable", "The requested asset could not be opened. It may have been moved or deleted.");
			}
			if (AssetReviewWindow.IsValid() && AssetReviewId == Request.Id && AssetReviewKey == Request.Key)
			{
				AssetReviewWindow->BringToFront(true);
				// Asset editors queue tab activation. Restore the surviving prompt after
				// Slate finishes, without rebuilding its draft or keeping it always-on-top.
				FSlateApplication::Get().OnPostTick().Remove(AssetReviewForegroundHandle);
				AssetReviewForegroundHandle = FSlateApplication::Get().OnPostTick().AddLambda(
					[this, Lifetime = Alive, Window = TWeakPtr<SWindow>(AssetReviewWindow)](float)
					{
						if (!*Lifetime) return;
						FSlateApplication::Get().OnPostTick().Remove(AssetReviewForegroundHandle);
						AssetReviewForegroundHandle.Reset();
						const TSharedPtr<SWindow> Prompt = Window.Pin();
						if (Prompt.IsValid() && Prompt == AssetReviewWindow) Prompt->BringToFront(true);
					});
			}
			return FText::GetEmpty();
		}

		FText FocusAsset(const FRequest& Request)
		{
			for (const FString& Path : Request.AssetPaths)
			{
				const FText Error = FocusAssetPath(Request, Path);
				if (!Error.IsEmpty()) return Error;
			}
			return FText::GetEmpty();
		}

		FText OpenAsset(FRequest& Request, bool bOpenEditor = false)
		{
			if (Requests.FindRef(Request.Id).Get() != &Request)
			{
				return LOCTEXT("StaleAssetReview", "This review request changed.");
			}
			if (bOpenEditor)
			{
				const FText Error = FocusAsset(Request);
				if (!Error.IsEmpty())
				{
					return Error;
				}
			}
			ActiveId = Request.Id;
			if (AssetReviewWindow.IsValid() && AssetReviewId == Request.Id && AssetReviewKey == Request.Key)
			{
				AssetReviewWindow->BringToFront(true);
				EmitEvent(TEXT("opened"), Request);
				return FText::GetEmpty();
			}
			CloseAssetReview();
			AssetReviewId = Request.Id;
			AssetReviewKey = Request.Key;
			AssetReviewWindow = SNew(SWindow)
				.Title(LOCTEXT("AssetFeedbackTitle", "Unreal Canvas feedback"))
				.ClientSize(FVector2f(360.f, 560.f))
				.SupportsMaximize(false)
				.SupportsMinimize(false)
				[
					Card(Requests.FindChecked(Request.Id), TWeakPtr<SLevelViewport>(), false)
				];
			AssetReviewWindow->SetOnWindowClosed(FOnWindowClosed::CreateLambda(
				[this, ClosedRequest = Requests.FindChecked(Request.Id), Lifetime = Alive](const TSharedRef<SWindow>& ClosedWindow)
				{
					if (!*Lifetime || AssetReviewWindow != ClosedWindow)
					{
						return;
					}
					AssetReviewWindow.Reset();
					AssetReviewId.Empty();
					AssetReviewKey.Empty();
					if (ActiveId == ClosedRequest->Id)
					{
						ActiveId.Empty();
						bRebuild = true;
					}
					if (IsCurrentAssetRequest(ClosedRequest))
					{
						EmitEvent(TEXT("defer"), *ClosedRequest);
					}
				}));
			// On macOS a parentless window is treated as the main editor window,
			// for which BringToFront is deliberately a no-op. Use normal editor ownership.
			if (const TSharedPtr<SWindow> Parent = FGlobalTabmanager::Get()->GetRootWindow())
			{
				FSlateApplication::Get().AddWindowAsNativeChild(AssetReviewWindow.ToSharedRef(), Parent.ToSharedRef());
			}
			else
			{
				FSlateApplication::Get().AddWindow(AssetReviewWindow.ToSharedRef());
			}
			AssetReviewWindow->BringToFront(true);
			EmitEvent(TEXT("opened"), Request);
			return FText::GetEmpty();
		}

		FReply Send(FRequest& Request)
		{
			if (!Request.CanSend())
			{
				return FReply::Handled();
			}
			FBox Bounds;
			if (!Request.IsAsset() && !Request.TryGetBounds(Bounds))
			{
				Request.Error = LOCTEXT("ActorsNoLongerAvailable", "The requested actors are no longer available. Request a new review.");
				return FReply::Handled();
			}
			Request.bBusy = true;
			Request.DeliveryError = FText::GetEmpty();
			Request.SendStartedSeconds = FPlatformTime::Seconds();
			EmitDraft(TEXT("send"), Request);
			return FReply::Handled();
		}

		void DismissRequest(const TSharedPtr<FRequest>& Request)
		{
			if (!Request.IsValid() || Request->bBusy || Requests.FindRef(Request->Id) != Request)
			{
				return;
			}
			const FString RequestId = Request->Id;
			const bool bIsAsset = Request->IsAsset();
			EmitEvent(TEXT("dismiss"), *Request);
			CloseAssetReview(RequestId, Request->Key);
			Requests.Remove(RequestId);
			if (ActiveId == RequestId)
			{
				ActiveId.Empty();
			}
			bRebuild = true;
			bHighlightsDirty = true;
			if (bIsAsset)
			{
				RefreshAssetIndicators();
			}
		}

		TSharedRef<SWidget> ActionButton(const TSharedPtr<FRequest>& Request, const FText& Label, const TCHAR* Action)
		{
			return SNew(SButton).ButtonStyle(&Style.Choice).ContentPadding(FMargin(8, 5))
				.IsEnabled_Lambda([Request]
				{
					return !Request->bBusy;
				})
				.OnClicked_Lambda([this, Request, Action]
				{
					if (FCString::Strcmp(Action, TEXT("cancel")) == 0)
					{
						Request->DeliveryError = FText::GetEmpty();
					}
					if (FCString::Strcmp(Action, TEXT("dismiss")) == 0)
					{
						DismissRequest(Request);
						return FReply::Handled();
					}
					EmitEvent(Action, *Request);
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(Label).Font(Appearance::Font(11)).ColorAndOpacity(Appearance::Secondary)
				];
		}

		TSharedRef<SWidget> DecisionChoices(const TSharedPtr<FRequest>& Request)
		{
			using namespace Appearance;
			const TPair<FString, FText> Options[] = {
				{TEXT("approved"), LOCTEXT("ApproveDecision", "Approve")},
				{TEXT("changes"), LOCTEXT("RequestChangesDecision", "Request changes")},
				{TEXT("rejected"), LOCTEXT("RejectDecision", "Reject")},
			};
			TSharedRef<SWrapBox> Choices = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6));
			for (const TPair<FString, FText>& Option : Options)
			{
				const bool bSelected = Request->Decision == Option.Key;
				Choices->AddSlot()
				[
					SNew(SBox).HeightOverride(28)
					[
						SNew(SButton)
						.ButtonStyle(bSelected ? &Style.SelectedChoice : &Style.Choice)
						.ContentPadding(FMargin(8, 0))
						.IsEnabled_Lambda([Request]
						{
							return Request->CanEdit();
						})
						.OnClicked_Lambda([this, Request, Value = Option.Key]
						{
							Request->Decision = Request->Decision == Value ? FString() : Value;
							EmitDraft(TEXT("draft"), *Request);
							bRebuild = true;
							return FReply::Handled();
						})
						[
							SNew(STextBlock).Text(Option.Value).Font(Font(11)).ColorAndOpacity(bSelected ? Text : Secondary)
						]
					]
				];
			}
			return Choices;
		}

		TSharedRef<SWidget> RatingChoices(const TSharedPtr<FRequest>& Request)
		{
			using namespace Appearance;
			TSharedRef<SHorizontalBox> Rating = SNew(SHorizontalBox);
			Rating->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 5, 0)
			[
				SNew(STextBlock).Text(LOCTEXT("RatingLabel", "Rating")).Font(Font(10)).ColorAndOpacity(Muted)
			];
			for (int32 Star = 1; Star <= 5; ++Star)
			{
				Rating->AddSlot().AutoWidth()
				[
					SNew(SBox).WidthOverride(16).HeightOverride(22)
					[
						SNew(SButton).ButtonStyle(FAppStyle::Get(), "NoBorder").ContentPadding(0)
						.IsEnabled_Lambda([Request]
						{
							return Request->CanEdit();
						})
						.ToolTipText(FText::Format(LOCTEXT("StarRatingTooltip", "Rate {0} of 5 stars; click again to clear"), FText::AsNumber(Star)))
						.OnClicked_Lambda([this, Request, Star]
						{
							Request->Rating = Request->Rating == Star ? 0 : Star;
							EmitDraft(TEXT("draft"), *Request);
							return FReply::Handled();
						})
						[
							SNew(STextBlock).Text(INVTEXT("\u2605")).Font(Font(14))
							.ColorAndOpacity_Lambda([Request, Star]
							{
								return Request->Rating >= Star ? Hex(TEXT("#fbbf24")) : Mix(Surface, FLinearColor::White, 0.18f);
							})
						]
					]
				];
			}
			return Rating;
		}

		static TSharedPtr<FJsonObject> Answer(const FRequest& Request, const FString& Id)
		{
			const TSharedPtr<FJsonObject>* Value = nullptr;
			return Request.Answers->TryGetObjectField(Id, Value) ? *Value : nullptr;
		}

		void SetAnswer(FRequest& Request, const FString& Id, const TSharedPtr<FJsonObject>& Value)
		{
			if (!Request.CanEdit()) return;
			if (Value.IsValid()) Request.Answers->SetObjectField(Id, Value);
			else Request.Answers->RemoveField(Id);
			EmitDraft(TEXT("draft"), Request);
		}

		TSharedRef<SWidget> CandidatePreview(const TSharedPtr<FRequest>& Request, const FJsonObject& Target)
		{
			const FString Id = GetStringField(Target, TEXT("id"));
			const FString Path = GetStringField(Target, TEXT("path"));
			if (!Request->Thumbnails.Contains(Id))
			{
				UObject* Asset = nullptr;
				if (Request->IsAsset() && Request->AssetPaths.Contains(Path))
				{
					Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *Path);
				}
				else for (const TWeakObjectPtr<AActor>& WeakActor : Request->Actors)
				{
					AActor* Actor = WeakActor.Get();
					if (Actor && Actor->GetPathName() == Path)
					{
						if (UStaticMeshComponent* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>()) Asset = Mesh->GetStaticMesh();
						break;
					}
				}
				if (!Request->ThumbnailPool.IsValid()) Request->ThumbnailPool = MakeShared<FAssetThumbnailPool>(20);
				Request->Thumbnails.Add(Id, Asset ? TSharedPtr<FAssetThumbnail>(MakeShared<FAssetThumbnail>(Asset, 128, 128, Request->ThumbnailPool)) : nullptr);
			}
			TSharedPtr<FAssetThumbnail> Thumbnail = Request->Thumbnails.FindRef(Id);
			if (!Thumbnail.IsValid())
			{
				return SNew(STextBlock).Text(LOCTEXT("NoCandidatePreview", "Preview unavailable; inspect in Unreal"))
					.AutoWrapText(true).Font(Appearance::Font(10));
			}
			TSharedRef<SWidget> Preview = SNew(SBox).HeightOverride(96).WidthOverride(128)[Thumbnail->MakeThumbnailWidget()];
			if (!Request->IsAsset()) return Preview;
			return SNew(SButton).ButtonStyle(FAppStyle::Get(), "NoBorder")
				.ToolTipText(FText::Format(LOCTEXT("InspectCandidate", "Open {0} in Unreal"), FText::FromString(Path)))
				.IsEnabled_Lambda([Request] { return Request->CanEdit(); })
				.OnClicked_Lambda([this, Request, Path]
				{
					Request->Error = FocusAssetPath(*Request, Path);
					return FReply::Handled();
				})[Preview];
		}

		/** Render semantic primitives without deriving decisions or actions from labels. */
		TSharedRef<SWidget> FeedbackControls(const TSharedPtr<FRequest>& Request)
		{
			TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
			const TArray<TSharedPtr<FJsonValue>>* Components = nullptr;
			if (!Request->Feedback->TryGetArrayField(TEXT("components"), Components)) return Content;
			for (const TSharedPtr<FJsonValue>& Value : *Components)
			{
				const TSharedPtr<FJsonObject> Component = Value->AsObject();
				if (!Component.IsValid()) continue;
				const FString Id = GetStringField(*Component, TEXT("id"));
				const FString Kind = GetStringField(*Component, TEXT("kind"));
				Content->AddSlot().AutoHeight().Padding(0, 8, 0, 4)
				[
					SNew(STextBlock).Text(FText::FromString(GetStringField(*Component, TEXT("label"))))
					.AutoWrapText(true).Font(Appearance::Font(11)).ColorAndOpacity(Appearance::Text)
				];
				if (Kind == TEXT("text"))
				{
					Content->AddSlot().AutoHeight()
					[
						SNew(SBox).MinDesiredHeight(60)
						[
							SNew(SMultiLineEditableTextBox).Style(&Style.Editor)
							.IsEnabled_Lambda([Request] { return Request->CanEdit(); })
							.Text_Lambda([Request, Id] { const auto A = Answer(*Request, Id); return FText::FromString(A ? GetStringField(*A, TEXT("text")) : FString()); })
							.OnTextChanged_Lambda([this, Request, Id, Component](const FText& Text)
							{
								const FString Input = Text.ToString().Left(static_cast<int32>(GetNumberField(*Component, TEXT("maxLength"))));
								const auto Previous = Answer(*Request, Id);
								if (Input == (Previous ? GetStringField(*Previous, TEXT("text")) : FString())) return;
								TSharedPtr<FJsonObject> A = MakeShared<FJsonObject>(); A->SetStringField(TEXT("kind"), TEXT("text")); A->SetStringField(TEXT("text"), Input);
								SetAnswer(*Request, Id, Input.TrimStartAndEnd().IsEmpty() ? nullptr : A);
							})
						]
					];
				}
				else if (Kind == TEXT("value"))
				{
					const double Min = GetNumberField(*Component, TEXT("min")), Max = GetNumberField(*Component, TEXT("max")), Step = GetNumberField(*Component, TEXT("step"));
					Content->AddSlot().AutoHeight()
					[
						SNew(SNumericEntryBox<double>).MinValue(Min).MaxValue(Max).Delta(Step).AllowSpin(true)
						.IsEnabled_Lambda([Request] { return Request->CanEdit(); })
						.Value_Lambda([Request, Id]() -> TOptional<double> { const auto A = Answer(*Request, Id); return A ? TOptional<double>(GetNumberField(*A, TEXT("value"))) : TOptional<double>(); })
						.OnValueCommitted_Lambda([this, Request, Id, Min, Max, Step](double Number, ETextCommit::Type)
						{
							if (!FMath::IsFinite(Number) || Step <= 0) return;
							TSharedPtr<FJsonObject> A = MakeShared<FJsonObject>(); A->SetStringField(TEXT("kind"), TEXT("value"));
							A->SetNumberField(TEXT("value"), FMath::Clamp(Min + FMath::RoundToDouble((Number - Min) / Step) * Step, Min, Max));
							SetAnswer(*Request, Id, A);
						})
					];
					Content->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(GetStringField(*Component, TEXT("unit")))).Font(Appearance::Font(10))];
					Content->AddSlot().AutoHeight()[SNew(SButton).Text(LOCTEXT("ClearValue", "Clear value"))
						.IsEnabled_Lambda([Request] { return Request->CanEdit(); })
						.OnClicked_Lambda([this, Request, Id] { SetAnswer(*Request, Id, nullptr); return FReply::Handled(); })];
				}
				else if (Kind == TEXT("choice") || Kind == TEXT("scale") || Kind == TEXT("pick"))
				{
					TArray<TSharedPtr<FJsonValue>> Options;
					const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
					if (Kind == TEXT("pick"))
					{
						const TArray<FString> Ids = GetStringArrayField(*Component, TEXT("targetIds"));
						if (Request->Feedback->TryGetArrayField(TEXT("targets"), Values)) for (const auto& Target : *Values)
						{
							if (Target->AsObject().IsValid() && Ids.Contains(GetStringField(*Target->AsObject(), TEXT("id")))) Options.Add(Target);
						}
					}
					else if (Component->TryGetArrayField(TEXT("options"), Values)) Options = *Values;
					int32 OptionIndex = 0;
					for (const auto& OptionValue : Options)
					{
						const auto Option = OptionValue->AsObject(); if (!Option.IsValid()) continue;
						const FString OptionId = GetStringField(*Option, TEXT("id"));
						FString OptionLabel = GetStringField(*Option, TEXT("label"));
						++OptionIndex;
						if (Kind == TEXT("scale") && GetStringField(*Component, TEXT("style")) == TEXT("stars"))
							OptionLabel = FString::ChrN(OptionIndex, TCHAR(0x2605)) + TEXT(" ") + OptionLabel;
						const FString Field = Kind == TEXT("pick") ? TEXT("targetIds") : TEXT("optionIds");
						if (Kind == TEXT("pick")) Content->AddSlot().AutoHeight().Padding(0, 4)[CandidatePreview(Request, *Option)];
						Content->AddSlot().AutoHeight().Padding(0, 3)
						[
							SNew(SCheckBox)
							.IsEnabled_Lambda([Request] { return Request->CanEdit(); })
							.IsChecked_Lambda([Request, Id, OptionId, Field]
							{
								const auto A = Answer(*Request, Id);
								return A && GetStringArrayField(*A, *Field).Contains(OptionId) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
							})
							.OnCheckStateChanged_Lambda([this, Request, Id, OptionId, Field, Kind, Component](ECheckBoxState State)
							{
								const auto Previous = Answer(*Request, Id);
								TArray<FString> Selected = Previous ? GetStringArrayField(*Previous, *Field) : TArray<FString>();
								if (!GetBoolField(*Component, TEXT("multiple"))) Selected.Reset();
								if (State == ECheckBoxState::Checked) Selected.AddUnique(OptionId); else Selected.Remove(OptionId);
								TSharedPtr<FJsonObject> A = MakeShared<FJsonObject>(); A->SetStringField(TEXT("kind"), Kind);
								TArray<TSharedPtr<FJsonValue>> Items; for (const FString& Item : Selected) Items.Add(MakeShared<FJsonValueString>(Item));
								A->SetArrayField(Field, Items); SetAnswer(*Request, Id, Selected.IsEmpty() ? nullptr : A);
							})
							[SNew(STextBlock).Text(FText::FromString(OptionLabel)).AutoWrapText(true).Font(Appearance::Font(11))]
						];
					}
				}
			}
			return Content;
		}

		TSharedRef<SWidget> CardHeader(const TSharedPtr<FRequest>& Request, const TWeakPtr<SLevelViewport>& WeakViewport, bool bShowCloseButton)
		{
			using namespace Appearance;
			TSharedRef<SVerticalBox> AgentLabels = SNew(SVerticalBox);
			AgentLabels->AddSlot().AutoHeight()
			[
				SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Text).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.Text_Lambda([Request]
				{
					return FText::FromString(Request->Name);
				})
			];
			AgentLabels->AddSlot().AutoHeight()
			[
				SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Hex(TEXT("#575757")))
				.Text_Lambda([Request]
				{
					return Request->RequestLabel;
				})
			];

			TSharedRef<SHorizontalBox> Header = SNew(SHorizontalBox);
			Header->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)
			[
				Glyph(Request, 24)
			];
			Header->AddSlot().FillWidth(1).VAlign(VAlign_Center)
			[
				AgentLabels
			];
			Header->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(26).HeightOverride(26)
				[
					SNew(SButton).ButtonStyle(&Style.Close).ContentPadding(5)
					.IsEnabled_Lambda([Request]
					{
						return !Request->bBusy;
					})
					.ToolTipText(LOCTEXT("RefocusTargetTooltip", "Open or focus the requested Unreal target again"))
					.OnClicked_Lambda([this, Request, WeakViewport]
					{
						Request->Error = Request->IsAsset() ? FocusAsset(*Request) : Open(*Request, WeakViewport.Pin(), true);
						return FReply::Handled();
					})
					[
						SNew(SImage).Image(FAppStyle::GetBrush("Icons.Search")).ColorAndOpacity(Secondary)
					]
				]
			];
			if (bShowCloseButton)
			{
				Header->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(26).HeightOverride(26)
					[
						SNew(SButton).ButtonStyle(&Style.Close).ContentPadding(0)
						.ToolTipText(LOCTEXT("CloseAndSave", "Close and save for later"))
						.OnClicked_Lambda([this, Request]
						{
							EmitEvent(TEXT("defer"), *Request);
							CloseAssetReview(Request->Id, Request->Key);
							ActiveId.Empty();
							bRebuild = true;
							return FReply::Handled();
						})
						[
							SNew(STextBlock).Text(INVTEXT("\u00D7")).Font(Font(20)).ColorAndOpacity(Text)
						]
					]
				];
			}
			return Header;
		}

		static FText SendLabel(const FRequest& Request)
		{
			if (Request.bBusy)
			{
				return LOCTEXT("Sending", "Sending...");
			}
			if (Request.Decision == TEXT("approved"))
			{
				return LOCTEXT("ApproveAndSend", "Approve & send");
			}
			if (Request.Decision == TEXT("rejected"))
			{
				return LOCTEXT("RejectAndSend", "Reject & send");
			}
			return LOCTEXT("SendFeedback", "Send feedback");
		}

		/** Wraps a widget so it is only shown while Predicate holds. */
		static TSharedRef<SWidget> ShownWhen(TFunction<bool()> Predicate, const TSharedRef<SWidget>& Content)
		{
			return SNew(SBox)
				.Visibility_Lambda([IsShown = MoveTemp(Predicate)]
				{
					return IsShown() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					Content
				];
		}

		TSharedRef<SWidget> CardBody(const TSharedPtr<FRequest>& Request)
		{
			using namespace Appearance;
			TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
			Content->AddSlot().AutoHeight()
			[
				SNew(STextBlock).Text(Request->IsAsset() ? LOCTEXT("AssetLabel", "Unreal Editor - Asset") : LOCTEXT("SceneLabel", "Unreal Editor - Scene")).Font(Font(10)).ColorAndOpacity(Muted)
			];
			Content->AddSlot().AutoHeight().Padding(0, 7, 0, 8)
			[
				SNew(STextBlock).Font(Font(13)).ColorAndOpacity(Text).AutoWrapText(true)
				.Text_Lambda([Request]
				{
					return FText::FromString(Request->Feedback.IsValid() ? GetStringField(*Request->Feedback, TEXT("question")) : Request->Summary);
				})
			];
			if (Request->Feedback.IsValid())
			{
				Content->AddSlot().AutoHeight()[FeedbackControls(Request)];
			}
			else
			{
				Content->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[RatingChoices(Request)];
				Content->AddSlot().AutoHeight()[DecisionChoices(Request)];
			}
			Content->AddSlot().AutoHeight().Padding(0, 8)
			[
				SNew(SBox).HeightOverride(80)
				[
					SNew(SMultiLineEditableTextBox).Style(&Style.Editor)
					.HintText(Request->Feedback.IsValid() ? LOCTEXT("ReplyHint", "Reply in your own words (optional)") : LOCTEXT("NoteHint", "What should the agent keep or change?"))
					.Text_Lambda([Request]
					{
						return FText::FromString(Request->Note);
					})
					.IsEnabled_Lambda([Request]
					{
						return Request->CanEdit();
					})
					.OnTextChanged_Lambda([this, Request](const FText& Value)
					{
						FString Note = Value.ToString().Left(Request->Feedback.IsValid() ? 8000 : Limits::NoteLength);
						if (Request->Note != Note)
						{
							Request->Note = MoveTemp(Note);
							EmitDraft(TEXT("draft"), *Request);
						}
					})
				]
			];

			TSharedRef<SHorizontalBox> Actions = SNew(SHorizontalBox);
			Actions->AddSlot().AutoWidth()
			[
				SNew(SBox).MinDesiredHeight(28)
				[
					SNew(SButton).ButtonStyle(&Style.Send).ContentPadding(FMargin(10, 4))
					.IsEnabled_Lambda([Request]
					{
						return Request->CanSend();
					})
					.OnClicked_Lambda([this, Request]
					{
						return Send(*Request);
					})
					[
						SNew(STextBlock).Font(Font(11)).ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([Request]
						{
							return SendLabel(*Request);
						})
					]
				]
			];
			Actions->AddSlot().AutoWidth().Padding(6, 0)
			[
				ShownWhen([Request] { return Request->bHasDraft; }, ActionButton(Request, LOCTEXT("Cancel", "Cancel"), TEXT("cancel")))
			];
			Content->AddSlot().AutoHeight()
			[
				Actions
			];
			Content->AddSlot().AutoHeight().Padding(0, 8, 0, 0)
			[
				SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Hex(TEXT("#f2a59c"))).AutoWrapText(true)
				.Text_Lambda([Request]
				{
					return Request->Error.IsEmpty() ? Request->DeliveryError : Request->Error;
				})
				.Visibility_Lambda([Request]
				{
					return Request->Error.IsEmpty() && Request->DeliveryError.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
				})
			];
			Content->AddSlot().AutoHeight().Padding(0, 8, 0, 0)
			[
				ShownWhen([Request] { return Request->bCanRecover; },
					ActionButton(Request, LOCTEXT("RecoverFeedback", "Use this feedback for the current request"), TEXT("reconfirm")))
			];
			Content->AddSlot().AutoHeight().Padding(0, 8, 0, 0)
			[
				ShownWhen([Request] { return Request->bStorageIssue; },
					ActionButton(Request, LOCTEXT("RetryDraftStorage", "Retry draft storage"), TEXT("retryDraft")))
			];
			return SNew(SScrollBox)
				+ SScrollBox::Slot().Padding(12)
				[
					Content
				];
		}

		static TSharedRef<SWidget> Separator()
		{
			return SNew(SBox).HeightOverride(1)
				[
					SNew(SImage).Image(FAppStyle::GetBrush("WhiteBrush")).ColorAndOpacity(Appearance::Border)
				];
		}

		TSharedRef<SWidget> Card(const TSharedPtr<FRequest>& Request, const TWeakPtr<SLevelViewport>& WeakViewport, bool bShowCloseButton = true)
		{
			TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
			Content->AddSlot().AutoHeight().Padding(10)
			[
				CardHeader(Request, WeakViewport, bShowCloseButton)
			];
			Content->AddSlot().AutoHeight()
			[
				Separator()
			];
			Content->AddSlot().FillHeight(1)
			[
				CardBody(Request)
			];
			Content->AddSlot().AutoHeight()
			[
				Separator()
			];
			Content->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(12, 8)
			[
				ActionButton(Request, LOCTEXT("DismissRequest", "Dismiss request"), TEXT("dismiss"))
			];
			return SNew(SBox)
				.WidthOverride_Lambda([WeakViewport]
				{
					const TSharedPtr<SLevelViewport> Viewport = WeakViewport.Pin();
					return Viewport ? FMath::Min(330.0, FMath::Max(180.0, Viewport->GetCachedGeometry().GetLocalSize().X - 32.0)) : 330.0;
				})
				.MaxDesiredHeight_Lambda([WeakViewport]
				{
					const TSharedPtr<SLevelViewport> Viewport = WeakViewport.Pin();
					return Viewport ? FMath::Max(140.0, Viewport->GetCachedGeometry().GetLocalSize().Y - 96.0) : 480.0;
				})
				[
					SNew(SBorder).Padding(1).BorderImage(&Style.Card).BorderBackgroundColor(FLinearColor::White)
					[
						Content
					]
				];
		}

		/** Same-target requests share one scrollable stack instead of competing for one hit-test rectangle. */
		TSharedRef<SWidget> BadgeStack(const TArray<TSharedPtr<FRequest>>& RequestsAtAnchor, const TWeakPtr<SLevelViewport>& WeakViewport)
		{
			TSharedRef<SScrollBox> Badges = SNew(SScrollBox);
			for (const TSharedPtr<FRequest>& Request : RequestsAtAnchor)
			{
				Badges->AddSlot().Padding(0, 0, 0, 4)
				[
					SNew(SBox)
					.Visibility_Lambda([this, Request, WeakViewport]
					{
						FVector2D Position;
						return Project(*Request, WeakViewport, Position) ? EVisibility::Visible : EVisibility::Collapsed;
					})
					[
						Badge(Request, WeakViewport)
					]
				];
			}
			return SNew(SBox)
				.WidthOverride_Lambda([WeakViewport]
				{
					const TSharedPtr<SLevelViewport> Viewport = WeakViewport.Pin();
					return Viewport ? FMath::Min(240.0, FMath::Max(1.0, Viewport->GetCachedGeometry().GetLocalSize().X - 8.0)) : 240.0;
				})
				.MaxDesiredHeight_Lambda([this, RequestsAtAnchor, WeakViewport]
				{
					FVector2D Position;
					const TSharedPtr<SLevelViewport> Viewport = WeakViewport.Pin();
					if (Viewport && ProjectFirstVisible(RequestsAtAnchor, WeakViewport, Position))
					{
						return FMath::Max(1.0, Viewport->GetCachedGeometry().GetLocalSize().Y - Position.Y - 8.0);
					}
					return 38.0;
				})
				.Visibility_Lambda([this, RequestsAtAnchor, WeakViewport]
				{
					FVector2D Position;
					return ProjectFirstVisible(RequestsAtAnchor, WeakViewport, Position) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					Badges
				];
		}

		void Rebuild()
		{
			RemoveOverlays();
			bRebuild = false;
			const TSharedPtr<ILevelEditor> LevelEditor = GetLevelEditor();
			if (!LevelEditor || Requests.IsEmpty())
			{
				return;
			}
			const TMap<FString, TArray<TSharedPtr<FRequest>>> Groups = GroupRequests(Requests);
			const TSharedPtr<FRequest> ActiveRequest = Requests.FindRef(ActiveId);
			const TSharedPtr<SLevelViewport> ActiveLevelViewport = ActiveViewport.Pin();
			for (const TSharedPtr<SLevelViewport>& Viewport : LevelEditor->GetViewports())
			{
				if (!Viewport)
				{
					continue;
				}
				const TWeakPtr<SLevelViewport> WeakViewport = Viewport;
				TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas)
					.Visibility_Lambda([WeakViewport]
					{
						const TSharedPtr<SLevelViewport> PinnedViewport = WeakViewport.Pin();
						return PinnedViewport && IsViewportVisible(*PinnedViewport) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
					});
				for (const TPair<FString, TArray<TSharedPtr<FRequest>>>& Group : Groups)
				{
					const TArray<TSharedPtr<FRequest>>& RequestsAtAnchor = Group.Value;
					Canvas->AddSlot().AutoSize(true)
					.Offset_Lambda([this, RequestsAtAnchor, WeakViewport]
					{
						FVector2D Position = FVector2D::ZeroVector;
						ProjectFirstVisible(RequestsAtAnchor, WeakViewport, Position);
						return FMargin(Position.X, Position.Y, 0, 0);
					})
					[
						BadgeStack(RequestsAtAnchor, WeakViewport)
					];
				}
				if (ActiveRequest && ActiveLevelViewport == Viewport)
				{
					Canvas->AddSlot().Anchors(FAnchors(1, 0)).Alignment(FVector2D(1, 0)).Offset(FMargin(-16, 64, 0, 0)).AutoSize(true)
					[
						Card(ActiveRequest, WeakViewport)
					];
				}
				Viewport->AddOverlayWidget(Canvas);
				Overlays.Add({Viewport, Canvas});
			}
		}

		bool HaveViewportsChanged() const
		{
			const TSharedPtr<ILevelEditor> LevelEditor = GetLevelEditor();
			if (!LevelEditor || Requests.IsEmpty())
			{
				return false;
			}
			const TArray<TSharedPtr<SLevelViewport>> Viewports = LevelEditor->GetViewports();
			return Viewports.Num() != Overlays.Num() || Overlays.ContainsByPredicate([&Viewports](const FOverlay& Overlay)
			{
				return !Viewports.Contains(Overlay.Viewport.Pin());
			});
		}

		/** True when any highlight was lost or must be re-asserted on its proxy. */
		bool RefreshHighlights() const
		{
			bool bLost = false;
			for (const FHighlight& Highlight : Highlights)
			{
				UPrimitiveComponent* Primitive = Highlight.Component.Get();
				if (!Primitive || Primitive->SceneProxy != Highlight.AppliedProxy || Primitive->SelectionOutlineColorIndex != Highlight.AppliedSlot)
				{
					bLost = true;
					continue;
				}
				// Editor selection changes push their own proxy selection state; re-assert ours without touching GEditor's selection.
				Primitive->SceneProxy->SetSelection_GameThread(true, false);
			}
			return bLost;
		}


		bool Tick(float DeltaTime)
		{
			if (!Browser.IsValid())
			{
				return true;
			}
			if (bRebuild || (!Requests.IsEmpty() && Overlays.IsEmpty()))
			{
				Rebuild();
			}

			const double Now = FPlatformTime::Seconds();
			for (const TPair<FString, TSharedPtr<FRequest>>& Pair : Requests)
			{
				FRequest& Request = *Pair.Value;
				if (Request.bBusy && Request.SendStartedSeconds > 0.0 && Now - Request.SendStartedSeconds > DeliveryTimeoutSeconds)
				{
					Request.bBusy = false;
					Request.DeliveryError =
						LOCTEXT("DeliveryUnconfirmed", "Feedback delivery has not been confirmed. Check the agent in Unreal Canvas before retrying.");
					Request.SendStartedSeconds = 0.0;
				}
			}

			if (Now - LastViewportPollSeconds < ViewportPollSeconds)
			{
				return true;
			}
			LastViewportPollSeconds = Now;

			bRebuild |= HaveViewportsChanged();
			const bool bVisible = HasVisibleLevelViewport();
			if (bVisible != bHadVisibleView)
			{
				bHighlightsDirty = true;
				bHadVisibleView = bVisible;
			}
			bHighlightsDirty |= RefreshHighlights();
			for (const TPair<FString, TSharedPtr<FRequest>>& Pair : Requests)
			{
				bHighlightsDirty |= Pair.Value->RefreshOutlineEligibility();
			}
			if (bHighlightsDirty)
			{
				bHighlightsDirty = false;
				UpdateHighlights();
			}
			return true;
		}

		/** Resolves each path to an actor in the current editor world, keeping null for misses so the request stays bound to them. */
		static bool TryBindActors(const TArray<TSharedPtr<FJsonValue>>& Paths, FRequest& Request)
		{
			const UWorld* World = GetEditorWorld();
			TArray<FString> TargetPaths;
			for (const TSharedPtr<FJsonValue>& PathValue : Paths)
			{
				FString Path;
				if (!PathValue->TryGetString(Path))
				{
					return false;
				}
				TargetPaths.AddUnique(Path);
				AActor* Actor = World ? FindObject<AActor>(nullptr, *Path) : nullptr;
				Request.Actors.Add(Actor != nullptr && IsValid(Actor) && Actor->GetWorld() == World ? Actor : nullptr);
			}
			Request.TargetKey = MakeTargetKey(MoveTemp(TargetPaths));
			return true;
		}

		static bool TryBindAsset(const TArray<TSharedPtr<FJsonValue>>& Paths, FRequest& Request)
		{
			if (Paths.IsEmpty() || Paths.Num() > Limits::TargetPaths) return false;
			TArray<FString> AssetPaths;
			for (const TSharedPtr<FJsonValue>& Value : Paths)
			{
				FString Path;
				if (!Value.IsValid() || !Value->TryGetString(Path) || !Path.StartsWith(TEXT("/")) || Path.Len() > 2048
					|| AssetPaths.Contains(Path)) return false;
				AssetPaths.Add(Path);
			}
			Request.AssetPaths = MoveTemp(AssetPaths);
			Request.TargetKey = MakeTargetKey(Request.AssetPaths);
			return true;
		}

		void HandleUpsert(const FJsonObject& Message, const FString& Id, const FString& Key)
		{
			const uint16 MCPPort = GetMCPServerPort();
			double MessagePort = 0.0;
			if (MCPPort == 0 || !Message.TryGetNumberField(TEXT("mcpPort"), MessagePort) || MessagePort != MCPPort)
			{
				return;
			}

			const TSharedPtr<FJsonObject>* AuthoredFeedback = nullptr;
			if (Message.HasField(TEXT("feedback")) && (!Message.TryGetObjectField(TEXT("feedback"), AuthoredFeedback)
				|| !SupportsFeedback(**AuthoredFeedback, Id, GetStringArrayField(Message, TEXT("paths"))))) return;
			TSharedPtr<FRequest> Request = Requests.FindRef(Id);
			const bool bWasAsset = Request && Request->IsAsset();
			if (!Request || Request->Key != Key)
			{
				const TArray<TSharedPtr<FJsonValue>>* Paths = nullptr;
				if ((!Request && Requests.Num() >= Limits::Requests)
					|| !Message.TryGetArrayField(TEXT("paths"), Paths) || Paths->IsEmpty() || Paths->Num() > Limits::TargetPaths)
				{
					return;
				}
				TSharedPtr<FRequest> NewRequest = MakeShared<FRequest>();
				NewRequest->Id = Id;
				NewRequest->Key = Key;
				const bool bAsset = GetStringField(Message, TEXT("targetKind")) == TEXT("asset");
				if (!(bAsset ? TryBindAsset(*Paths, *NewRequest) : TryBindActors(*Paths, *NewRequest)))
				{
					return;
				}
				if (Request)
				{
					CloseAssetReview(Request->Id, Request->Key);
				}
				Request = NewRequest;
				Requests.Add(Id, Request);
				bRebuild = true;
				bHighlightsDirty = true;
			}

			Request->Name = GetStringField(Message, TEXT("name"), Limits::LabelLength);
			Request->Summary = GetStringField(Message, TEXT("summary"), Limits::TextLength);
			const FLinearColor NewColor = Appearance::Hex(*GetStringField(Message, TEXT("color")));
			if (Request->Color != NewColor)
			{
				Request->Color = NewColor;
				Request->UpdateStyle();
				bHighlightsDirty = true;
				bRebuild = true;
			}

			const TSharedPtr<FJsonObject>* Feedback = nullptr;
			if (Message.TryGetObjectField(TEXT("feedback"), Feedback) && !Request->Feedback.IsValid())
			{
				Request->Feedback = *Feedback;
				bRebuild = true;
			}

			// Local edits bump DraftRevision; an older echo from the page must not overwrite them.
			if (GetNumberField(Message, TEXT("draftRevision")) >= Request->DraftRevision)
			{
				Request->DraftRevision = static_cast<int64>(GetNumberField(Message, TEXT("draftRevision")));
				const TSharedPtr<FJsonObject>* Draft = nullptr;
				const TSharedPtr<FJsonObject>* Answers = nullptr;
				if (Request->Feedback.IsValid() && Message.TryGetObjectField(TEXT("feedbackDraft"), Draft)
					&& GetStringField(**Draft, TEXT("requestId")) == GetStringField(*Request->Feedback, TEXT("id"))
					&& (*Draft)->TryGetObjectField(TEXT("answers"), Answers))
				{
					Request->Answers = *Answers;
				}
				FString Decision = GetStringField(Message, TEXT("decision"));
				TArray<FString> Chips = GetStringArrayField(Message, TEXT("chips"), Limits::Chips, Limits::LabelLength);
				if (Request->Decision != Decision || Request->Chips != Chips)
				{
					bRebuild = true;
				}
				Request->Note = GetStringField(Message, TEXT("note"), Request->Feedback.IsValid() ? 8000 : Limits::NoteLength);
				Request->Decision = MoveTemp(Decision);
				Request->Chips = MoveTemp(Chips);
				Request->Rating = FMath::Clamp(static_cast<int32>(GetNumberField(Message, TEXT("rating"))), 0, 5);
			}

			const bool bDeferred = GetBoolField(Message, TEXT("deferred"));
			Request->bHasDraft = GetBoolField(Message, TEXT("hasDraft"));
			Request->bCanRecover = GetBoolField(Message, TEXT("canRecover"));
			Request->bStorageIssue = GetBoolField(Message, TEXT("storageIssue"));
			Request->bReady = GetBoolField(Message, TEXT("ready"));
			Request->bBusy = GetBoolField(Message, TEXT("busy"));
			Request->IconState = ParseIconState(GetStringField(Message, TEXT("iconState")), bDeferred);
			Request->Error = FText::FromString(GetStringField(Message, TEXT("error"), Limits::TextLength));

			Request->Status = FText::FromString(GetStringField(Message, TEXT("status"), Limits::TextLength));
			if (Request->Status.IsEmpty())
			{
				Request->Status = bDeferred ? LOCTEXT("SavedForLater", "Saved for later") : LOCTEXT("NeedsInput", "Needs your input");
			}
			Request->RequestLabel = FText::FromString(GetStringField(Message, TEXT("requestLabel"), Limits::LabelLength));
			if (Request->RequestLabel.IsEmpty())
			{
				Request->RequestLabel = LOCTEXT("NeedsInput", "Needs your input");
			}
			if (bWasAsset || Request->IsAsset())
			{
				RefreshAssetIndicators();
			}
		}

		void HandleOpen(const FJsonObject& Message, const TSharedPtr<FRequest>& Request, const FString& Key)
		{
			FText Error;
			if (Request && Request->Key == Key)
			{
				if (Request->IsAsset())
				{
					Error = OpenAsset(*Request);
				}
				else
				{
					FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
					Error = Open(*Request, LevelEditorModule ? LevelEditorModule->GetFirstActiveLevelViewport() : nullptr);
				}
			}
			else
			{
				Error = LOCTEXT("ReviewUnavailable", "The native review is not available yet. Try again.");
			}
			TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("type"), TEXT("result"));
			Result->SetStringField(TEXT("token"), GetStringField(Message, TEXT("token")));
			Result->SetBoolField(TEXT("ok"), Error.IsEmpty());
			Result->SetStringField(TEXT("error"), Error.ToString());
			Emit(Result);
		}

		void Receive(const FJsonObject& Message)
		{
			const FString Type = GetStringField(Message, TEXT("type"));
			if (Type == TEXT("hello"))
			{
				ResetRequests();
				TSharedRef<FJsonObject> Ready = MakeShared<FJsonObject>();
				Ready->SetStringField(TEXT("type"), TEXT("ready"));
				Ready->SetNumberField(TEXT("version"), 1);
				Ready->SetNumberField(TEXT("mcpPort"), GetMCPServerPort());
				Ready->SetBoolField(TEXT("assetCards"), true);
				Ready->SetBoolField(TEXT("multiAssetCards"), true);
				Ready->SetBoolField(TEXT("assetActivity"), true);
				Ready->SetNumberField(TEXT("feedbackVersion"), 1);
				Ready->SetBoolField(TEXT("fullFeedbackQuestion"), true);
				TArray<TSharedPtr<FJsonValue>> Components;
				for (const TCHAR* Kind : {TEXT("text"), TEXT("choice"), TEXT("pick"), TEXT("value"), TEXT("scale")})
				{
					Components.Add(MakeShared<FJsonValueString>(Kind));
				}
				Ready->SetArrayField(TEXT("feedbackComponents"), Components);
				Emit(Ready);
				return;
			}
			if (Type == TEXT("clear"))
			{
				ResetRequests();
				return;
			}

			const FString Id = GetStringField(Message, TEXT("chatId"));
			if (Type == TEXT("activity"))
			{
				if (Id.IsEmpty() || Id.Len() > Limits::IdLength || GetNumberField(Message, TEXT("mcpPort")) != GetMCPServerPort() ||
					GetMCPServerPort() == 0)
				{
					return;
				}
				const TArray<TSharedPtr<FJsonValue>>* Paths = nullptr;
				if (!Message.TryGetArrayField(TEXT("paths"), Paths) || Paths->Num() > Limits::TargetPaths)
				{
					return;
				}
				if (!AssetActivities.Contains(Id) && AssetActivities.Num() >= Limits::Requests)
				{
					return;
				}
				TArray<TSharedPtr<FRequest>> Activities;
				for (const TSharedPtr<FJsonValue>& Path : *Paths)
				{
					TSharedPtr<FRequest> Activity = MakeShared<FRequest>();
					if (!TryBindAsset({Path}, *Activity))
					{
						return;
					}
					Activity->Id = Id;
					Activity->bActivityOnly = true;
					Activity->Name = GetStringField(Message, TEXT("name"), Limits::LabelLength);
					Activity->Summary = Activity->Name;
					Activity->Status = FText::FromString(GetStringField(Message, TEXT("status"), Limits::TextLength));
					Activity->IconState = GetStringField(Message, TEXT("iconState")) == TEXT("thinking") ? EIconState::Thinking : EIconState::Working;
					Activity->Color = Appearance::Hex(*GetStringField(Message, TEXT("color")));
					Activity->UpdateStyle();
					Activities.Add(Activity);
				}
				if (Activities.IsEmpty())
				{
					AssetActivities.Remove(Id);
				}
				else
				{
					AssetActivities.Add(Id, MoveTemp(Activities));
				}
				RefreshAssetIndicators();
				return;
			}
			const FString Key = GetStringField(Message, TEXT("requestKey"));
			if (Id.IsEmpty() || Key.IsEmpty() || Id.Len() > Limits::IdLength || Key.Len() > Limits::KeyLength)
			{
				return;
			}
			if (Type == TEXT("upsert"))
			{
				HandleUpsert(Message, Id, Key);
				return;
			}

			const TSharedPtr<FRequest> Request = Requests.FindRef(Id);
			if (Type == TEXT("open"))
			{
				HandleOpen(Message, Request, Key);
				return;
			}
			if (!Request || Request->Key != Key)
			{
				return;
			}
			if (Type == TEXT("remove") || Type == TEXT("sent"))
			{
				CloseAssetReview(Id, Key);
				Requests.Remove(Id);
				if (ActiveId == Id)
				{
					ActiveId.Empty();
				}
				bRebuild = true;
				bHighlightsDirty = true;
				if (Request->IsAsset())
				{
					RefreshAssetIndicators();
				}
			}
			else if (Type == TEXT("partial"))
			{
				Request->bBusy = false;
				CloseAssetReview(Id, Key);
				if (ActiveId == Id) ActiveId.Empty();
				bRebuild = true;
			}
			else if (Type == TEXT("error"))
			{
				Request->DeliveryError = FText::FromString(GetStringField(Message, TEXT("error"), Limits::TextLength));
				Request->bBusy = false;
			}
		}
	};

	struct FAssetIndicators : public TSharedFromThis<FAssetIndicators>
	{
		struct FWidget
		{
			FString ObjectPath;
			TWeakPtr<SBox> Container;
		};

		FDelegateHandle GeneratorHandle;
		TArray<FPresenter*> Presenters;
		TArray<FWidget> Widgets;

		bool UpdateWidget(const FWidget& Widget) const
		{
			const TSharedPtr<SBox> Container = Widget.Container.Pin();
			if (!Container)
			{
				return false;
			}
			const TSharedRef<SWrapBox> Badges = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(2, 2));
			int32 RequestCount = 0;
			for (FPresenter* Presenter : Presenters)
			{
				for (const TSharedPtr<FRequest>& Request : Presenter->FindAssetRequests(Widget.ObjectPath))
				{
					++RequestCount;
					Badges->AddSlot()
					[
						SNew(SBox).WidthOverride(20).HeightOverride(20)
						[
							SNew(SButton).ButtonStyle(FAppStyle::Get(), "NoBorder").ContentPadding(0)
							.ToolTipText(FText::Format(LOCTEXT("AssetAgentTooltip", "{0}: {1}"),
								FText::FromString(Request->Name), Request->Status))
							.OnClicked_Lambda([Presenter, Request, Lifetime = Presenter->Alive]
							{
								if (*Lifetime && Presenter->IsCurrentAssetRequest(Request))
								{
									Request->Error = Request->bActivityOnly ? Presenter->FocusAsset(*Request) : Presenter->OpenAsset(*Request);
								}
								return FReply::Handled();
							})
							[
								FPresenter::Glyph(Request, 18)
							]
						]
					];
				}
			}
			Container->SetContent(Badges);
			Container->SetVisibility(RequestCount > 0 ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
			return true;
		}

		TSharedRef<SWidget> Generate(const FAssetData& AssetData)
		{
			Widgets.RemoveAll([](const FWidget& Widget)
			{
				return !Widget.Container.IsValid();
			});
			const TSharedRef<SBox> Container = SNew(SBox);
			const FWidget Widget{AssetData.GetObjectPathString(), Container};
			Widgets.Add(Widget);
			UpdateWidget(Widget);
			// Keep the host even when idle: future activity updates this widget directly.
			return Container;
		}

		void Refresh()
		{
			for (int32 Index = Widgets.Num() - 1; Index >= 0; --Index)
			{
				if (!UpdateWidget(Widgets[Index]))
				{
					Widgets.RemoveAtSwap(Index);
				}
			}
		}
	};

#if WITH_DEV_AUTOMATION_TESTS
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMultiAssetReviewTest,
		"UnrealCanvas.SceneReview.MultiAssetTargets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUnrealCanvasMultiAssetReviewTest::RunTest(const FString& Parameters)
	{
		FRequest Request;
		const TArray<FString> AssetPaths = {TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Cone.Cone")};
		TArray<TSharedPtr<FJsonValue>> Paths;
		for (const FString& Path : AssetPaths) Paths.Add(MakeShared<FJsonValueString>(Path));
		TestTrue(TEXT("Multiple asset targets bind"), FPresenter::TryBindAsset(Paths, Request));
		TestTrue(TEXT("Asset identity and ordering survive"), Request.IsAsset() && Request.AssetPaths == AssetPaths);
		TestEqual(TEXT("Grouping includes every asset"), Request.TargetKey, MakeTargetKey(AssetPaths));
		FPresenter Presenter(nullptr);
		Presenter.Requests.Add(TEXT("agent"), MakeShared<FRequest>(Request));
		for (const FString& Path : AssetPaths)
			TestEqual(TEXT("Every candidate carries the review badge"), Presenter.FindAssetRequests(Path).Num(), 1);
		TestEqual(TEXT("Unrelated asset has no badge"), Presenter.FindAssetRequests(TEXT("/Game/Other.Other")).Num(), 0);
		Paths.Add(MakeShared<FJsonValueString>(AssetPaths[0]));
		TestFalse(TEXT("Duplicate paths cannot shift pick identity"), FPresenter::TryBindAsset(Paths, Request));
		Paths.Reset();
		TestFalse(TEXT("Empty target set is rejected"), FPresenter::TryBindAsset(Paths, Request));
		for (int32 Index = 0; Index < Limits::TargetPaths; ++Index)
			Paths.Add(MakeShared<FJsonValueString>(TEXT("/Game/") + FString::ChrN(300, TCHAR('a')) + FString::FromInt(Index)));
		TestTrue(TEXT("Twenty long asset paths accepted"), FPresenter::TryBindAsset(Paths, Request));
		Paths.Add(MakeShared<FJsonValueString>(TEXT("/Game/Extra.Extra")));
		TestFalse(TEXT("Target count remains bounded"), FPresenter::TryBindAsset(Paths, Request));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasReviewIdentityArraysTest,
		"UnrealCanvas.SceneReview.FeedbackIdentityArrays", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUnrealCanvasReviewIdentityArraysTest::RunTest(const FString& Parameters)
	{
		const FString LongPath = TEXT("/Game/BarryGameTest/Maps/TestMap.TestMap:PersistentLevel.PCG_CartoonForest_Background_yioqcvq1oo19_2125587868");
		TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Paths, Targets, TargetIds;
		for (int32 Index = 0; Index < Limits::TargetPaths; ++Index)
		{
			const FString Path = LongPath + FString::FromInt(Index);
			const FString Id = FString::Printf(TEXT("target-%d"), Index);
			Paths.Add(MakeShared<FJsonValueString>(Path));
			TargetIds.Add(MakeShared<FJsonValueString>(Id));
			TSharedRef<FJsonObject> Target = MakeShared<FJsonObject>();
			Target->SetStringField(TEXT("id"), Id);
			Target->SetStringField(TEXT("kind"), TEXT("unreal"));
			Target->SetStringField(TEXT("path"), Path);
			Targets.Add(MakeShared<FJsonValueObject>(Target));
		}
		Message->SetArrayField(TEXT("paths"), Paths);
		const auto ReadPaths = GetStringArrayField(*Message, TEXT("paths"));
		TestEqual(TEXT("All twenty actor paths survive"), ReadPaths.Num(), Limits::TargetPaths);
		TestEqual(TEXT("Long actor paths remain exact"), ReadPaths[0], LongPath + TEXT("0"));

		TSharedRef<FJsonObject> Pick = MakeShared<FJsonObject>();
		Pick->SetStringField(TEXT("id"), TEXT("pick"));
		Pick->SetStringField(TEXT("kind"), TEXT("pick"));
		Pick->SetArrayField(TEXT("targetIds"), TargetIds);
		TestEqual(TEXT("All twenty pick candidates survive"), GetStringArrayField(*Pick, TEXT("targetIds")).Num(), Limits::TargetPaths);
		TSharedRef<FJsonObject> Feedback = MakeShared<FJsonObject>();
		Feedback->SetNumberField(TEXT("version"), 1);
		Feedback->SetStringField(TEXT("id"), TEXT("request"));
		Feedback->SetStringField(TEXT("chatId"), TEXT("agent"));
		Feedback->SetArrayField(TEXT("targets"), Targets);
		Feedback->SetArrayField(TEXT("components"), {MakeShared<FJsonValueObject>(Pick)});
		TestTrue(TEXT("Native validation accepts long paths and twenty candidates"), SupportsFeedback(*Feedback, TEXT("agent"), ReadPaths));
		Targets[0]->AsObject()->SetStringField(TEXT("path"), LongPath.Left(100));
		TestFalse(TEXT("Mismatched paths remain invalid"), SupportsFeedback(*Feedback, TEXT("agent"), ReadPaths));

		Message->SetArrayField(TEXT("selected"), TargetIds);
		TestEqual(TEXT("All twenty selected answers survive"), GetStringArrayField(*Message, TEXT("selected")).Num(), Limits::TargetPaths);
		Message->SetArrayField(TEXT("chips"), Paths);
		const auto Chips = GetStringArrayField(*Message, TEXT("chips"), Limits::Chips, Limits::LabelLength);
		TestEqual(TEXT("Legacy chip count remains bounded"), Chips.Num(), Limits::Chips);
		TestEqual(TEXT("Legacy chip labels remain bounded"), Chips[0].Len(), Limits::LabelLength);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasReviewOutlineEligibilityTest,
		"UnrealCanvas.SceneReview.OutlineEligibilityRecovery", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUnrealCanvasReviewOutlineEligibilityTest::RunTest(const FString& Parameters)
	{
		FOutlineEligibility Eligibility;
		TestTrue(TEXT("Initial visibility refreshes outlines"), Eligibility.Update(true, {}));
		TestFalse(TEXT("Unchanged visibility avoids rebuilds"), Eligibility.Update(true, {}));
		TestTrue(TEXT("Hiding the last target removes outlines"), Eligibility.Update(false, {}));
		TestFalse(TEXT("A hidden target does not repeatedly rebuild"), Eligibility.Update(false, {}));
		TestTrue(TEXT("Unhiding refreshes even when no previous highlight survived"), Eligibility.Update(true, {}));

		// The tracker compares snapshots; these entries need no live actors or render thread.
		FRenderableComponents Components;
		Components.Emplace(TWeakObjectPtr<UPrimitiveComponent>(), nullptr);
		TestTrue(TEXT("A component becoming renderable refreshes outlines"), Eligibility.Update(true, Components));
		TestFalse(TEXT("The same renderable snapshot avoids rebuilds"), Eligibility.Update(true, Components));
		TestTrue(TEXT("Losing every proxy refreshes outlines"), Eligibility.Update(true, {}));
		TestTrue(TEXT("A proxy returning refreshes an empty highlight set"), Eligibility.Update(true, Components));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasReviewBadgeGroupingTest,
		"UnrealCanvas.SceneReview.SameTargetBadgeGrouping", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUnrealCanvasReviewBadgeGroupingTest::RunTest(const FString& Parameters)
	{
		const FString ForwardKey = MakeTargetKey({TEXT("/Game/Map.ActorA"), TEXT("/Game/Map.ActorB")});
		const FString ReverseKey = MakeTargetKey({TEXT("/Game/Map.ActorB"), TEXT("/Game/Map.ActorA")});
		TestEqual(TEXT("Target order does not split identical actor sets"), ForwardKey, ReverseKey);

		const auto MakeRequest = [](const TCHAR* Id, const FString& TargetKey)
		{
			TSharedPtr<FRequest> Request = MakeShared<FRequest>();
			Request->Id = Id;
			Request->TargetKey = TargetKey;
			return Request;
		};
		const TSharedPtr<FRequest> First = MakeRequest(TEXT("agent-a"), ForwardKey);
		const TSharedPtr<FRequest> Second = MakeRequest(TEXT("agent-b"), ReverseKey);
		const TSharedPtr<FRequest> Other = MakeRequest(TEXT("agent-c"), MakeTargetKey({TEXT("/Game/Map.ActorC")}));
		TMap<FString, TSharedPtr<FRequest>> Requests;
		Requests.Add(Second->Id, Second);
		Requests.Add(Other->Id, Other);
		Requests.Add(First->Id, First);

		const TMap<FString, TArray<TSharedPtr<FRequest>>> Groups = GroupRequests(Requests);
		TestEqual(TEXT("Different actor sets retain separate anchors"), Groups.Num(), 2);
		const TArray<TSharedPtr<FRequest>>* Shared = Groups.Find(ForwardKey);
		if (!TestNotNull(TEXT("The shared anchor exists"), Shared))
		{
			return false;
		}
		if (!TestEqual(TEXT("Both agent requests remain in the shared badge stack"), Shared->Num(), 2))
		{
			return false;
		}
		TestTrue(TEXT("Stable ordering does not depend on map insertion order"), (*Shared)[0] == First && (*Shared)[1] == Second);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasReviewIconStateTest,
		"UnrealCanvas.SceneReview.IconStateParsing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUnrealCanvasReviewIconStateTest::RunTest(const FString& Parameters)
	{
		TestTrue(TEXT("Missing state on a live request waves"), ParseIconState(FString(), false) == EIconState::Notification);
		TestTrue(TEXT("Missing state on a deferred request idles"), ParseIconState(FString(), true) == EIconState::Idle);
		TestTrue(TEXT("Explicit state wins over deferral"), ParseIconState(TEXT("working"), true) == EIconState::Working);
		TestTrue(TEXT("Unknown states render a static glyph"), ParseIconState(TEXT("bogus"), false) == EIconState::Static);
		return true;
	}
#endif // WITH_DEV_AUTOMATION_TESTS
}

bool UUnrealCanvasAssetReviewSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningCommandlet() && Super::ShouldCreateSubsystem(Outer);
}

void UUnrealCanvasAssetReviewSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	using namespace UE::UnrealCanvasBridge::Private::SceneReview;
	Indicators = MakeShared<FAssetIndicators>();
	FContentBrowserModule& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	Indicators->GeneratorHandle = ContentBrowser.AddAssetViewExtraStateGenerator(FAssetViewExtraStateGenerator(
		FOnGenerateAssetViewExtraStateIndicators::CreateSP(Indicators.ToSharedRef(), &FAssetIndicators::Generate),
		FOnGenerateAssetViewExtraStateIndicators()));
}

void UUnrealCanvasAssetReviewSubsystem::Deinitialize()
{
	if (Indicators)
	{
		if (FContentBrowserModule* ContentBrowser = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser")))
		{
			ContentBrowser->RemoveAssetViewExtraStateGenerator(Indicators->GeneratorHandle);
		}
		Indicators->Presenters.Empty();
		Indicators->Refresh();
		Indicators.Reset();
	}
	Super::Deinitialize();
}

void UUnrealCanvasAssetReviewSubsystem::RegisterPresenter(UE::UnrealCanvasBridge::Private::SceneReview::FPresenter* Presenter)
{
	if (Indicators)
	{
		Indicators->Presenters.AddUnique(Presenter);
		Indicators->Refresh();
	}
}

void UUnrealCanvasAssetReviewSubsystem::UnregisterPresenter(UE::UnrealCanvasBridge::Private::SceneReview::FPresenter* Presenter)
{
	if (Indicators)
	{
		Indicators->Presenters.Remove(Presenter);
		Indicators->Refresh();
	}
}

void UUnrealCanvasAssetReviewSubsystem::RefreshIndicators()
{
	if (Indicators)
	{
		Indicators->Refresh();
	}
}

FUnrealCanvasSceneReview::FUnrealCanvasSceneReview(TSharedPtr<SWebBrowser> Browser)
	: Presenter(MakeUnique<UE::UnrealCanvasBridge::Private::SceneReview::FPresenter>(MoveTemp(Browser)))
{
}

FUnrealCanvasSceneReview::~FUnrealCanvasSceneReview() = default;

bool FUnrealCanvasSceneReview::HandleConsoleMessage(const FString& Message)
{
	using namespace UE::UnrealCanvasBridge::Private::SceneReview;
	if (!Message.StartsWith(ScenePrefix, ESearchCase::CaseSensitive))
	{
		return false;
	}
	HandleJson(Message.RightChop(FCString::Strlen(ScenePrefix)));
	return true;
}

void FUnrealCanvasSceneReview::HandleJson(const FString& Json)
{
	using namespace UE::UnrealCanvasBridge::Private::SceneReview;
	if (Json.Len() > Limits::MessageLength)
	{
		return;
	}
	auto Receive = [WeakThis = AsWeak(), Json]
	{
		const TSharedPtr<FUnrealCanvasSceneReview> This = WeakThis.Pin();
		TSharedPtr<FJsonObject> Message;
		if (This && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Message) && Message)
		{
			This->Presenter->Receive(*Message);
		}
	};
	if (IsInGameThread())
	{
		Receive();
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(Receive));
	}
}

#undef LOCTEXT_NAMESPACE
