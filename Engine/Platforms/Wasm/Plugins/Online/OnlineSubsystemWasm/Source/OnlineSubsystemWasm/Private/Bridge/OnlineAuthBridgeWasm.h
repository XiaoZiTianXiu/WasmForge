// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "HAL/Platform.h"

// Browser main-thread OAuth2/PKCE, IndexedDB refresh-token storage, and WebRTC signaling JS bridge.
// Linked via PublicAdditionalLibraries (library_wasm_auth.js) only when OnlineSubsystemWasm is enabled.
#if PLATFORM_WASM
extern "C"
{
	int wasm_auth_get_origin(char* OutOriginUtf8, int MaxBytes);
	int wasm_auth_read_host_config(char* OutJsonUtf8, int MaxBytes);
	int wasm_auth_start_pkce_flow(const char* AuthorizeUrlUtf8, const char* ClientIdUtf8, const char* RedirectUriUtf8, const char* ScopeUtf8, int OpenPopup);
	int wasm_auth_poll_flow(int RequestId, char* OutJsonUtf8, int MaxBytes);
	void wasm_auth_cancel_flow(int RequestId);

	int wasm_auth_open_web_url(const char* UrlUtf8);
	int wasm_auth_is_web_url_open();
	void wasm_auth_close_web_url();

	void wasm_auth_store_refresh_token(const char* UserIdUtf8, const char* RefreshTokenUtf8);
	int wasm_auth_load_refresh_token_start(const char* UserIdUtf8);
	int wasm_auth_load_refresh_token_poll(int RequestId, char* OutTokenUtf8, int MaxBytes);
	void wasm_auth_clear_refresh_token(const char* UserIdUtf8);

	void wasm_auth_signaling_set_active(int Active);
	void wasm_auth_signaling_deliver_to_js(const char* JsonPayloadUtf8);
	int wasm_auth_signaling_poll_from_js(char* OutJsonUtf8, int MaxBytes);
}
#else
inline int wasm_auth_get_origin(char*, int) { return 0; }
inline int wasm_auth_read_host_config(char*, int) { return 0; }
inline int wasm_auth_start_pkce_flow(const char*, const char*, const char*, const char*, int) { return 0; }
inline int wasm_auth_poll_flow(int, char*, int) { return -1; }
inline void wasm_auth_cancel_flow(int) {}

inline int wasm_auth_open_web_url(const char*) { return 0; }
inline int wasm_auth_is_web_url_open() { return 0; }
inline void wasm_auth_close_web_url() {}

inline void wasm_auth_store_refresh_token(const char*, const char*) {}
inline int wasm_auth_load_refresh_token_start(const char*) { return 0; }
inline int wasm_auth_load_refresh_token_poll(int, char*, int) { return -1; }
inline void wasm_auth_clear_refresh_token(const char*) {}

inline void wasm_auth_signaling_set_active(int) {}
inline void wasm_auth_signaling_deliver_to_js(const char*) {}
inline int wasm_auth_signaling_poll_from_js(char*, int) { return 0; }
#endif
