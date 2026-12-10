// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizerLinuxApi.h"
#include <cstdlib>
#include <dlfcn.h>

namespace uba
{
	// All use is on the application's initialization/UI thread.
	static VisualizerLinuxLibraries* g_dispatchOwner = nullptr;
	#define UBA_API_DEFINE(Return,Name,Args) Return (*Name) Args = nullptr;
	UBA_VISUALIZER_GL_API(UBA_API_DEFINE)
	UBA_VISUALIZER_EGL_API(UBA_API_DEFINE)
	UBA_VISUALIZER_WAYLAND_API(UBA_API_DEFINE)
	UBA_VISUALIZER_WAYLAND_EGL_API(UBA_API_DEFINE)
	UBA_VISUALIZER_CURSOR_API(UBA_API_DEFINE)
	UBA_VISUALIZER_XKB_API(UBA_API_DEFINE)
	UBA_VISUALIZER_X11_API(UBA_API_DEFINE)
	#undef UBA_API_DEFINE

	static bool HasEnvironmentValue(const char* name)
	{
		const char* value = std::getenv(name);
		return value && value[0];
	}
	VisualizerLinuxDisplay ResolveVisualizerLinuxDisplay(VisualizerLinuxDisplay requested)
	{
		if (requested != VisualizerLinuxDisplay::Auto) return requested;
		if (HasEnvironmentValue("WAYLAND_DISPLAY")) return VisualizerLinuxDisplay::Wayland;
		if (HasEnvironmentValue("DISPLAY")) return VisualizerLinuxDisplay::X11;
		// Neither is set. Keep reporting the Wayland requirements, which is what
		// a desktop session missing XDG_RUNTIME_DIR/WAYLAND_DISPLAY needs to hear.
		return VisualizerLinuxDisplay::Wayland;
	}
	const char* VisualizerLinuxDisplayName(VisualizerLinuxDisplay display)
	{
		return display == VisualizerLinuxDisplay::X11 ? "X11" : "Wayland";
	}
	#define UBA_FT_DEFINE(Name) decltype(&::Name) Name = nullptr;
	UBA_VISUALIZER_FREETYPE_API(UBA_FT_DEFINE)
	#undef UBA_FT_DEFINE
	#define UBA_INTERFACE_DEFINE(Name) const wl_interface* Name##_interface_ptr = nullptr;
	UBA_VISUALIZER_WAYLAND_INTERFACES(UBA_INTERFACE_DEFINE)
	#undef UBA_INTERFACE_DEFINE

