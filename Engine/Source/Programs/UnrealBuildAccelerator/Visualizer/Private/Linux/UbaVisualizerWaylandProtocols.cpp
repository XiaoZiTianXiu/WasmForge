// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UBA-owned bindings for the small, explicitly versioned protocol surface used
// by the visualizer. libwayland still owns transport, proxies and dispatch.
// Protocol definitions: wayland.app/protocols/{xdg-shell,viewporter,fractional-scale-v1}
// Client ABI: wayland.freedesktop.org/docs/html/apb.html
#include "UbaVisualizerLinuxApi.h"

namespace uba
{
	wl_interface xdg_wm_base_interface{},xdg_surface_interface{},xdg_toplevel_interface{};
	wl_interface wp_viewporter_interface{},wp_viewport_interface{};
	wl_interface wp_fractional_scale_manager_v1_interface{},wp_fractional_scale_v1_interface{};

	void InitializeVisualizerWaylandProtocols()
	{
		// Bind only version 1 of these extension interfaces. Unused requests still
		// occupy their specified opcode slots; newer events are never negotiated.
		static wl_interface positioner{"xdg_positioner",1,0,nullptr,0,nullptr};
		static wl_interface popup{"xdg_popup",1,0,nullptr,0,nullptr};
		static const wl_interface* positionerTypes[]={&positioner};
		static const wl_interface* surfaceTypes[2];
		surfaceTypes[0]=&xdg_surface_interface;surfaceTypes[1]=wl_surface_interface_ptr;
		static const wl_message shellRequests[]={
			{"destroy","",nullptr},{"create_positioner","n",positionerTypes},
			{"get_xdg_surface","no",surfaceTypes},{"pong","u",nullptr}};
		static const wl_message shellEvents[]={{"ping","u",nullptr}};
		xdg_wm_base_interface={"xdg_wm_base",1,4,shellRequests,1,shellEvents};

		static const wl_interface* toplevelTypes[]={&xdg_toplevel_interface};
		static const wl_interface* popupTypes[]={&popup,&xdg_surface_interface,&positioner};
		static const wl_message surfaceRequests[]={
			{"destroy","",nullptr},{"get_toplevel","n",toplevelTypes},{"get_popup","n?oo",popupTypes},
			{"set_window_geometry","iiii",nullptr},{"ack_configure","u",nullptr}};
		static const wl_message surfaceEvents[]={{"configure","u",nullptr}};
		xdg_surface_interface={"xdg_surface",1,5,surfaceRequests,1,surfaceEvents};

		static const wl_interface* seatTypes[4];
		seatTypes[0]=wl_seat_interface_ptr;
		static const wl_interface* outputTypes[1];
		outputTypes[0]=wl_output_interface_ptr;
		static const wl_message toplevelRequests[]={
			{"destroy","",nullptr},{"set_parent","?o",toplevelTypes},{"set_title","s",nullptr},{"set_app_id","s",nullptr},
			{"show_window_menu","ouii",seatTypes},{"move","ou",seatTypes},{"resize","ouu",seatTypes},
			{"set_max_size","ii",nullptr},{"set_min_size","ii",nullptr},{"set_maximized","",nullptr},{"unset_maximized","",nullptr},
			{"set_fullscreen","?o",outputTypes},{"unset_fullscreen","",nullptr},{"set_minimized","",nullptr}};
		static const wl_message toplevelEvents[]={{"configure","iia",nullptr},{"close","",nullptr}};
		xdg_toplevel_interface={"xdg_toplevel",1,14,toplevelRequests,2,toplevelEvents};

		static const wl_interface* viewportTypes[2];
		viewportTypes[0]=&wp_viewport_interface;viewportTypes[1]=wl_surface_interface_ptr;
		static const wl_message viewporterRequests[]={{"destroy","",nullptr},{"get_viewport","no",viewportTypes}};
		static const wl_message viewportRequests[]={{"destroy","",nullptr},{"set_source","ffff",nullptr},{"set_destination","ii",nullptr}};
		wp_viewporter_interface={"wp_viewporter",1,2,viewporterRequests,0,nullptr};
		wp_viewport_interface={"wp_viewport",1,3,viewportRequests,0,nullptr};

		static const wl_interface* scaleTypes[2];
		scaleTypes[0]=&wp_fractional_scale_v1_interface;scaleTypes[1]=wl_surface_interface_ptr;
		static const wl_message scaleManagerRequests[]={{"destroy","",nullptr},{"get_fractional_scale","no",scaleTypes}};
		static const wl_message scaleRequests[]={{"destroy","",nullptr}};
		static const wl_message scaleEvents[]={{"preferred_scale","u",nullptr}};
		wp_fractional_scale_manager_v1_interface={"wp_fractional_scale_manager_v1",1,2,scaleManagerRequests,0,nullptr};
		wp_fractional_scale_v1_interface={"wp_fractional_scale_v1",1,1,scaleRequests,1,scaleEvents};
	}

