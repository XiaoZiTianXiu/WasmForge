// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// Thin ABI declarations for the system APIs used by this Linux-only frontend.
// No toolkit implementation or host /usr/include tree is needed to build UBA.
// FreeType's public ABI comes from the engine's existing include-only module.
#include <cstddef>
#include <cstdint>
#include <string>
#include <ft2build.h>
#include FT_FREETYPE_H

namespace uba
{
	// Which display server the host talks to. Auto prefers Wayland and falls back
	// to X11, so a session that offers both keeps the existing behavior.
	enum class VisualizerLinuxDisplay { Auto, Wayland, X11 };
	VisualizerLinuxDisplay ResolveVisualizerLinuxDisplay(VisualizerLinuxDisplay requested);
	const char* VisualizerLinuxDisplayName(VisualizerLinuxDisplay display);

	using GLenum = unsigned int;
	using GLuint = unsigned int;
	using GLint = int;
	using GLsizei = int;
	using GLboolean = unsigned char;
	using GLubyte = unsigned char;
	using GLchar = char;
	using GLfloat = float;
	using GLbitfield = unsigned int;
	using GLsizeiptr = std::ptrdiff_t;
	inline constexpr GLenum GL_ARRAY_BUFFER=0x8892, GL_STREAM_DRAW=0x88E0, GL_TEXTURE0=0x84C0, GL_TEXTURE_2D=0x0DE1;
	inline constexpr GLenum GL_TRIANGLES=4, GL_FLOAT=0x1406, GL_UNSIGNED_BYTE=0x1401, GL_RED=0x1903, GL_R8=0x8229;
	inline constexpr GLenum GL_RGB=0x1907, GL_RGBA=0x1908, GL_RGBA8=0x8058, GL_NEAREST=0x2600, GL_LINEAR=0x2601;
	inline constexpr GLenum GL_TEXTURE_MIN_FILTER=0x2801, GL_TEXTURE_MAG_FILTER=0x2800, GL_TEXTURE_WRAP_S=0x2802, GL_TEXTURE_WRAP_T=0x2803;
	inline constexpr GLenum GL_CLAMP_TO_EDGE=0x812F, GL_UNPACK_ALIGNMENT=0x0CF5, GL_PACK_ALIGNMENT=0x0D05;
	inline constexpr GLenum GL_VERTEX_SHADER=0x8B31, GL_FRAGMENT_SHADER=0x8B30, GL_COMPILE_STATUS=0x8B81, GL_LINK_STATUS=0x8B82;
	inline constexpr GLenum GL_DEPTH_TEST=0x0B71, GL_CULL_FACE=0x0B44, GL_SCISSOR_TEST=0x0C11, GL_BLEND=0x0BE2;
	inline constexpr GLenum GL_SRC_ALPHA=0x0302, GL_ONE_MINUS_SRC_ALPHA=0x0303, GL_COLOR_BUFFER_BIT=0x4000;
	inline constexpr GLenum GL_FRAMEBUFFER=0x8D40, GL_FRAMEBUFFER_BINDING=0x8CA6, GL_COLOR_ATTACHMENT0=0x8CE0, GL_FRAMEBUFFER_COMPLETE=0x8CD5;
	inline constexpr GLenum GL_RENDERER=0x1F01, GL_VERSION=0x1F02, GL_NO_ERROR=0;
	inline constexpr GLboolean GL_FALSE=0;