	bool VisualizerLinuxLibraries::Load(std::string& error, VisualizerLinuxDisplay display)
	{
		if(m_loaded)return true;
		if(g_dispatchOwner && g_dispatchOwner!=this){error="The Linux desktop API is already owned by another host";return false;}
		Unload(); // A failed earlier attempt must not leak dlopen references.
		error.clear();
		g_dispatchOwner=this;
		bool x11=ResolveVisualizerLinuxDisplay(display)==VisualizerLinuxDisplay::X11;
		static const char* names[]={"libwayland-client.so.0","libwayland-egl.so.1","libwayland-cursor.so.0",
			"libEGL.so.1","libGL.so.1","libfreetype.so.6","libxkbcommon.so.0","libX11.so.6"};
		// EGL, OpenGL and FreeType are always needed; the rest belong to one host.
		const bool wanted[8]={!x11,!x11,!x11,true,true,true,!x11,x11};
		for(unsigned i=0;i<8;++i)
		{
			if(!wanted[i])continue;
			m_handles[i]=dlopen(names[i],RTLD_NOW|RTLD_LOCAL);
			if(!m_handles[i])
			{
				const char* detail=dlerror();
				error=std::string("Cannot load Linux visualizer runtime library ")+names[i]+": "+(detail?detail:"unknown loader error")+
					". Install the system runtime package on the machine running the visualizer (not on the build farm).";
				return false;
			}
		}
		auto missing=[&](const char* library,const char* symbol)
		{
			error=std::string("Linux visualizer runtime ")+library+" is missing "+symbol+
				". A newer system runtime is required (Wayland client 1.20+ or Xlib, EGL/OpenGL 3.3).";
			return false;
		};
		#define UBA_RESOLVE(Return,Name,Args) Name=reinterpret_cast<decltype(Name)>(dlsym(m_handles[index],#Name)); if(!Name)return missing(names[index],#Name);
		unsigned index=3;
		UBA_VISUALIZER_EGL_API(UBA_RESOLVE)
		if(x11){index=7; UBA_VISUALIZER_X11_API(UBA_RESOLVE)}
		else
		{
			index=0; UBA_VISUALIZER_WAYLAND_API(UBA_RESOLVE)
			index=1; UBA_VISUALIZER_WAYLAND_EGL_API(UBA_RESOLVE)
			index=2; UBA_VISUALIZER_CURSOR_API(UBA_RESOLVE)
			index=6; UBA_VISUALIZER_XKB_API(UBA_RESOLVE)
		}
		#undef UBA_RESOLVE
		#define UBA_RESOLVE_GL(Return,Name,Args) \
			Name=reinterpret_cast<decltype(Name)>(dlsym(m_handles[4],#Name)); \
			if(!Name)Name=reinterpret_cast<decltype(Name)>(eglGetProcAddress(#Name)); \
			if(!Name)return missing(names[4],#Name);
		UBA_VISUALIZER_GL_API(UBA_RESOLVE_GL)
		#undef UBA_RESOLVE_GL
		#define UBA_RESOLVE_FT(Name) Name=reinterpret_cast<decltype(Name)>(dlsym(m_handles[5],#Name)); if(!Name)return missing(names[5],#Name);
		UBA_VISUALIZER_FREETYPE_API(UBA_RESOLVE_FT)
		#undef UBA_RESOLVE_FT
		#define UBA_RESOLVE_INTERFACE(Name) Name##_interface_ptr=reinterpret_cast<const wl_interface*>(dlsym(m_handles[0],#Name "_interface")); if(!Name##_interface_ptr)return missing(names[0],#Name "_interface");
		if(!x11)
		{
			UBA_VISUALIZER_WAYLAND_INTERFACES(UBA_RESOLVE_INTERFACE)
			InitializeVisualizerWaylandProtocols();
		}
		#undef UBA_RESOLVE_INTERFACE
		m_loaded=true;
		return true;
	}
	VisualizerLinuxLibraries::~VisualizerLinuxLibraries()
	{
		Unload();
	}
	void VisualizerLinuxLibraries::Unload()
	{
		for(unsigned i=8;i!=0;--i)if(m_handles[i-1]){dlclose(m_handles[i-1]);m_handles[i-1]=nullptr;}
		m_loaded=false;
		if(g_dispatchOwner!=this)return;
		g_dispatchOwner=nullptr;
		#define UBA_RESET(Return,Name,Args) Name=nullptr;
		UBA_VISUALIZER_GL_API(UBA_RESET)
		UBA_VISUALIZER_EGL_API(UBA_RESET)
		UBA_VISUALIZER_WAYLAND_API(UBA_RESET)
		UBA_VISUALIZER_WAYLAND_EGL_API(UBA_RESET)
		UBA_VISUALIZER_CURSOR_API(UBA_RESET)
		UBA_VISUALIZER_XKB_API(UBA_RESET)
		UBA_VISUALIZER_X11_API(UBA_RESET)
		#undef UBA_RESET
		#define UBA_RESET_FT(Name) Name=nullptr;
		UBA_VISUALIZER_FREETYPE_API(UBA_RESET_FT)
		#undef UBA_RESET_FT
		#define UBA_RESET_INTERFACE(Name) Name##_interface_ptr=nullptr;
		UBA_VISUALIZER_WAYLAND_INTERFACES(UBA_RESET_INTERFACE)
		#undef UBA_RESET_INTERFACE
	}
}
