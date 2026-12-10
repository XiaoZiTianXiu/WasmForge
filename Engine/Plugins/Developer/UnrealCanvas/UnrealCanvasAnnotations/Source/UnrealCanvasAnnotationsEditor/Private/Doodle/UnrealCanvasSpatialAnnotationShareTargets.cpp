// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Doodle/UnrealCanvasSpatialAnnotationShareTargets.h"
#include "Doodle/UnrealCanvasSpatialAnnotationMode.h"

#include "Async/Async.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Internationalization/Text.h"
#include "Logging/LogMacros.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Share/DoodleEditorShareRequest.h"
#include "Share/DoodleEditorShareTarget.h"
#include "Share/DoodleEditorShareTargetHandle.h"
#include "Share/DoodleEditorShareTargetRegistry.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "Textures/SlateIcon.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/NameTypes.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasSpatialAnnotationShareTargets"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasCardShare, Log, All);

namespace UnrealCanvasSpatialAnnotation
{
	namespace
	{
		/** Name of the toolset that UnrealCanvasBridge registers for the tools of the Unreal Canvas server. */
		const TCHAR* const CanvasToolsetName = TEXT("UnrealCanvasBridge");

		/** Part of a card that runs once the card is placed. */
		enum class ERunAfterPlace : uint8
		{
			Nothing,
			WholeCard,

			/** Only the card's viewport capture runs. The card's later runs reuse the capture. */
			ViewportCapture,
		};

		/** Settings of one card share target. */
		struct FCardSpec
		{
			FName Name;
			FText DisplayName;
			FText ToolTip;

			/** Exact name of the Unreal Canvas library script that makes the card. */
			FString ScriptName;

			ERunAfterPlace RunAfterPlace = ERunAfterPlace::Nothing;
		};

		/** Handles of the registered share targets. */
		TArray<UE::Doodle::FShareTargetHandle> GShareTargetHandles;

		/** Returns the toolset of the Unreal Canvas tools, or null while UnrealCanvasBridge has not registered it. */
		TSharedPtr<UE::ToolsetRegistry::FToolset> FindCanvasToolset()
		{
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			return Registry ? Registry->Find(CanvasToolsetName) : nullptr;
		}