	namespace
	{
		template<class T,class... Args> void Send(T* p,std::uint32_t opcode,Args... args)
		{
			auto* proxy=WlProxy(p);
			wl_proxy_marshal_flags(proxy,opcode,nullptr,wl_proxy_get_version(proxy),0,args...);
		}
		template<class Result,class T,class... Args> Result* Create(T* p,std::uint32_t opcode,const wl_interface* type,Args... args)
		{
			auto* proxy=WlProxy(p);
			return reinterpret_cast<Result*>(wl_proxy_marshal_flags(proxy,opcode,type,wl_proxy_get_version(proxy),0,args...));
		}
		template<class T> void Destroy(T* p,std::uint32_t opcode)
		{
			auto* proxy=WlProxy(p);
			wl_proxy_marshal_flags(proxy,opcode,nullptr,wl_proxy_get_version(proxy),1);
		}
	}
	wl_registry* wl_display_get_registry(wl_display* p)
	{
		return Create<wl_registry>(p,1,wl_registry_interface_ptr,static_cast<void*>(nullptr));
	}
	void* wl_registry_bind(wl_registry* p,std::uint32_t name,const wl_interface* type,std::uint32_t version)
	{
		return wl_proxy_marshal_flags(WlProxy(p),0,type,version,0,name,type->name,version,static_cast<void*>(nullptr));
	}
	wl_surface* wl_compositor_create_surface(wl_compositor* p)
	{
		return Create<wl_surface>(p,0,wl_surface_interface_ptr,static_cast<void*>(nullptr));
	}
	wl_pointer* wl_seat_get_pointer(wl_seat* p){return Create<wl_pointer>(p,0,wl_pointer_interface_ptr,static_cast<void*>(nullptr));}
	wl_keyboard* wl_seat_get_keyboard(wl_seat* p){return Create<wl_keyboard>(p,1,wl_keyboard_interface_ptr,static_cast<void*>(nullptr));}
	wl_callback* wl_surface_frame(wl_surface* p){return Create<wl_callback>(p,3,wl_callback_interface_ptr,static_cast<void*>(nullptr));}
	wl_data_device* wl_data_device_manager_get_data_device(wl_data_device_manager* p,wl_seat* seat)
	{
		return Create<wl_data_device>(p,1,wl_data_device_interface_ptr,static_cast<void*>(nullptr),seat);
	}
	wl_data_source* wl_data_device_manager_create_data_source(wl_data_device_manager* p)
	{
		return Create<wl_data_source>(p,0,wl_data_source_interface_ptr,static_cast<void*>(nullptr));
	}
	void wl_pointer_set_cursor(wl_pointer* p,std::uint32_t serial,wl_surface* surface,std::int32_t x,std::int32_t y){Send(p,0,serial,surface,x,y);}
	void wl_surface_attach(wl_surface* p,wl_buffer* buffer,std::int32_t x,std::int32_t y){Send(p,1,buffer,x,y);}
	void wl_surface_damage(wl_surface* p,std::int32_t x,std::int32_t y,std::int32_t w,std::int32_t h){Send(p,2,x,y,w,h);}
	void wl_surface_commit(wl_surface* p){Send(p,6);}
	void wl_data_source_offer(wl_data_source* p,const char* mime){Send(p,0,mime);}
	void wl_data_device_set_selection(wl_data_device* p,wl_data_source* source,std::uint32_t serial){Send(p,1,source,serial);}

