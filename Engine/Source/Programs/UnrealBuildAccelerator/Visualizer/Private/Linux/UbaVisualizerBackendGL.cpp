// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizerBackendGL.h"
#include "UbaVisualizerLinuxApi.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace uba
{
	namespace
	{
		// Decode bounded UTF-8, replacing malformed sequences without reading past
		// StringView. Trace files can contain arbitrary tool output.
		u32 NextCodepoint(StringView text, u32& offset)
		{
			u32 c = u8(text.data[offset++]);
			if (c < 0x80) return c;
			u32 count = c >= 0xf0 && c <= 0xf4 ? 3 : c >= 0xe0 && c <= 0xef ? 2 : c >= 0xc2 && c <= 0xdf ? 1 : 0;
			if (!count || offset + count > text.count) return 0xfffd;
			u32 result = c & ((1u << (6 - count)) - 1);
			for (u32 i = 0; i < count; ++i)
			{
				u32 next = u8(text.data[offset + i]);
				if ((next & 0xc0) != 0x80) return 0xfffd;
				result = (result << 6) | (next & 0x3f);
			}
			offset += count;
			if (result > 0x10ffff || (result >= 0xd800 && result <= 0xdfff) ||
				(count == 1 && result < 0x80) || (count == 2 && result < 0x800) || (count == 3 && result < 0x10000))
				return 0xfffd;
			return result;
		}
		COLORREF HandleColor(void* handle) { return COLORREF(uintptr_t(handle) - 1); }
	}

	struct VisualizerBackendGL::Impl
	{
		struct Vertex { float x, y, u, v, r, g, b, a; };
		struct Glyph { GLuint texture = 0; float u = 0, v = 0, width = 0, height = 0, left = 0, top = 0, advance = 0; };
		struct FontData
		{
			FT_Face face = nullptr;
			int height = 0;
			bool underline = false;
			std::unordered_map<u32, Glyph> glyphs;
			~FontData() { if (face) FT_Done_Face(face); }
		};
		struct Atlas { GLuint texture; int x = 1, y = 1, rowHeight = 0; };
		static constexpr int AtlasSize = 1024;
		static constexpr size_t MaxAtlasPages = 16; // 16 MiB of single-channel glyphs.
		FT_Library freeType = nullptr;
		std::vector<std::unique_ptr<FontData>> fonts;
		std::vector<Atlas> atlases;
		std::vector<Vertex> vertices;
		std::string fontFile, error;
		GLuint program = 0, vbo = 0, vao = 0, white = 0, texture = 0;
		GLint viewportUniform = -1;
		int width = 1, height = 1;
		int inset = 0;
		float scale = 1;
		POINT cursor = {};
		bool painting = false;

		~Impl()
		{
			vertices.clear();
			ClearAtlas();
			fonts.clear();
			if (freeType) FT_Done_FreeType(freeType);
			if (white) glDeleteTextures(1, &white);
			if (vbo) glDeleteBuffers(1, &vbo);
			if (vao) glDeleteVertexArrays(1, &vao);
			if (program) glDeleteProgram(program);
		}

		void Flush()
		{
			if (vertices.empty()) return;
			glUseProgram(program);
			glUniform2f(viewportUniform, float(width), float(height));
			glBindVertexArray(vao);
			glBindBuffer(GL_ARRAY_BUFFER, vbo);
			glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STREAM_DRAW);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, texture);
			glDrawArrays(GL_TRIANGLES, 0, GLsizei(vertices.size()));
			vertices.clear();
		}
		void ClearAtlas()
		{
			Flush();
			for (auto& atlas : atlases) glDeleteTextures(1, &atlas.texture);
			atlases.clear();
			for (auto& font : fonts) font->glyphs.clear();
			texture = 0;
		}
		GLuint NewTexture(int w, int h, const void* pixels)
		{
			GLuint result;
			glGenTextures(1, &result);
			glBindTexture(GL_TEXTURE_2D, result);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
			return result;
		}
		Glyph GetGlyph(FontData& font, u32 codepoint)
		{
			auto it = font.glyphs.find(codepoint);
			if (it != font.glyphs.end()) return it->second;
			Glyph glyph;
			if (FT_Load_Char(font.face, codepoint, FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL))
				return glyph;
			auto& slot = *font.face->glyph;
			glyph.advance = float(slot.advance.x) / (64 * scale);
			glyph.left = float(slot.bitmap_left) / scale;
			glyph.top = float(slot.bitmap_top) / scale;
			int w = int(slot.bitmap.width), h = int(slot.bitmap.rows);
			glyph.width = float(w) / scale;
			glyph.height = float(h) / scale;
			if (w && h && w + 2 < AtlasSize && h + 2 < AtlasSize)
			{
				if (!atlases.empty() && atlases.back().x + w + 1 > AtlasSize)
				{
					auto& a = atlases.back();
					a.x = 1; a.y += a.rowHeight + 1; a.rowHeight = 0;
				}
				if (atlases.empty() || atlases.back().y + h + 1 > AtlasSize)
				{
					if (atlases.size() == MaxAtlasPages) ClearAtlas();
					std::vector<u8> empty(AtlasSize * AtlasSize, 0);
					atlases.push_back({NewTexture(AtlasSize, AtlasSize, empty.data())});
				}
				auto& a = atlases.back();
				std::vector<u8> pixels(size_t(w) * h);
				for (int row = 0; row < h; ++row)
				{
					const u8* src = slot.bitmap.buffer + (slot.bitmap.pitch >= 0 ? row : h - 1 - row) * std::abs(slot.bitmap.pitch);
					if (slot.bitmap.pixel_mode == FT_PIXEL_MODE_GRAY)
						std::memcpy(pixels.data() + size_t(row) * w, src, size_t(w));
					else if (slot.bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
						for (int x = 0; x < w; ++x) pixels[size_t(row) * w + x] = (src[x / 8] & (0x80 >> (x % 8))) ? 255 : 0;
				}
				glBindTexture(GL_TEXTURE_2D, a.texture);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				glTexSubImage2D(GL_TEXTURE_2D, 0, a.x, a.y, w, h, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
				glyph.texture = a.texture;
				glyph.u = float(a.x) / AtlasSize; glyph.v = float(a.y) / AtlasSize;
				a.x += w + 1; a.rowHeight = std::max(a.rowHeight, h);
			}
			font.glyphs.emplace(codepoint, glyph);
			return glyph;
		}
		void Quad(float l, float t, float r, float b, COLORREF color, float alpha, GLuint image,
			float u0, float v0, float u1, float v1, RECT clip)
		{
			if (!painting || r <= l || b <= t || alpha <= 0) return;
			float cl = std::max(l, float(clip.left)), ct = std::max(t, float(clip.top));
			float cr = std::min(r, float(clip.right)), cb = std::min(b, float(clip.bottom));
			if (cr <= cl || cb <= ct) return;
			float ul = u0 + (u1 - u0) * (cl - l) / (r - l), ur = u0 + (u1 - u0) * (cr - l) / (r - l);
			float vt = v0 + (v1 - v0) * (ct - t) / (b - t), vb = v0 + (v1 - v0) * (cb - t) / (b - t);
			if (texture != image || vertices.size() >= 65532) { Flush(); texture = image; }
			float red = GET_RED(color) / 255.f, green = GET_GREEN(color) / 255.f, blue = GET_BLUE(color) / 255.f;
			Vertex a{cl, ct, ul, vt, red, green, blue, alpha}, c{cr, cb, ur, vb, red, green, blue, alpha};
			Vertex topRight{cr, ct, ur, vt, red, green, blue, alpha}, bottomLeft{cl, cb, ul, vb, red, green, blue, alpha};
			vertices.insert(vertices.end(), {a, topRight, c, a, c, bottomLeft});
		}
		void Segment(float x0, float y0, float x1, float y1, COLORREF color, RECT clip)
		{
			if (!painting || clip.right <= clip.left || clip.bottom <= clip.top) return;
			float dx = x1-x0, dy = y1-y0, length = std::hypot(dx,dy);
			if (length < .001f) return;
			float nx = -dy/length*.5f, ny = dx/length*.5f;
			struct Point { float x,y; };
			Point polygon[12] = {{x0+nx,y0+ny},{x1+nx,y1+ny},{x1-nx,y1-ny},{x0-nx,y0-ny}};
			int count = 4;
			// Clip on the CPU so adjacent graph segments remain one GPU batch,
			// rather than flushing and changing scissor for every line.
			for (int edge = 0; edge < 4 && count; ++edge)
			{
				Point output[12]; int used = 0;
				auto distance = [&](Point p) {
					return edge==0 ? p.x-float(clip.left) : edge==1 ? float(clip.right)-p.x : edge==2 ? p.y-float(clip.top) : float(clip.bottom)-p.y;
				};
				Point previous=polygon[count-1]; float pd=distance(previous);
				for (int i=0;i<count;++i)
				{
					Point current=polygon[i]; float cd=distance(current);
					if ((pd>=0)!=(cd>=0))
					{
						float t=pd/(pd-cd);
						output[used++]={previous.x+(current.x-previous.x)*t,previous.y+(current.y-previous.y)*t};
					}
					if(cd>=0) output[used++]=current;
					previous=current; pd=cd;
				}
				count=used; std::copy(output,output+used,polygon);
			}
			if(count<3)return;
			if(texture!=white || vertices.size()>=65500){Flush();texture=white;}
			auto vertex=[&](Point p){return Vertex{p.x,p.y,0,0,GET_RED(color)/255.f,GET_GREEN(color)/255.f,GET_BLUE(color)/255.f,1};};
			for(int i=1;i+1<count;++i) vertices.insert(vertices.end(),{vertex(polygon[0]),vertex(polygon[i]),vertex(polygon[i+1])});
		}
		int Measure(FontData* font, StringView text)
		{
			if (!font) return 0;
			float x = 0;
			for (u32 i = 0; i < text.count;)
			{
				u32 codepoint=NextCodepoint(text,i);
				if(codepoint=='\t')
				{
					float stop=std::max(1.f,GetGlyph(*font,' ').advance*4);
					x=(std::floor(x/stop)+1)*stop;
				}
				else if(codepoint>=32)x+=GetGlyph(*font,codepoint).advance;
			}
			return int(std::ceil(x));
		}
	};

	struct VisualizerBackendGL::Context final : PaintContext
	{
		Impl& owner;
		SIZE size;
		Font font{};
		void* activeFont = nullptr;
		COLORREF textColor = RGB(255,255,255);
		PenHandle pen = nullptr;
		BrushHandle brush = nullptr;
		float textOpacity = 1, offsetX = 0, offsetY = 0;
		std::vector<RECT> clips;
		Context(Impl& o, int w, int h) : owner(o), size{w,h}, clips{{0,0,w,h}} {}
		RECT Translate(RECT r) const
		{
			return {int(std::floor(r.left + offsetX)), int(std::floor(r.top + offsetY)),
				int(std::ceil(r.right + offsetX)), int(std::ceil(r.bottom + offsetY))};
		}
		SIZE GetClientSize() override { return size; }
		void SetPen(PenHandle p) override { pen = p; }
		void SetBrush(BrushHandle b) override { brush = b; }
		void SetFont(const Font& f, bool underlined) override { font = f; activeFont = underlined && f.handleUnderlined ? f.handleUnderlined : f.handle; }
		Font& GetFont() override { return font; }
		void SetTextColor(COLORREF c) override { textColor = c; }
		COLORREF GetTextColor() override { return textColor; }
		void SetTextOpacity(float opacity) override { textOpacity = opacity; }
		POINT GetCursorClientPos() override { return owner.cursor; }
		void PushClip(const RECT& rect) override { clips.push_back(ClipBar(Translate(rect), &clips.back())); }
		void PopClip() override { if (clips.size() > 1) clips.pop_back(); }
		void FillRect(const RECT& rect, BrushHandle b) override { FillRectF(float(rect.left), float(rect.top), float(rect.right), float(rect.bottom), b, 1); }
		void FillRectF(float l, float t, float r, float b, BrushHandle handle, float opacity) override
		{
			if (handle) owner.Quad(l + offsetX, t + offsetY, r + offsetX, b + offsetY, HandleColor(handle), opacity, owner.white, 0,0,1,1, clips.back());
		}
		void Text(int x, int y, StringView str, const RECT* clip) override { TextF(float(x), float(y), str, clip); }
		void TextF(float x, float y, StringView str, const RECT* clip) override
		{
			auto* f = static_cast<Impl::FontData*>(activeFont);
			if (!f) return;
			if (clip) PushClip(*clip);
			float start = x;
			float baseline = y + float(f->face->size->metrics.ascender) / (64 * owner.scale);
			for (u32 i = 0; i < str.count;)
			{
				u32 codepoint=NextCodepoint(str,i);
				if(codepoint=='\t')
				{
					float stop=std::max(1.f,owner.GetGlyph(*f,' ').advance*4);
					x=start+(std::floor((x-start)/stop)+1)*stop;
					continue;
				}
				if(codepoint<32)continue;
				auto g = owner.GetGlyph(*f, codepoint);
				if (g.texture)
					owner.Quad(x + g.left + offsetX, baseline - g.top + offsetY, x + g.left + g.width + offsetX, baseline - g.top + g.height + offsetY,
						textColor, textOpacity, g.texture, g.u, g.v, g.u + g.width * owner.scale / Impl::AtlasSize, g.v + g.height * owner.scale / Impl::AtlasSize, clips.back());
				x += g.advance;
				if (x + offsetX > float(clips.back().right)) break;
			}
			if (f->underline)
				owner.Quad(start + offsetX, baseline + 1 + offsetY, x + offsetX, baseline + 2 + offsetY, textColor, textOpacity, owner.white, 0,0,1,1, clips.back());
			if (clip) PopClip();
		}
		void TextInBar(int x, const RECT& bar, StringView str, const RECT* clip) override
		{
			auto* f = static_cast<Impl::FontData*>(activeFont);
			if (!f) return;
			float asc = float(f->face->size->metrics.ascender) / (64 * owner.scale);
			float top = asc, bottom = asc;
			for (u32 i = 0; i < str.count;)
			{
				u32 codepoint=NextCodepoint(str,i);
				if(codepoint<32)continue;
				auto g = owner.GetGlyph(*f, codepoint);
				if (g.height > 0) { top = std::min(top, asc - g.top); bottom = std::max(bottom, asc - g.top + g.height); }
			}
			RECT visible = ClipBar(bar, clip);
			TextF(float(x), float(bar.top) + (float(bar.bottom - bar.top) - (bottom - top)) * .5f - top, str, &visible);
		}
		SIZE GetTextSize(StringView text) override { return {owner.Measure(static_cast<Impl::FontData*>(activeFont), text), font.height}; }
		void Rectangle(int l, int t, int r, int b) override
		{
			FillRect({l,t,r,b}, brush);
			Line(l,t,r,t); Line(r,t,r,b); Line(r,b,l,b); Line(l,b,l,t);
		}
		void Line(int x0, int y0, int x1, int y1) override { LineF(float(x0),float(y0),float(x1),float(y1)); }
		void LineF(float x0, float y0, float x1, float y1) override
		{
			if (!pen || !owner.painting) return;
			if (x0 == x1 || y0 == y1)
			{
				FillRectF(std::min(x0,x1),std::min(y0,y1),std::max(x0,x1)+1,std::max(y0,y1)+1,pen,1);
				return;
			}
			owner.Segment(x0+offsetX+.5f,y0+offsetY+.5f,x1+offsetX+.5f,y1+offsetY+.5f,HandleColor(pen),clips.back());
		}
		void Polyline(u32, const Vector<POINT>& points) override
		{
			for (size_t i = 1; i < points.size(); ++i) Line(points[i-1].x,points[i-1].y,points[i].x,points[i].y);
		}
		void PolyPolyline(const POINT* points, const u32* lines, u32 count) override
		{
			for (u32 line = 0; line < count; ++line) { for (u32 i = 1; i < lines[line]; ++i) Line(points[i-1].x,points[i-1].y,points[i].x,points[i].y); points += lines[line]; }
		}
		void DrawCached(TraceView::BitmapCache& cache, RECT rect, Font& f, RECT clip, const Function<void(PaintContext&)>& paint) override
		{
			// Reuse the bounded GPU glyph atlas instead of per-process bitmaps.
			// The callback's coordinates follow the existing 256px label contract.
			Context label(owner, size.cx, size.cy);
			label.clips = clips;
			label.offsetX = offsetX;
			label.offsetY = offsetY;
			label.PushClip(ClipBar(rect, &clip));
			cache.bitmapOffset = 0;
			label.offsetX = offsetX + float(rect.left);
			label.offsetY = offsetY + float(rect.top);
			label.SetFont(f, false);
			paint(label);
		}
	};

	VisualizerBackendGL::VisualizerBackendGL() : m_impl(new Impl) {}
	VisualizerBackendGL::~VisualizerBackendGL() = default;
	const char* VisualizerBackendGL::GetError() const { return m_impl->error.c_str(); }
	bool VisualizerBackendGL::Initialize(const char* fontFile, float scale)
	{
		auto& o = *m_impl;
		o.scale = scale;
		if (FT_Init_FreeType(&o.freeType)) { o.error = "FreeType initialization failed"; return false; }
		const char* paths[] = {fontFile, "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
			"/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf"};
		for (const char* path : paths)
		{
			if (!path || !*path) continue;
			FT_Face test = nullptr;
			if (!FT_New_Face(o.freeType,path,0,&test)) { o.fontFile = path; FT_Done_Face(test); break; }
			if (path == fontFile) { o.error = "Cannot open the requested -font file"; return false; }
		}
		if (o.fontFile.empty()) { o.error = "No usable system font. Install DejaVu Sans or pass -font=/absolute/path/font.ttf"; return false; }
		const char* vertex = "#version 330 core\nlayout(location=0) in vec2 pos; layout(location=1) in vec2 uv; layout(location=2) in vec4 color; uniform vec2 viewport; out vec2 tex; out vec4 tint; void main(){gl_Position=vec4(pos.x/viewport.x*2-1,1-pos.y/viewport.y*2,0,1);tex=uv;tint=color;}";
		const char* fragment = "#version 330 core\nin vec2 tex; in vec4 tint; uniform sampler2D atlas; out vec4 result; void main(){result=vec4(tint.rgb,tint.a*texture(atlas,tex).r);}";
		GLuint shaders[2] = {};
		for (int i = 0; i != 2; ++i)
		{
			shaders[i] = glCreateShader(i == 0 ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
			const char* source = i == 0 ? vertex : fragment;
			glShaderSource(shaders[i],1,&source,nullptr); glCompileShader(shaders[i]);
			GLint ok; glGetShaderiv(shaders[i],GL_COMPILE_STATUS,&ok);
			if (!ok)
			{
				char log[2048] = {}; glGetShaderInfoLog(shaders[i],sizeof(log),nullptr,log); o.error = log;
				for (GLuint shader : shaders) if (shader) glDeleteShader(shader);
				return false;
			}
		}
		o.program = glCreateProgram();
		for (GLuint shader : shaders) { glAttachShader(o.program,shader); glDeleteShader(shader); }
		glLinkProgram(o.program);
		GLint linked; glGetProgramiv(o.program,GL_LINK_STATUS,&linked);
		if (!linked) { char log[2048] = {}; glGetProgramInfoLog(o.program,sizeof(log),nullptr,log); o.error = log; return false; }
		o.viewportUniform = glGetUniformLocation(o.program,"viewport");
		glUseProgram(o.program); glUniform1i(glGetUniformLocation(o.program,"atlas"),0);
		glGenVertexArrays(1,&o.vao); glBindVertexArray(o.vao);
		glGenBuffers(1,&o.vbo); glBindBuffer(GL_ARRAY_BUFFER,o.vbo);
		for (GLuint i = 0; i < 3; ++i) glEnableVertexAttribArray(i);
		glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(Impl::Vertex),nullptr);
		glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(Impl::Vertex),reinterpret_cast<void*>(2*sizeof(float)));
		glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,sizeof(Impl::Vertex),reinterpret_cast<void*>(4*sizeof(float)));
		u8 white = 255; o.white = o.NewTexture(1,1,&white);
		o.vertices.reserve(65536);
		return true;
	}
	void VisualizerBackendGL::SetScale(float scale)
	{
		auto& o = *m_impl;
		if (o.scale == scale || scale <= 0) return;
		o.ClearAtlas(); o.scale = scale;
		for (auto& f : o.fonts) FT_Set_Pixel_Sizes(f->face,0,FT_UInt(std::max(1, int(std::round(float(f->height) * scale)))));
	}
	void VisualizerBackendGL::SetCursor(POINT point) { m_impl->cursor = point; }
	void VisualizerBackendGL::SetTopInset(int inset) { m_impl->inset = inset; }
	void VisualizerBackendGL::Flush() { m_impl->Flush(); }
	void VisualizerBackendGL::Reset() { m_impl->ClearAtlas(); }
	void VisualizerBackendGL::Resize(int width, int height) { m_impl->width = std::max(1,width); m_impl->height = std::max(1,height); }
	void VisualizerBackendGL::Paint(const Function<void(PaintContext&, RECT)>& paint)
	{
		auto& o = *m_impl;
		glViewport(0,0,int(std::round(float(o.width)*o.scale)),int(std::round(float(o.height)*o.scale)));
		glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
		glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
		glClearColor(0.11f,0.13f,0.16f,1); glClear(GL_COLOR_BUFFER_BIT);
		o.painting = true;
		Context context(o,o.width,o.height-o.inset);
		context.offsetY = float(o.inset);
		context.clips = {{0,o.inset,o.width,o.height}};
		paint(context,{0,0,o.width,o.height-o.inset});
		o.Flush(); o.painting = false;
	}
	VisualizerBackend::PaintContext* VisualizerBackendGL::CreateContext(int w, int h) { return new Context(*m_impl,w,h); }
	void VisualizerBackendGL::DeleteContext(PaintContext* context) { delete static_cast<Context*>(context); }
	BrushHandle VisualizerBackendGL::CreateSolidBrush(COLORREF color) { return reinterpret_cast<void*>(uintptr_t(color)+1); }
	PenHandle VisualizerBackendGL::CreatePen(COLORREF color) { return CreateSolidBrush(color); }
	FontHandle VisualizerBackendGL::CreateFont(const tchar*, int height, bool underline)
	{
		auto& o = *m_impl;
		auto f = std::make_unique<Impl::FontData>();
		if (FT_New_Face(o.freeType,o.fontFile.c_str(),0,&f->face)) return nullptr;
		f->height = std::max(1,std::abs(height)); f->underline = underline;
		if (FT_Set_Pixel_Sizes(f->face,0,FT_UInt(std::max(1,int(std::round(float(f->height)*o.scale)))))) return nullptr;
		auto* result = f.get(); o.fonts.push_back(std::move(f)); return result;
	}
	void VisualizerBackendGL::DeleteFont(FontHandle font)
	{
		auto& fonts = m_impl->fonts;
		fonts.erase(std::remove_if(fonts.begin(),fonts.end(),[&](const auto& f){return f.get()==font;}),fonts.end());
	}
	int VisualizerBackendGL::GetFontTextWidth(const Font& font, StringView text) { return m_impl->Measure(static_cast<Impl::FontData*>(font.handle),text); }
	int VisualizerBackendGL::GetFontInkHeight(const Font& font, StringView text)
	{
		auto* f = static_cast<Impl::FontData*>(font.handle);
		if (!f) return font.height;
		float top = 0, bottom = 0;
		for (u32 i=0;i<text.count;) { auto g=m_impl->GetGlyph(*f,NextCodepoint(text,i)); top=std::min(top,-g.top); bottom=std::max(bottom,g.height-g.top); }
		return int(std::ceil(bottom-top));
	}
	bool VisualizerBackendGL::RunRegressionTests()
	{
		auto& o=*m_impl;
		int inset=o.inset;
		o.inset=0;
		Font font{};
		font.handle=CreateFont(TC(""),16,false);font.height=16;
		if(!font.handle){o.error="Regression: font creation failed";o.inset=inset;return false;}
		// Test the renderer at an exact physical size, independently of when an
		// EGL window acquires its newly resized back buffer.
		GLint previousFramebuffer=0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING,&previousFramebuffer);
		GLuint framebuffer=0, image=0;
		glGenTextures(1,&image);glBindTexture(GL_TEXTURE_2D,image);
		glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,int(std::round(float(o.width)*o.scale)),int(std::round(float(o.height)*o.scale)),0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
		glGenFramebuffers(1,&framebuffer);glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
		glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,image,0);
		if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
		{
			glBindFramebuffer(GL_FRAMEBUFFER,GLuint(previousFramebuffer));glDeleteFramebuffers(1,&framebuffer);glDeleteTextures(1,&image);
			DeleteFont(font.handle);o.inset=inset;o.error="Regression: offscreen framebuffer creation failed";return false;
		}
		bool metrics=GetFontTextWidth(font,TCV("Compile main.cpp"))>0 &&
			GetFontTextWidth(font,TCV("\t"))==GetFontTextWidth(font,TCV("    "));
		Paint([&](PaintContext& c,RECT r)
		{
			c.FillRect(r,CreateSolidBrush(RGB(0,0,0)));
			c.PushClip({10,10,60,60});c.FillRect(r,CreateSolidBrush(RGB(255,255,255)));
			c.PushClip({20,20,40,40});c.FillRect(r,CreateSolidBrush(RGB(255,0,0)));
			c.PopClip();c.FillRect({45,20,55,30},CreateSolidBrush(RGB(0,255,0)));
			c.PopClip();c.FillRect({70,10,80,20},CreateSolidBrush(RGB(0,0,255)));
			TraceView::BitmapCache cache;
			c.DrawCached(cache,{100,100,180,116},font,{120,100,150,116},[&](PaintContext& label)
			{ label.FillRect({0,0,256,16},CreateSolidBrush(RGB(255,255,0))); });
			c.SetFont(font);c.SetTextColor(RGB(255,255,255));
			c.Text(10,150,TCV("Compile main.cpp"),nullptr);
			const char malformed[]={'A',char(0xf0),char(0x80),'B'};
			c.Text(10,180,StringView(malformed,4),nullptr);
			c.Text(10,210,TCV("\t"),nullptr);
		});
		auto pixel=[&](int x,int y,COLORREF expected)
		{
			u8 rgb[4]={};
			glPixelStorei(GL_PACK_ALIGNMENT,1);
			glReadPixels(int(float(x)*o.scale),int(std::round(float(o.height)*o.scale))-1-int(float(y)*o.scale),1,1,GL_RGB,GL_UNSIGNED_BYTE,rgb);
			bool matches=std::abs(int(rgb[0])-GET_RED(expected))<=1 && std::abs(int(rgb[1])-GET_GREEN(expected))<=1 && std::abs(int(rgb[2])-GET_BLUE(expected))<=1;
			if(!matches)std::fprintf(stderr,"Pixel regression (%d,%d), scale %.2f: got %u,%u,%u expected %u,%u,%u\n",x,y,double(o.scale),
				unsigned(rgb[0]),unsigned(rgb[1]),unsigned(rgb[2]),unsigned(GET_RED(expected)),unsigned(GET_GREEN(expected)),unsigned(GET_BLUE(expected)));
			return matches;
		};
		bool ok=metrics&&pixel(5,5,RGB(0,0,0))&&pixel(15,15,RGB(255,255,255))&&pixel(25,25,RGB(255,0,0))&&
			pixel(50,25,RGB(0,255,0))&&pixel(75,15,RGB(0,0,255))&&pixel(110,105,RGB(0,0,0))&&pixel(130,105,RGB(255,255,0))&&
			pixel(12,215,RGB(0,0,0))&&static_cast<Impl::FontData*>(font.handle)->glyphs.count('\t')==0&&glGetError()==GL_NO_ERROR;
		glBindFramebuffer(GL_FRAMEBUFFER,GLuint(previousFramebuffer));glDeleteFramebuffers(1,&framebuffer);glDeleteTextures(1,&image);
		DeleteFont(font.handle);o.inset=inset;
		if(!ok)o.error="Regression: clipping, cached-label translation, font metrics or GL error check failed";
		return ok;
	}
}
