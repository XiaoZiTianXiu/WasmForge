// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPreviewWidgetRegistry.h"

#include "Dom/JsonObject.h"
#include "Features/IModularFeatures.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasViewersModule.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FString FUnrealCanvasNavigationState::ToDescriptor() const
{
	if (!IsValid())
	{
		return FString();
	}

	FString Payload;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Payload);
	FJsonSerializer::Serialize(Data.ToSharedRef(), Writer);

	// Schema included: two viewers with identical payloads under different schemas are not the same view.
	return Schema.ToString() + TEXT("|") + Payload;
}

namespace UnrealCanvasViewSync
{
	TOptional<FUnrealCanvasNavigationState> ConsumeChangedView(
		const TSharedPtr<IUnrealCanvasNavigablePreview>& Leader, FString& InOutLastPushed)
	{
		if (!Leader.IsValid())
		{
			return {};
		}

		const FUnrealCanvasNavigationState State = Leader->SaveNavigation();
		const FString Serialized = State.ToDescriptor();
		if (Serialized == InOutLastPushed)
		{
			return {};
		}

		InOutLastPushed = Serialized;
		return State;
	}

	void ApplyView(IUnrealCanvasNavigablePreview& Follower, const FUnrealCanvasNavigationState& State)
	{
		if (State.IsValid())
		{
			Follower.RestoreNavigation(State);
		}
		else
		{
			Follower.ResetNavigation();
		}
	}
}

FUnrealCanvasPreviewContext FUnrealCanvasPreviewContext::FromNodeResult(
	const FUnrealCanvasNodeResult& Result,
	const FString& CanvasId,
	const FString& NodeId)
{
	FUnrealCanvasPreviewContext Context;
	Context.CanvasId = CanvasId;
	Context.NodeId = NodeId;
	Context.VersionId = Result.VersionId;
	Context.AbsoluteFilePath = Result.PrimaryFile;
	Context.FileExtension = UnrealCanvasFileTypes::GetExtension(Result.PrimaryFile);
	Context.ContentHash = Result.ContentHash;
	Context.Text = Result.Text;

	// The kind the file actually is, not a type string copied out of the document: they agree for
	// every result this editor has seen, and where they would not, what is on disk wins.
	Context.OutputType = UnrealCanvasFileTypes::ToString(Result.Kind);

	return Context;
}

FName FUnrealCanvasPreviewWidgetRegistry::GetModularFeatureName()
{
	static const FName FeatureName(TEXT("UnrealCanvasPreviewWidgetProvider"));
	return FeatureName;
}

FUnrealCanvasPreviewWidgetRegistry& FUnrealCanvasPreviewWidgetRegistry::Get()
{
	static FUnrealCanvasPreviewWidgetRegistry Instance;
	static bool bRegistered = false;

	if (!bRegistered)
	{
		bRegistered = true;
		IModularFeatures::Get().RegisterModularFeature(GetModularFeatureName(), &Instance);
	}

	return Instance;
}

void FUnrealCanvasPreviewWidgetRegistry::RegisterFactory(TSharedRef<IUnrealCanvasPreviewWidgetFactory> Factory)
{
	const FName Name = Factory->GetFactoryName();

	const bool bAlreadyRegistered = Factories.ContainsByPredicate(
		[Name](const TSharedRef<IUnrealCanvasPreviewWidgetFactory>& Existing) { return Existing->GetFactoryName() == Name; });

	if (bAlreadyRegistered)
	{
		UE_LOGF(LogUnrealCanvasViewers, Warning, "[UnrealCanvasViewers] Preview factory '%ls' is already registered; ignoring the duplicate.", *Name.ToString());
		return;
	}

	Factories.Add(MoveTemp(Factory));

	// Highest priority first, so FindFactory can take the first acceptor.
	Factories.StableSort(
		[](const TSharedRef<IUnrealCanvasPreviewWidgetFactory>& A, const TSharedRef<IUnrealCanvasPreviewWidgetFactory>& B)
		{
			return A->GetPriority() > B->GetPriority();
		});
}

void FUnrealCanvasPreviewWidgetRegistry::UnregisterFactory(FName FactoryName)
{
	Factories.RemoveAll(
		[FactoryName](const TSharedRef<IUnrealCanvasPreviewWidgetFactory>& Existing) { return Existing->GetFactoryName() == FactoryName; });
}

TSharedPtr<IUnrealCanvasPreviewWidgetFactory> FUnrealCanvasPreviewWidgetRegistry::FindFactory(const FUnrealCanvasPreviewContext& Context) const
{
	for (const TSharedRef<IUnrealCanvasPreviewWidgetFactory>& Factory : Factories)
	{
		if (Factory->CanPreview(Context))
		{
			return Factory;
		}
	}

	return nullptr;
}

TSharedPtr<SWidget> FUnrealCanvasPreviewWidgetRegistry::MakePreview(const FUnrealCanvasPreviewContext& Context) const
{
	if (const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory = FindFactory(Context))
	{
		return Factory->MakePreview(Context);
	}

	return nullptr;
}

FUnrealCanvasBuiltPreview FUnrealCanvasPreviewWidgetRegistry::Build(const FUnrealCanvasPreviewContext& Context) const
{
	FUnrealCanvasBuiltPreview Built;

	const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory = FindFactory(Context);
	if (!Factory.IsValid())
	{
		return Built;
	}

	// The factory is held across all four calls on purpose: `GetNavigation` and friends are only sound
	// when asked of the factory that made the widget, so building through the registry's one-shot
	// convenience and then hunting for a factory afterwards would be asking a *different* one -- which,
	// with priorities in play, is a real possibility rather than a pedantic one.
	const TSharedRef<SWidget> Widget = Factory->MakePreview(Context);

	Built.Widget = Widget;
	Built.Navigation = Factory->GetNavigation(Widget);
	Built.Playback = Factory->GetPlayback(Widget);
	Built.Controls = Factory->GetControls(Widget);
	Built.FactoryName = Factory->GetFactoryName();

	return Built;
}

TArray<FName> FUnrealCanvasPreviewWidgetRegistry::GetRegisteredFactoryNames() const
{
	TArray<FName> Names;
	Names.Reserve(Factories.Num());

	for (const TSharedRef<IUnrealCanvasPreviewWidgetFactory>& Factory : Factories)
	{
		Names.Add(Factory->GetFactoryName());
	}

	return Names;
}
