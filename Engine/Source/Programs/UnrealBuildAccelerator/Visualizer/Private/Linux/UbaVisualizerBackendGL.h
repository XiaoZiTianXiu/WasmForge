// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UbaVisualizerBackend.h"
#include <memory>

namespace uba
{
	// Linux only. No renderer selection or extra indirection is added to Windows.
	// The host owns the EGL context and keeps it current until this object dies.
	class VisualizerBackendGL final : public VisualizerBackend
	{
	public:
		VisualizerBackendGL();
		~VisualizerBackendGL();
		bool Initialize(const char* fontFile, float scale);
		void SetScale(float scale);
		void SetCursor(POINT point);
		void SetTopInset(int inset);
		void Flush();
		const char* GetError() const;
		bool RunRegressionTests();

		const tchar* GetName() override { return TC("OpenGL"); }
		void Init(void*) override {}
		void Reset() override;
		void Resize(int width, int height) override;
		void Paint(const Function<void(PaintContext&, RECT)>& paint) override;
		PaintContext* CreateContext(int width, int height) override;
		void DeleteContext(PaintContext* context) override;
		BrushHandle CreateSolidBrush(COLORREF color) override;
		PenHandle CreatePen(COLORREF color) override;
		FontHandle CreateFont(const tchar* name, int height, bool underline) override;
		void DeleteFont(FontHandle font) override;
		int GetFontTextWidth(const Font& font, StringView text) override;
		int GetFontInkHeight(const Font& font, StringView text) override;

	private:
		struct Impl;
		struct Context;
		std::unique_ptr<Impl> m_impl;
	};
}