		/** Shows a notification that fades out. */
		void Notify(const FText& Message, bool bSuccess)
		{
			FNotificationInfo Info(Message);
			Info.ExpireDuration = bSuccess ? 4.0f : 8.0f;
			if (const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
			{
				Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
			}
		}

		/** Returns Object as JSON text. */
		FString ToJsonText(const TSharedRef<FJsonObject>& Object)
		{
			FString Text;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
			FJsonSerializer::Serialize(Object, Writer);
			return Text;
		}

		/** Returns the object that Text holds as JSON, or null. */
		TSharedPtr<FJsonObject> ParseJsonObject(const FString& Text)
		{
			TSharedPtr<FJsonObject> Object;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
		}

		/** Calls the Canvas tool ToolName with Arguments, and passes its result to OnResult on the game thread. */
		void CallCanvasTool(UE::ToolsetRegistry::FToolset& Toolset, const TCHAR* ToolName, const TSharedRef<FJsonObject>& Arguments,
			TUniqueFunction<void(const TValueOrError<FString, FString>&)> OnResult)
		{
			// The tool runs in the Unreal Canvas page, so its reply arrives later and possibly on another thread.
			Toolset.ExecuteTool(ToolName, ToJsonText(Arguments)).Next(
				[OnResult = MoveTemp(OnResult)](TValueOrError<FString, FString> Result) mutable
				{
					AsyncTask(ENamedThreads::GameThread, [OnResult = MoveTemp(OnResult), Result = MoveTemp(Result)]()
						{
							OnResult(Result);
						});
				});
		}

		/**
		 * Returns the text that a Canvas tool replied with. Reports the failure and returns an empty string when the call
		 * did not reach the tool.
		 */
		FString ReadReplyText(const TValueOrError<FString, FString>& Result, const FCardSpec& Spec)
		{
			if (Result.HasError())
			{
				// The server refuses every call while no Unreal Canvas page is connected to it, which is the usual cause.
				UE_LOGF(LogUnrealCanvasCardShare, Warning, "Unreal Canvas did not run the tool for the %ls card: %ls", *Spec.ScriptName, *Result.GetError());
				Notify(FText::Format(LOCTEXT("NotConnected", "Could not create the {0} card. Open Unreal Canvas from Tools > Unreal Canvas, then try again."),
					FText::AsCultureInvariant(Spec.ScriptName)), /*bSuccess*/ false);
				return FString();
			}

			// MCPClientToolset wraps what the tool returned in {"text": ...}.
			const TSharedPtr<FJsonObject> Wrapper = ParseJsonObject(Result.GetValue());

			FString Text;
			if (!Wrapper || !Wrapper->TryGetStringField(TEXT("text"), Text) || Text.IsEmpty())
			{
				UE_LOGF(LogUnrealCanvasCardShare, Warning, "Unexpected reply from Unreal Canvas for the %ls card: %ls", *Spec.ScriptName, *Result.GetValue());
				Notify(FText::Format(LOCTEXT("UnexpectedReply", "Could not create the {0} card. Unreal Canvas sent a reply this editor cannot read."),
					FText::AsCultureInvariant(Spec.ScriptName)), /*bSuccess*/ false);
				return FString();
			}
			return Text;
		}

		/** Reports the reply of run_node on the card that Spec placed. */
		void HandleRunReply(const FCardSpec& Spec, const TValueOrError<FString, FString>& Result)
		{
			const FString Text = ReadReplyText(Result, Spec);
			if (Text.IsEmpty())
			{
				return;
			}

			// run_node replies in plain text. A run that starts says so first; anything else is why it did not start.
			if (Text.StartsWith(TEXT("Started running")))
			{
				const FText Message = Spec.RunAfterPlace == ERunAfterPlace::ViewportCapture
					? LOCTEXT("PlacedAndCapturing", "Placed the {0} card on Unreal Canvas and started its viewport capture.")
					: LOCTEXT("PlacedAndRunning", "Placed the {0} card on Unreal Canvas and started it.");
				Notify(FText::Format(Message, FText::AsCultureInvariant(Spec.ScriptName)), /*bSuccess*/ true);
				return;
			}

			UE_LOGF(LogUnrealCanvasCardShare, Warning, "Unreal Canvas did not run the %ls card: %ls", *Spec.ScriptName, *Text);
			Notify(FText::Format(LOCTEXT("PlacedNotRun", "Placed the {0} card on Unreal Canvas, but it did not start: {1}"),
				FText::AsCultureInvariant(Spec.ScriptName), FText::FromString(Text)), /*bSuccess*/ false);
		}

		/** Finds the viewport capture in the reply of read_graph on the card's interior, and runs only that capture. */
		void HandleInteriorReply(const FCardSpec& Spec, const TWeakPtr<UE::ToolsetRegistry::FToolset>& WeakToolset, const FString& InteriorCanvasId, const TValueOrError<FString, FString>& Result)
		{
			const FString Text = ReadReplyText(Result, Spec);
			if (Text.IsEmpty())
			{
				return;
			}

			FString CaptureRef;
			const TSharedPtr<FJsonObject> Graph = ParseJsonObject(Text);
			const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
			if (Graph && Graph->TryGetArrayField(TEXT("nodes"), Nodes))
			{
				for (const TSharedPtr<FJsonValue>& Value : *Nodes)
				{
					const TSharedPtr<FJsonObject>* Node = nullptr;
					FString Kind;
					if (Value.IsValid() && Value->TryGetObject(Node) && (*Node)->TryGetStringField(TEXT("kind"), Kind) && Kind == TEXT("viewportCapture"))
					{
						(*Node)->TryGetStringField(TEXT("ref"), CaptureRef);
						break;
					}
				}
			}

			const TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = WeakToolset.Pin();
			if (CaptureRef.IsEmpty() || !Toolset)
			{
				UE_LOGF(LogUnrealCanvasCardShare, Warning, "Placed the %ls card but could not start its viewport capture: %ls", *Spec.ScriptName,
					CaptureRef.IsEmpty() ? TEXT("the card has no viewport capture") : TEXT("the Unreal Canvas tools are no longer registered"));

				Notify(FText::Format(LOCTEXT("PlacedCannotCapture", "Placed the {0} card on Unreal Canvas, but could not start its viewport capture."),
					FText::AsCultureInvariant(Spec.ScriptName)), /*bSuccess*/ false);
				return;
			}

			// Named on the card's interior, run_node runs only this node and what feeds it, and the card keeps the result.
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetStringField(TEXT("nodeId"), CaptureRef);
			Arguments->SetStringField(TEXT("canvasId"), InteriorCanvasId);
			CallCanvasTool(*Toolset, TEXT("run_node"), Arguments, [Spec](const TValueOrError<FString, FString>& RunResult)
				{
					HandleRunReply(Spec, RunResult);
				});
		}

		/** Reports the reply of place_script for Spec, and runs the part of the placed card that Spec asks for. */
		void HandlePlaceReply(const FCardSpec& Spec, const TWeakPtr<UE::ToolsetRegistry::FToolset>& WeakToolset, const TValueOrError<FString, FString>& Result)
		{
			const FString Text = ReadReplyText(Result, Spec);
			if (Text.IsEmpty())
			{
				return;
			}

			const TSharedPtr<FJsonObject> Reply = ParseJsonObject(Text);
			if (!Reply)
			{
				return;
			}

			bool bPlaced = false;
			if (!Reply->TryGetBoolField(TEXT("success"), bPlaced) || !bPlaced)
			{
				FString Message;
				Reply->TryGetStringField(TEXT("message"), Message);
				UE_LOGF(LogUnrealCanvasCardShare, Warning, "Unreal Canvas did not place the %ls card: %ls", *Spec.ScriptName, *Text);
				Notify(FText::Format(LOCTEXT("NotPlaced", "Could not create the {0} card: {1}"), FText::AsCultureInvariant(Spec.ScriptName), FText::FromString(Message)), /*bSuccess*/ false);
				return;
			}

			FString NodeId;
			FString CanvasId;
			FString InteriorCanvasId;
			Reply->TryGetStringField(TEXT("nodeId"), NodeId);
			Reply->TryGetStringField(TEXT("canvasId"), CanvasId);
			Reply->TryGetStringField(TEXT("childCanvasId"), InteriorCanvasId);

			if (Spec.RunAfterPlace == ERunAfterPlace::Nothing)
			{
				Notify(FText::Format(LOCTEXT("Placed", "Placed the {0} card on Unreal Canvas."), FText::AsCultureInvariant(Spec.ScriptName)), /*bSuccess*/ true);
				return;
			}

			// A whole-card run names the card. A capture-only run first reads the card's interior to find the capture.
			const bool bWholeCard = Spec.RunAfterPlace == ERunAfterPlace::WholeCard;
			const FString& RunTarget = bWholeCard ? NodeId : InteriorCanvasId;
			const TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = WeakToolset.Pin();
			if (RunTarget.IsEmpty() || !Toolset)
			{
				UE_LOGF(LogUnrealCanvasCardShare, Warning, "Placed the %ls card but could not start it: %ls", *Spec.ScriptName,
					RunTarget.IsEmpty() ? TEXT("the reply names no card or card interior") : TEXT("the Unreal Canvas tools are no longer registered"));

				Notify(FText::Format(LOCTEXT("PlacedCannotRun", "Placed the {0} card on Unreal Canvas, but could not start it. Run it there."),
					FText::AsCultureInvariant(Spec.ScriptName)), /*bSuccess*/ false);
				return;
			}

			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			if (bWholeCard)
			{
				Arguments->SetStringField(TEXT("nodeId"), NodeId);
				if (!CanvasId.IsEmpty())
				{
					Arguments->SetStringField(TEXT("canvasId"), CanvasId);
				}
				CallCanvasTool(*Toolset, TEXT("run_node"), Arguments, [Spec](const TValueOrError<FString, FString>& RunResult)
					{
						HandleRunReply(Spec, RunResult);
					});
				return;
			}

			Arguments->SetStringField(TEXT("canvasId"), InteriorCanvasId);
			Arguments->SetStringField(TEXT("detail"), TEXT("topology"));
			CallCanvasTool(*Toolset, TEXT("read_graph"), Arguments, [Spec, WeakToolset, InteriorCanvasId](const TValueOrError<FString, FString>& GraphResult)
				{
					HandleInteriorReply(Spec, WeakToolset, InteriorCanvasId, GraphResult);
				});
		}

		/** Share target that places a card from an Unreal Canvas library script on the open canvas. */
		class FCanvasCardShareTarget : public UE::Doodle::IShareTarget
		{
		public:
			explicit FCanvasCardShareTarget(FCardSpec InSpec)
				: Spec(MoveTemp(InSpec))
			{
			}

			virtual UE::Doodle::FShareTargetMetadata GetMetadata() const override
			{
				UE::Doodle::FShareTargetMetadata Metadata;
				Metadata.Name = Spec.Name;
				Metadata.DisplayName = Spec.DisplayName;
				Metadata.ToolTip = Spec.ToolTip;
				Metadata.Icon = FSlateIcon("UnrealCanvasBridgeStyle", "UnrealCanvasBridge.TabIcon");
				Metadata.Category = UE::Doodle::EShareTargetCategory::Apps;
				return Metadata;
			}

			virtual bool IsCompatible(const UE::Doodle::FShareRequest& InRequest) const override
			{
				return InRequest.CastActiveMode<FUnrealCanvasSpatialAnnotationMode>().IsValid() && FindCanvasToolset().IsValid();
			}

			virtual bool Share(const UE::Doodle::FShareRequest& InRequest) override
			{
				const TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = FindCanvasToolset();
				if (!Toolset)
				{
					return false;
				}
				const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
				Arguments->SetStringField(TEXT("script"), Spec.ScriptName);
				CallCanvasTool(*Toolset, TEXT("place_script"), Arguments,
					[Spec = Spec, WeakToolset = TWeakPtr<UE::ToolsetRegistry::FToolset>(Toolset)](const TValueOrError<FString, FString>& Result)
					{
						HandlePlaceReply(Spec, WeakToolset, Result);
					});
				return true;
			}

		private:
			FCardSpec Spec;
		};
	}