	void wl_registry_destroy(wl_registry* p){wl_proxy_destroy(WlProxy(p));}
	void wl_compositor_destroy(wl_compositor* p){wl_proxy_destroy(WlProxy(p));}
	void wl_shm_destroy(wl_shm* p){wl_proxy_destroy(WlProxy(p));}
	void wl_callback_destroy(wl_callback* p){wl_proxy_destroy(WlProxy(p));}
	void wl_data_device_manager_destroy(wl_data_device_manager* p){wl_proxy_destroy(WlProxy(p));}
	void wl_seat_release(wl_seat* p){Destroy(p,3);}
	void wl_pointer_release(wl_pointer* p){Destroy(p,1);}
	void wl_keyboard_release(wl_keyboard* p){Destroy(p,0);}
	void wl_surface_destroy(wl_surface* p){Destroy(p,0);}
	void wl_data_source_destroy(wl_data_source* p){Destroy(p,1);}
	void wl_data_offer_destroy(wl_data_offer* p){Destroy(p,2);}
	void wl_data_device_release(wl_data_device* p){Destroy(p,2);}

	xdg_surface* xdg_wm_base_get_xdg_surface(xdg_wm_base* p,wl_surface* surface)
	{
		return Create<xdg_surface>(p,2,&xdg_surface_interface,static_cast<void*>(nullptr),surface);
	}
	xdg_toplevel* xdg_surface_get_toplevel(xdg_surface* p){return Create<xdg_toplevel>(p,1,&xdg_toplevel_interface,static_cast<void*>(nullptr));}
	void xdg_wm_base_pong(xdg_wm_base* p,std::uint32_t serial){Send(p,3,serial);}
	void xdg_surface_ack_configure(xdg_surface* p,std::uint32_t serial){Send(p,4,serial);}
	void xdg_toplevel_set_title(xdg_toplevel* p,const char* title){Send(p,2,title);}
	void xdg_toplevel_set_app_id(xdg_toplevel* p,const char* appId){Send(p,3,appId);}
	void xdg_toplevel_set_min_size(xdg_toplevel* p,std::int32_t w,std::int32_t h){Send(p,8,w,h);}
	void xdg_toplevel_move(xdg_toplevel* p,wl_seat* seat,std::uint32_t serial){Send(p,5,seat,serial);}
	void xdg_toplevel_resize(xdg_toplevel* p,wl_seat* seat,std::uint32_t serial,std::uint32_t edges){Send(p,6,seat,serial,edges);}
	void xdg_toplevel_set_maximized(xdg_toplevel* p){Send(p,9);}
	void xdg_wm_base_destroy(xdg_wm_base* p){Destroy(p,0);}
	void xdg_surface_destroy(xdg_surface* p){Destroy(p,0);}
	void xdg_toplevel_destroy(xdg_toplevel* p){Destroy(p,0);}
	wp_viewport* wp_viewporter_get_viewport(wp_viewporter* p,wl_surface* surface)
	{
		return Create<wp_viewport>(p,1,&wp_viewport_interface,static_cast<void*>(nullptr),surface);
	}
	void wp_viewport_set_destination(wp_viewport* p,std::int32_t w,std::int32_t h){Send(p,2,w,h);}
	void wp_viewporter_destroy(wp_viewporter* p){Destroy(p,0);}
	void wp_viewport_destroy(wp_viewport* p){Destroy(p,0);}
	wp_fractional_scale_v1* wp_fractional_scale_manager_v1_get_fractional_scale(wp_fractional_scale_manager_v1* p,wl_surface* surface)
	{
		return Create<wp_fractional_scale_v1>(p,1,&wp_fractional_scale_v1_interface,static_cast<void*>(nullptr),surface);
	}
	void wp_fractional_scale_manager_v1_destroy(wp_fractional_scale_manager_v1* p){Destroy(p,0);}
	void wp_fractional_scale_v1_destroy(wp_fractional_scale_v1* p){Destroy(p,0);}
}