	#define UBA_VISUALIZER_GL_API(X) \
		X(void,glActiveTexture,(GLenum)) \
		X(void,glAttachShader,(GLuint,GLuint)) \
		X(void,glBindBuffer,(GLenum,GLuint)) \
		X(void,glBindFramebuffer,(GLenum,GLuint)) \
		X(void,glBindTexture,(GLenum,GLuint)) \
		X(void,glBindVertexArray,(GLuint)) \
		X(void,glBlendFunc,(GLenum,GLenum)) \
		X(void,glBufferData,(GLenum,GLsizeiptr,const void*,GLenum)) \
		X(GLenum,glCheckFramebufferStatus,(GLenum)) \
		X(void,glClear,(GLbitfield)) \
		X(void,glClearColor,(GLfloat,GLfloat,GLfloat,GLfloat)) \
		X(void,glCompileShader,(GLuint)) \
		X(GLuint,glCreateProgram,()) \
		X(GLuint,glCreateShader,(GLenum)) \
		X(void,glDeleteBuffers,(GLsizei,const GLuint*)) \
		X(void,glDeleteFramebuffers,(GLsizei,const GLuint*)) \
		X(void,glDeleteProgram,(GLuint)) \
		X(void,glDeleteShader,(GLuint)) \
		X(void,glDeleteTextures,(GLsizei,const GLuint*)) \
		X(void,glDeleteVertexArrays,(GLsizei,const GLuint*)) \
		X(void,glDisable,(GLenum)) \
		X(void,glDrawArrays,(GLenum,GLint,GLsizei)) \
		X(void,glEnable,(GLenum)) \
		X(void,glEnableVertexAttribArray,(GLuint)) \
		X(void,glFramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)) \
		X(void,glGenBuffers,(GLsizei,GLuint*)) \
		X(void,glGenFramebuffers,(GLsizei,GLuint*)) \
		X(void,glGenTextures,(GLsizei,GLuint*)) \
		X(void,glGenVertexArrays,(GLsizei,GLuint*)) \
		X(GLenum,glGetError,()) \
		X(void,glGetIntegerv,(GLenum,GLint*)) \
		X(void,glGetProgramInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*)) \
		X(void,glGetProgramiv,(GLuint,GLenum,GLint*)) \
		X(void,glGetShaderInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*)) \
		X(void,glGetShaderiv,(GLuint,GLenum,GLint*)) \
		X(const GLubyte*,glGetString,(GLenum)) \
		X(GLint,glGetUniformLocation,(GLuint,const GLchar*)) \
		X(void,glLinkProgram,(GLuint)) \
		X(void,glPixelStorei,(GLenum,GLint)) \
		X(void,glReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void*)) \
		X(void,glShaderSource,(GLuint,GLsizei,const GLchar* const*,const GLint*)) \
		X(void,glTexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)) \
		X(void,glTexParameteri,(GLenum,GLenum,GLint)) \
		X(void,glTexSubImage2D,(GLenum,GLint,GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,const void*)) \
		X(void,glUniform1i,(GLint,GLint)) \
		X(void,glUniform2f,(GLint,GLfloat,GLfloat)) \
		X(void,glUseProgram,(GLuint)) \
		X(void,glVertexAttribPointer,(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*)) \
		X(void,glViewport,(GLint,GLint,GLsizei,GLsizei))

	using EGLDisplay=void*;
	using EGLSurface=void*;
	using EGLContext=void*;
	using EGLConfig=void*;
	using EGLNativeDisplayType=void*;
	using EGLNativeWindowType=std::uintptr_t;
	using EGLint=int;
	using EGLenum=unsigned int;
	using EGLBoolean=unsigned int;
	using EGLProc=void(*)();
	inline constexpr EGLDisplay EGL_NO_DISPLAY=nullptr;
	inline constexpr EGLSurface EGL_NO_SURFACE=nullptr;
	inline constexpr EGLContext EGL_NO_CONTEXT=nullptr;
	inline constexpr EGLint EGL_NONE=0x3038, EGL_SURFACE_TYPE=0x3033, EGL_WINDOW_BIT=4, EGL_RENDERABLE_TYPE=0x3040, EGL_OPENGL_BIT=8;
	inline constexpr EGLint EGL_RED_SIZE=0x3024, EGL_GREEN_SIZE=0x3023, EGL_BLUE_SIZE=0x3022, EGL_ALPHA_SIZE=0x3021;
	inline constexpr EGLint EGL_CONTEXT_MAJOR_VERSION=0x3098, EGL_CONTEXT_MINOR_VERSION=0x30FB, EGL_CONTEXT_OPENGL_PROFILE_MASK=0x30FD;
	inline constexpr EGLint EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT=1, EGL_HEIGHT=0x3056, EGL_NATIVE_VISUAL_ID=0x302E;
	inline constexpr EGLenum EGL_OPENGL_API=0x30A2;
	#define UBA_VISUALIZER_EGL_API(X) \
		X(EGLDisplay,eglGetDisplay,(EGLNativeDisplayType)) \
		X(EGLBoolean,eglInitialize,(EGLDisplay,EGLint*,EGLint*)) \
		X(EGLBoolean,eglBindAPI,(EGLenum)) \
		X(EGLBoolean,eglChooseConfig,(EGLDisplay,const EGLint*,EGLConfig*,EGLint,EGLint*)) \
		X(EGLBoolean,eglGetConfigAttrib,(EGLDisplay,EGLConfig,EGLint,EGLint*)) \
		X(EGLContext,eglCreateContext,(EGLDisplay,EGLConfig,EGLContext,const EGLint*)) \
		X(EGLSurface,eglCreateWindowSurface,(EGLDisplay,EGLConfig,EGLNativeWindowType,const EGLint*)) \
		X(EGLBoolean,eglMakeCurrent,(EGLDisplay,EGLSurface,EGLSurface,EGLContext)) \
		X(EGLBoolean,eglSwapInterval,(EGLDisplay,EGLint)) \
		X(EGLBoolean,eglSwapBuffers,(EGLDisplay,EGLSurface)) \
		X(EGLBoolean,eglQuerySurface,(EGLDisplay,EGLSurface,EGLint,EGLint*)) \
		X(EGLBoolean,eglDestroySurface,(EGLDisplay,EGLSurface)) \
		X(EGLBoolean,eglDestroyContext,(EGLDisplay,EGLContext)) \
		X(EGLBoolean,eglTerminate,(EGLDisplay)) \
		X(EGLProc,eglGetProcAddress,(const char*))

	struct wl_proxy; struct wl_display; struct wl_registry; struct wl_compositor; struct wl_surface; struct wl_shm;
	struct wl_seat; struct wl_pointer; struct wl_keyboard; struct wl_buffer; struct wl_callback; struct wl_output;
	struct wl_data_device_manager; struct wl_data_device; struct wl_data_source; struct wl_data_offer;
	struct wl_egl_window; struct wl_cursor_theme;
	struct xdg_wm_base; struct xdg_surface; struct xdg_toplevel;
	struct wp_viewporter; struct wp_viewport; struct wp_fractional_scale_manager_v1; struct wp_fractional_scale_v1;
	using wl_fixed_t=std::int32_t;
	struct wl_array { std::size_t size,alloc; void* data; };
	struct wl_interface;
	struct wl_message { const char* name; const char* signature; const wl_interface** types; };
	struct wl_interface { const char* name; int version; int method_count; const wl_message* methods; int event_count; const wl_message* events; };
	struct wl_cursor_image { std::uint32_t width,height,hotspot_x,hotspot_y,delay; };
	struct wl_cursor { unsigned int image_count; wl_cursor_image** images; char* name; };
	static_assert(sizeof(void*)==8 && sizeof(wl_interface)==40 && sizeof(wl_message)==24 && sizeof(wl_array)==24,
		"Linux desktop ABI declarations require a 64-bit target");
	inline double wl_fixed_to_double(wl_fixed_t value){return double(value)/256.0;}
	inline wl_fixed_t wl_fixed_from_int(int value){return wl_fixed_t(value*256);}
	inline constexpr std::uint32_t WL_SEAT_CAPABILITY_POINTER=1, WL_SEAT_CAPABILITY_KEYBOARD=2;
	inline constexpr std::uint32_t WL_POINTER_BUTTON_STATE_RELEASED=0, WL_POINTER_BUTTON_STATE_PRESSED=1;
	inline constexpr std::uint32_t WL_POINTER_AXIS_VERTICAL_SCROLL=0, WL_POINTER_AXIS_HORIZONTAL_SCROLL=1;
	inline constexpr std::uint32_t WL_POINTER_AXIS_SOURCE_WHEEL=0, WL_POINTER_AXIS_SOURCE_FINGER=1, WL_POINTER_AXIS_SOURCE_WHEEL_TILT=3;
	inline constexpr std::uint32_t WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1=1, WL_KEYBOARD_KEY_STATE_PRESSED=1;
	inline constexpr std::uint32_t XDG_TOPLEVEL_RESIZE_EDGE_NONE=0, XDG_TOPLEVEL_RESIZE_EDGE_TOP=1, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM=2, XDG_TOPLEVEL_RESIZE_EDGE_LEFT=4, XDG_TOPLEVEL_RESIZE_EDGE_RIGHT=8;
	#define UBA_VISUALIZER_WAYLAND_API(X) \
		X(wl_display*,wl_display_connect,(const char*)) \
		X(void,wl_display_disconnect,(wl_display*)) \
		X(int,wl_display_roundtrip,(wl_display*)) \
		X(int,wl_display_dispatch,(wl_display*)) \
		X(int,wl_display_dispatch_pending,(wl_display*)) \
		X(int,wl_display_prepare_read,(wl_display*)) \
		X(void,wl_display_cancel_read,(wl_display*)) \
		X(int,wl_display_read_events,(wl_display*)) \
		X(int,wl_display_flush,(wl_display*)) \
		X(int,wl_display_get_fd,(wl_display*)) \
		X(wl_proxy*,wl_proxy_marshal_flags,(wl_proxy*,std::uint32_t,const wl_interface*,std::uint32_t,std::uint32_t,...)) \
		X(void,wl_proxy_destroy,(wl_proxy*)) \
		X(std::uint32_t,wl_proxy_get_version,(wl_proxy*)) \
		X(int,wl_proxy_add_listener,(wl_proxy*,void(**)(void),void*))
	#define UBA_VISUALIZER_WAYLAND_EGL_API(X) \
		X(wl_egl_window*,wl_egl_window_create,(wl_surface*,int,int)) \
		X(void,wl_egl_window_destroy,(wl_egl_window*)) \
		X(void,wl_egl_window_resize,(wl_egl_window*,int,int,int,int))
	#define UBA_VISUALIZER_CURSOR_API(X) \
		X(wl_cursor_theme*,wl_cursor_theme_load,(const char*,int,wl_shm*)) \
		X(void,wl_cursor_theme_destroy,(wl_cursor_theme*)) \
		X(wl_cursor*,wl_cursor_theme_get_cursor,(wl_cursor_theme*,const char*)) \
		X(wl_buffer*,wl_cursor_image_get_buffer,(wl_cursor_image*))
	#define UBA_VISUALIZER_WAYLAND_INTERFACES(X) \
		X(wl_registry) X(wl_compositor) X(wl_surface) X(wl_shm) X(wl_seat) X(wl_pointer) X(wl_keyboard) \
		X(wl_callback) X(wl_output) X(wl_data_device_manager) X(wl_data_device) X(wl_data_source)
	#define UBA_INTERFACE_DECL(Name) extern const wl_interface* Name##_interface_ptr;
	UBA_VISUALIZER_WAYLAND_INTERFACES(UBA_INTERFACE_DECL)
	#undef UBA_INTERFACE_DECL
	// Keep callers using the actual libwayland interface objects, not ABI copies.
	#define wl_compositor_interface (*wl_compositor_interface_ptr)
	#define wl_shm_interface (*wl_shm_interface_ptr)
	#define wl_seat_interface (*wl_seat_interface_ptr)
	#define wl_data_device_manager_interface (*wl_data_device_manager_interface_ptr)

	struct wl_registry_listener { void(*global)(void*,wl_registry*,std::uint32_t,const char*,std::uint32_t); void(*remove)(void*,wl_registry*,std::uint32_t); };
	struct wl_seat_listener { void(*capabilities)(void*,wl_seat*,std::uint32_t); void(*name)(void*,wl_seat*,const char*); };
	struct wl_callback_listener { void(*done)(void*,wl_callback*,std::uint32_t); };
	struct wl_pointer_listener
	{
		void(*enter)(void*,wl_pointer*,std::uint32_t,wl_surface*,wl_fixed_t,wl_fixed_t);
		void(*leave)(void*,wl_pointer*,std::uint32_t,wl_surface*);
		void(*motion)(void*,wl_pointer*,std::uint32_t,wl_fixed_t,wl_fixed_t);
		void(*button)(void*,wl_pointer*,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t);
		void(*axis)(void*,wl_pointer*,std::uint32_t,std::uint32_t,wl_fixed_t);
		void(*frame)(void*,wl_pointer*);
		void(*axis_source)(void*,wl_pointer*,std::uint32_t);
		void(*axis_stop)(void*,wl_pointer*,std::uint32_t,std::uint32_t);
		void(*axis_discrete)(void*,wl_pointer*,std::uint32_t,std::int32_t);
	};
	struct wl_keyboard_listener
	{
		void(*keymap)(void*,wl_keyboard*,std::uint32_t,std::int32_t,std::uint32_t);
		void(*enter)(void*,wl_keyboard*,std::uint32_t,wl_surface*,wl_array*);
		void(*leave)(void*,wl_keyboard*,std::uint32_t,wl_surface*);
		void(*key)(void*,wl_keyboard*,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t);
		void(*modifiers)(void*,wl_keyboard*,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t);
		void(*repeat_info)(void*,wl_keyboard*,std::int32_t,std::int32_t);
	};
	struct wl_data_source_listener
	{
		void(*target)(void*,wl_data_source*,const char*);
		void(*send)(void*,wl_data_source*,const char*,std::int32_t);
		void(*cancelled)(void*,wl_data_source*);
		void(*drop_performed)(void*,wl_data_source*);
		void(*finished)(void*,wl_data_source*);
		void(*action)(void*,wl_data_source*,std::uint32_t);
	};
	struct wl_data_device_listener
	{
		void(*offer)(void*,wl_data_device*,wl_data_offer*);
		void(*enter)(void*,wl_data_device*,std::uint32_t,wl_surface*,wl_fixed_t,wl_fixed_t,wl_data_offer*);
		void(*leave)(void*,wl_data_device*);
		void(*motion)(void*,wl_data_device*,std::uint32_t,wl_fixed_t,wl_fixed_t);
		void(*drop)(void*,wl_data_device*);
		void(*selection)(void*,wl_data_device*,wl_data_offer*);
	};
	struct xdg_wm_base_listener { void(*ping)(void*,xdg_wm_base*,std::uint32_t); };
	struct xdg_surface_listener { void(*configure)(void*,xdg_surface*,std::uint32_t); };
	struct xdg_toplevel_listener { void(*configure)(void*,xdg_toplevel*,std::int32_t,std::int32_t,wl_array*); void(*close)(void*,xdg_toplevel*); };
	struct wp_fractional_scale_v1_listener { void(*preferred_scale)(void*,wp_fractional_scale_v1*,std::uint32_t); };

	struct xkb_context; struct xkb_keymap; struct xkb_state;
	using xkb_keysym_t=std::uint32_t;
	inline constexpr int XKB_CONTEXT_NO_FLAGS=0, XKB_KEYMAP_FORMAT_TEXT_V1=1, XKB_KEYMAP_COMPILE_NO_FLAGS=0, XKB_STATE_MODS_EFFECTIVE=8;
	inline constexpr const char* XKB_MOD_NAME_CTRL="Control";
	inline constexpr const char* XKB_MOD_NAME_SHIFT="Shift";
	inline constexpr xkb_keysym_t XKB_KEY_Escape=0xff1b, XKB_KEY_F1=0xffbe, XKB_KEY_BackSpace=0xff08, XKB_KEY_Tab=0xff09;
	inline constexpr xkb_keysym_t XKB_KEY_Up=0xff52, XKB_KEY_Down=0xff54, XKB_KEY_Page_Up=0xff55, XKB_KEY_Page_Down=0xff56;
	inline constexpr xkb_keysym_t XKB_KEY_space=' ', XKB_KEY_c='c', XKB_KEY_C='C', XKB_KEY_a='a', XKB_KEY_A='A', XKB_KEY_l='l', XKB_KEY_L='L', XKB_KEY_e='e';
	#define UBA_VISUALIZER_XKB_API(X) \
		X(xkb_context*,xkb_context_new,(int)) \
		X(void,xkb_context_unref,(xkb_context*)) \
		X(xkb_keymap*,xkb_keymap_new_from_string,(xkb_context*,const char*,int,int)) \
		X(void,xkb_keymap_unref,(xkb_keymap*)) \
		X(int,xkb_keymap_key_repeats,(xkb_keymap*,std::uint32_t)) \
		X(xkb_state*,xkb_state_new,(xkb_keymap*)) \
		X(void,xkb_state_unref,(xkb_state*)) \
		X(xkb_keysym_t,xkb_state_key_get_one_sym,(xkb_state*,std::uint32_t)) \
		X(int,xkb_state_key_get_utf8,(xkb_state*,std::uint32_t,char*,std::size_t)) \
		X(int,xkb_state_mod_name_is_active,(xkb_state*,const char*,int)) \
		X(int,xkb_state_update_mask,(xkb_state*,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t,std::uint32_t))

	// Xlib. X11 keysym values are the ones xkbcommon reports, so the shared view
	// keeps taking xkb_keysym_t and no second key table is needed. Event structs
	// are the members of the XEvent union, which all start at its base address.
	struct Display; struct XVisual;
	using XID=unsigned long;
	using XWindow=XID; using XColormap=XID; using XCursor=XID; using XPixmap=XID;
	using XAtom=unsigned long; using XVisualID=unsigned long; using XKeySym=unsigned long; using XTime=unsigned long;
	inline constexpr XAtom XNone=0, XA_ATOM=4, XA_CARDINAL=6, XA_INTEGER=19, XA_STRING=31;
	inline constexpr XTime XCurrentTime=0;
	inline constexpr int XKeyPress=2, XButtonPress=4, XButtonRelease=5, XMotionNotify=6, XLeaveNotify=8;
	inline constexpr int XFocusIn=9, XFocusOut=10, XExpose=12, XMapNotify=19, XConfigureNotify=22;
	inline constexpr int XPropertyNotify=28, XSelectionClear=29, XSelectionRequest=30, XSelectionNotify=31;
	inline constexpr int XClientMessage=33, XMappingNotify=34;
	inline constexpr long XKeyPressMask=1L<<0, XButtonPressMask=1L<<2, XButtonReleaseMask=1L<<3;
	inline constexpr long XLeaveWindowMask=1L<<5, XPointerMotionMask=1L<<6, XExposureMask=1L<<15;
	inline constexpr long XStructureNotifyMask=1L<<17, XSubstructureNotifyMask=1L<<19, XSubstructureRedirectMask=1L<<20;
	inline constexpr long XFocusChangeMask=1L<<21, XPropertyChangeMask=1L<<22;
	inline constexpr unsigned long XCWBackPixel=1L<<1, XCWBorderPixel=1L<<3, XCWEventMask=1L<<11, XCWColormap=1L<<13;
	inline constexpr unsigned XInputOutput=1;
	inline constexpr int XAllocNone=0, XVisualIDMask=0x1, XPropModeReplace=0, XPMinSize=1<<4;
	inline constexpr unsigned XShiftMask=1<<0, XControlMask=1<<2, XButton1Mask=1<<8;
	// Core cursor font glyphs, from X11/cursorfont.h.
	inline constexpr unsigned XC_left_ptr=68, XC_left_side=70, XC_right_side=96, XC_top_side=138, XC_bottom_side=16;
	inline constexpr unsigned XC_top_left_corner=134, XC_top_right_corner=136, XC_bottom_left_corner=12, XC_bottom_right_corner=14, XC_hand2=60;
	// _NET_WM_MOVERESIZE directions and _NET_WM_STATE actions, from the EWMH spec.
	inline constexpr long XMoveResizeSizeTopLeft=0, XMoveResizeSizeTop=1, XMoveResizeSizeTopRight=2;
	inline constexpr long XMoveResizeSizeRight=3, XMoveResizeSizeBottomRight=4, XMoveResizeSizeBottom=5;
	inline constexpr long XMoveResizeSizeBottomLeft=6, XMoveResizeSizeLeft=7, XMoveResizeMove=8;
	inline constexpr long XNetWmStateAdd=1, XNetWmStateToggle=2;
	struct XVisualInfo { XVisual* visual; XVisualID visualid; int screen,depth,visualClass;
		unsigned long red_mask,green_mask,blue_mask; int colormap_size,bits_per_rgb; };
	struct XSetWindowAttributes { XPixmap background_pixmap; unsigned long background_pixel; XPixmap border_pixmap;
		unsigned long border_pixel; int bit_gravity,win_gravity,backing_store; unsigned long backing_planes,backing_pixel;
		int save_under; long event_mask,do_not_propagate_mask; int override_redirect; XColormap colormap; XCursor cursor; };
	struct XSizeHints { long flags; int x,y,width,height,min_width,min_height,max_width,max_height,width_inc,height_inc;
		struct { int x,y; } min_aspect,max_aspect; int base_width,base_height,win_gravity; };
	struct XClassHint { char* res_name; char* res_class; };
	union XEvent { int type; long pad[24]; };
	struct XAnyEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window; };
	struct XKeyEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window,root,subwindow;
		XTime time; int x,y,x_root,y_root; unsigned state,keycode; int same_screen; };
	struct XButtonEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window,root,subwindow;
		XTime time; int x,y,x_root,y_root; unsigned state,button; int same_screen; };
	struct XMotionEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window,root,subwindow;
		XTime time; int x,y,x_root,y_root; unsigned state; char is_hint; int same_screen; };
	struct XCrossingEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window,root,subwindow;
		XTime time; int x,y,x_root,y_root; int mode,detail; int same_screen,focus; unsigned state; };
	struct XConfigureEvent { int type; unsigned long serial; int send_event; Display* display; XWindow event,window;
		int x,y,width,height,border_width; XWindow above; int override_redirect; };
	struct XClientMessageEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window;
		XAtom message_type; int format; union { char b[20]; short s[10]; long l[5]; } data; };
	struct XSelectionRequestEvent { int type; unsigned long serial; int send_event; Display* display;
		XWindow owner,requestor; XAtom selection,target,property; XTime time; };
	struct XSelectionEvent { int type; unsigned long serial; int send_event; Display* display;
		XWindow requestor; XAtom selection,target,property; XTime time; };
	struct XPropertyEvent { int type; unsigned long serial; int send_event; Display* display; XWindow window;
		XAtom atom; XTime time; int state; };
	struct XErrorEvent { int type; Display* display; XID resourceid; unsigned long serial;
		unsigned char error_code,request_code,minor_code; };
	using XErrorHandler=int(*)(Display*,XErrorEvent*);
	static_assert(sizeof(XEvent)==192 && sizeof(XSetWindowAttributes)==112 && sizeof(XVisualInfo)==64,
		"Xlib ABI declarations require a 64-bit LP64 target");
	#define UBA_VISUALIZER_X11_API(X) \
		X(Display*,XOpenDisplay,(const char*)) \
		X(int,XCloseDisplay,(Display*)) \
		X(int,XConnectionNumber,(Display*)) \
		X(int,XDefaultScreen,(Display*)) \
		X(XWindow,XRootWindow,(Display*,int)) \
		X(XVisualInfo*,XGetVisualInfo,(Display*,long,XVisualInfo*,int*)) \
		X(int,XFree,(void*)) \
		X(XColormap,XCreateColormap,(Display*,XWindow,XVisual*,int)) \
		X(int,XFreeColormap,(Display*,XColormap)) \
		X(XWindow,XCreateWindow,(Display*,XWindow,int,int,unsigned,unsigned,unsigned,int,unsigned,XVisual*,unsigned long,XSetWindowAttributes*)) \
		X(int,XDestroyWindow,(Display*,XWindow)) \
		X(int,XMapWindow,(Display*,XWindow)) \
		X(int,XResizeWindow,(Display*,XWindow,unsigned,unsigned)) \
		X(int,XStoreName,(Display*,XWindow,const char*)) \
		X(int,XSetClassHint,(Display*,XWindow,XClassHint*)) \
		X(void,XSetWMNormalHints,(Display*,XWindow,XSizeHints*)) \
		X(XAtom,XInternAtom,(Display*,const char*,int)) \
		X(int,XSetWMProtocols,(Display*,XWindow,XAtom*,int)) \
		X(int,XChangeProperty,(Display*,XWindow,XAtom,XAtom,int,int,const unsigned char*,int)) \
		X(int,XGetWindowProperty,(Display*,XWindow,XAtom,long,long,int,XAtom,XAtom*,int*,unsigned long*,unsigned long*,unsigned char**)) \
		X(int,XSendEvent,(Display*,XWindow,int,long,XEvent*)) \
		X(int,XPending,(Display*)) \
		X(int,XNextEvent,(Display*,XEvent*)) \
		X(int,XFlush,(Display*)) \
		X(int,XSync,(Display*,int)) \
		X(int,XLookupString,(XKeyEvent*,char*,int,XKeySym*,void*)) \
		X(int,XRefreshKeyboardMapping,(XEvent*)) \
		X(int,XSetSelectionOwner,(Display*,XAtom,XWindow,XTime)) \
		X(int,XConvertSelection,(Display*,XAtom,XAtom,XAtom,XWindow,XTime)) \
		X(int,XDeleteProperty,(Display*,XWindow,XAtom)) \
		X(XWindow,XGetSelectionOwner,(Display*,XAtom)) \
		X(XCursor,XCreateFontCursor,(Display*,unsigned)) \
		X(int,XDefineCursor,(Display*,XWindow,XCursor)) \
		X(int,XFreeCursor,(Display*,XCursor)) \
		X(int,XUngrabPointer,(Display*,XTime)) \
		X(long,XExtendedMaxRequestSize,(Display*)) \
		X(long,XMaxRequestSize,(Display*)) \
		X(char*,XResourceManagerString,(Display*)) \
		X(XErrorHandler,XSetErrorHandler,(XErrorHandler))

	#define UBA_VISUALIZER_FREETYPE_API(X) \
		X(FT_Init_FreeType) X(FT_Done_FreeType) X(FT_New_Face) X(FT_Done_Face) X(FT_Set_Pixel_Sizes) X(FT_Load_Char)
	#define UBA_API_DECL(Return,Name,Args) extern Return (*Name) Args;
	UBA_VISUALIZER_GL_API(UBA_API_DECL)
	UBA_VISUALIZER_EGL_API(UBA_API_DECL)
	UBA_VISUALIZER_WAYLAND_API(UBA_API_DECL)
	UBA_VISUALIZER_WAYLAND_EGL_API(UBA_API_DECL)
	UBA_VISUALIZER_CURSOR_API(UBA_API_DECL)
	UBA_VISUALIZER_XKB_API(UBA_API_DECL)
	UBA_VISUALIZER_X11_API(UBA_API_DECL)
	#undef UBA_API_DECL
	#define UBA_FT_DECL(Name) extern decltype(&::Name) Name;
	UBA_VISUALIZER_FREETYPE_API(UBA_FT_DECL)
	#undef UBA_FT_DECL

	// The app owns one dispatch table. Keep it alive until all fonts, EGL and
	// window-system objects have been destroyed; no system library is needed at
	// link time. Only the libraries the selected display server needs are opened,
	// so an X11-only machine is not asked for Wayland packages, or the reverse.
	class VisualizerLinuxLibraries
	{
	public:
		VisualizerLinuxLibraries() = default;
		~VisualizerLinuxLibraries();
		VisualizerLinuxLibraries(const VisualizerLinuxLibraries&) = delete;
		VisualizerLinuxLibraries& operator=(const VisualizerLinuxLibraries&) = delete;
		bool Load(std::string& error, VisualizerLinuxDisplay display);
	private:
		void Unload();
		void* m_handles[8] = {};
		bool m_loaded = false;
	};

	extern wl_interface xdg_wm_base_interface, xdg_surface_interface, xdg_toplevel_interface;
	extern wl_interface wp_viewporter_interface, wp_viewport_interface;
	extern wl_interface wp_fractional_scale_manager_v1_interface, wp_fractional_scale_v1_interface;
	void InitializeVisualizerWaylandProtocols();
	template<class T> wl_proxy* WlProxy(T* object){return reinterpret_cast<wl_proxy*>(object);}
	template<class T,class L> int WlListen(T* object,const L* listener,void* data)
	{
		return wl_proxy_add_listener(WlProxy(object),reinterpret_cast<void(**)(void)>(const_cast<L*>(listener)),data);
	}
	#define UBA_WL_LISTENER(Type) inline int Type##_add_listener(Type* p,const Type##_listener* l,void* d){return WlListen(p,l,d);}
	UBA_WL_LISTENER(wl_registry) UBA_WL_LISTENER(wl_seat) UBA_WL_LISTENER(wl_pointer) UBA_WL_LISTENER(wl_keyboard)
	UBA_WL_LISTENER(wl_callback) UBA_WL_LISTENER(wl_data_device) UBA_WL_LISTENER(wl_data_source)
	UBA_WL_LISTENER(xdg_wm_base) UBA_WL_LISTENER(xdg_surface) UBA_WL_LISTENER(xdg_toplevel) UBA_WL_LISTENER(wp_fractional_scale_v1)
	#undef UBA_WL_LISTENER
	wl_registry* wl_display_get_registry(wl_display*);
	void* wl_registry_bind(wl_registry*,std::uint32_t,const wl_interface*,std::uint32_t);
	wl_surface* wl_compositor_create_surface(wl_compositor*);
	wl_pointer* wl_seat_get_pointer(wl_seat*);
	wl_keyboard* wl_seat_get_keyboard(wl_seat*);
	wl_callback* wl_surface_frame(wl_surface*);
	wl_data_device* wl_data_device_manager_get_data_device(wl_data_device_manager*,wl_seat*);
	wl_data_source* wl_data_device_manager_create_data_source(wl_data_device_manager*);
	void wl_pointer_set_cursor(wl_pointer*,std::uint32_t,wl_surface*,std::int32_t,std::int32_t);
	void wl_surface_attach(wl_surface*,wl_buffer*,std::int32_t,std::int32_t);
	void wl_surface_damage(wl_surface*,std::int32_t,std::int32_t,std::int32_t,std::int32_t);
	void wl_surface_commit(wl_surface*);
	void wl_data_source_offer(wl_data_source*,const char*);
	void wl_data_device_set_selection(wl_data_device*,wl_data_source*,std::uint32_t);
	void wl_registry_destroy(wl_registry*); void wl_compositor_destroy(wl_compositor*); void wl_shm_destroy(wl_shm*);
	void wl_callback_destroy(wl_callback*); void wl_data_device_manager_destroy(wl_data_device_manager*);
	void wl_seat_release(wl_seat*); void wl_pointer_release(wl_pointer*); void wl_keyboard_release(wl_keyboard*);
	void wl_surface_destroy(wl_surface*); void wl_data_source_destroy(wl_data_source*); void wl_data_offer_destroy(wl_data_offer*);
	void wl_data_device_release(wl_data_device*);
	xdg_surface* xdg_wm_base_get_xdg_surface(xdg_wm_base*,wl_surface*);
	xdg_toplevel* xdg_surface_get_toplevel(xdg_surface*);
	void xdg_wm_base_pong(xdg_wm_base*,std::uint32_t);
	void xdg_surface_ack_configure(xdg_surface*,std::uint32_t);
	void xdg_toplevel_set_title(xdg_toplevel*,const char*);
	void xdg_toplevel_set_app_id(xdg_toplevel*,const char*);
	void xdg_toplevel_set_min_size(xdg_toplevel*,std::int32_t,std::int32_t);
	void xdg_toplevel_move(xdg_toplevel*,wl_seat*,std::uint32_t);
	void xdg_toplevel_resize(xdg_toplevel*,wl_seat*,std::uint32_t,std::uint32_t);
	void xdg_toplevel_set_maximized(xdg_toplevel*);
	void xdg_wm_base_destroy(xdg_wm_base*); void xdg_surface_destroy(xdg_surface*); void xdg_toplevel_destroy(xdg_toplevel*);
	wp_viewport* wp_viewporter_get_viewport(wp_viewporter*,wl_surface*);
	void wp_viewport_set_destination(wp_viewport*,std::int32_t,std::int32_t);
	void wp_viewporter_destroy(wp_viewporter*); void wp_viewport_destroy(wp_viewport*);
	wp_fractional_scale_v1* wp_fractional_scale_manager_v1_get_fractional_scale(wp_fractional_scale_manager_v1*,wl_surface*);
	void wp_fractional_scale_manager_v1_destroy(wp_fractional_scale_manager_v1*);
	void wp_fractional_scale_v1_destroy(wp_fractional_scale_v1*);
}