	void RegisterDoodleShareTargets()
	{
		UE::Doodle::FShareTargetRegistry& Registry = UE::Doodle::FShareTargetRegistry::Get();

		FCardSpec Snapshot;
		Snapshot.Name = FName("UnrealCanvasViewportSnapshotCard");
		Snapshot.DisplayName = LOCTEXT("SnapshotCardName", "Create Viewport Snapshot Card");
		Snapshot.ToolTip = LOCTEXT("SnapshotCardToolTip", "Places a Viewport Snapshot card on the canvas open in Unreal Canvas, and runs it to capture the viewport now.");
		Snapshot.ScriptName = TEXT("Viewport Snapshot");
		Snapshot.RunAfterPlace = ERunAfterPlace::WholeCard;
		GShareTargetHandles.Add(Registry.RegisterShareTarget<FCanvasCardShareTarget>(MoveTemp(Snapshot)));
	}

	void UnregisterDoodleShareTargets()
	{
		// Doodle removes its registry when the editor starts to exit, which can be before this module shuts down.
		if (UE::Doodle::FShareTargetRegistry* Registry = UE::Doodle::FShareTargetRegistry::TryGet())
		{
			for (const UE::Doodle::FShareTargetHandle& Handle : GShareTargetHandles)
			{
				Registry->UnregisterShareTarget(Handle);
			}
		}
		GShareTargetHandles.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
