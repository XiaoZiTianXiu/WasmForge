// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/NotCVRefTo.h"
#include "GenericPlatform/ICursor.h"
#include "Misc/Optional.h"
#include "Templates/Decay.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "Tools/DoodleSlateToolContext.h"
#include <concepts>
#include <type_traits>

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

/** The requirements a type must meet to be used as a slate tool */
template<typename T>
concept CSlateTool = std::is_move_constructible_v<T> && requires(T& InTool, const T& InConstTool, const FSlateToolContext& InContext, const FSlateToolPaintArgs& InPaintArgs)
{
	InTool.OnStart(InContext);
	InTool.OnUpdate(InContext);
	InTool.OnCommit(InContext);
	InTool.OnEnd(InContext);
};

/** Opt-in for a tool that paints over the canvas, such as a marquee or a brush cursor. */
template<typename T>
concept CSlateToolPaint = requires(const T& InConstTool, const FSlateToolPaintArgs& InPaintArgs)
{
	{ InConstTool.OnPaint(InPaintArgs) } -> std::same_as<int32>;
};

/** Opt-in for a tool that asks for a cursor of its own. Tools not meeting it leave the canvas to pick one. */
template<typename T>
concept CSlateToolCursorQuery = requires(const T& InConstTool)
{
	{ InConstTool.OnCursorQuery() } -> std::same_as<EMouseCursor::Type>;
};

struct FSlateDefaultTool
{
	void OnStart(const FSlateToolContext& InContext) {}
	void OnUpdate(const FSlateToolContext& InContext) {}
	void OnCommit(const FSlateToolContext& InContext) {}
	void OnEnd(const FSlateToolContext& InContext) {}
};

/** Wrapper that holds any CSlateTool. */
struct FSlateTool
{
	~FSlateTool() = default;

	template<UE::CNotCVRefTo<FSlateTool> InToolType> requires CSlateTool<typename TDecay<InToolType>::Type>
	FSlateTool(InToolType&& InTool)
		: Impl(MakeUnique<TSlateToolImpl<typename TDecay<InToolType>::Type>>(Forward<InToolType>(InTool)))
	{
	}

	FSlateTool(const FSlateTool& InOther) = delete;

	/** Moves clear the source's active flag so that bActive never outlives its implementation */
	FSlateTool(FSlateTool&& InOther)
		: Impl(MoveTemp(InOther.Impl))
		, bActive(InOther.bActive)
	{
		InOther.Impl = MakeUnique<TSlateToolImpl<FSlateDefaultTool>>(FSlateDefaultTool());
		InOther.bActive = false;
	}

	FSlateTool& operator=(FSlateTool&& InOther)
	{
		if (this != &InOther)
		{
			Impl = MoveTemp(InOther.Impl);
			bActive = InOther.bActive;

			InOther.Impl = MakeUnique<TSlateToolImpl<FSlateDefaultTool>>(FSlateDefaultTool());
			InOther.bActive = false;
		}
		return *this;
	}

	/** Determines whether the tool is currently active */
	UE_API bool IsActive() const;

	/**
	 * Called to start the tool. Sets the tool to 'active'. Does nothing if no tool is held or it is already active.
	 * @param InContext context for what the tool is being used for (e.g. which scene to mutate)
	 */
	UE_API void Start(const FSlateToolContext& InContext);

	/** Called to update the tool with the latest context information. Does nothing if the tool is not active. */
	UE_API void Update(const FSlateToolContext& InContext);

	/** Called as the final change for the tool before calling end. Does nothing if the tool is not active. */
	UE_API void Commit(const FSlateToolContext& InContext);

	/** Called to deactivate the tool. Does nothing if the tool is not active. */
	UE_API void End(const FSlateToolContext& InContext);

	/** Called to paint indicators (e.g. cursors or marquees) that the tool needs */
	UE_API int32 Paint(const FSlateToolPaintArgs& InArgs) const;

	/** Cursor the tool asks for while the canvas is hovered. */
	UE_API EMouseCursor::Type CursorQuery() const;

private:
	struct ISlateToolImpl
	{
		virtual ~ISlateToolImpl() = default;
		virtual void Start(const FSlateToolContext& InContext) = 0;
		virtual void Update(const FSlateToolContext& InContext) = 0;
		virtual void Commit(const FSlateToolContext& InContext) = 0;
		virtual void End(const FSlateToolContext& InContext) = 0;
		virtual TOptional<int32> Paint(const FSlateToolPaintArgs& InArgs) const = 0;
		virtual TOptional<EMouseCursor::Type> CursorQuery() const = 0;
	};

	template<CSlateTool T>
	struct TSlateToolImpl final : public ISlateToolImpl
	{
		explicit TSlateToolImpl(T InTool)
			: Tool(MoveTemp(InTool))
		{
		}
		//~ Begin ISlateToolImpl
		virtual void Start(const FSlateToolContext& InContext) override
		{
			Tool.OnStart(InContext);
		}
		virtual void Update(const FSlateToolContext& InContext) override
		{
			Tool.OnUpdate(InContext);
		}
		virtual void Commit(const FSlateToolContext& InContext) override
		{
			Tool.OnCommit(InContext);
		}
		virtual void End(const FSlateToolContext& InContext) override
		{
			Tool.OnEnd(InContext);
		}
		virtual TOptional<int32> Paint(const FSlateToolPaintArgs& InArgs) const override
		{
			if constexpr (CSlateToolPaint<T>)
			{
				return Tool.OnPaint(InArgs);
			}
			else
			{
				return {};
			}
		}
		virtual TOptional<EMouseCursor::Type> CursorQuery() const override
		{
			if constexpr (CSlateToolCursorQuery<T>)
			{
				return Tool.OnCursorQuery();
			}
			else
			{
				return {};
			}
		}
		//~ End ISlateToolImpl
		T Tool;
	};

	TUniquePtr<ISlateToolImpl> Impl;
	bool bActive = false;
};

} // UE::Doodle

#undef UE_API
