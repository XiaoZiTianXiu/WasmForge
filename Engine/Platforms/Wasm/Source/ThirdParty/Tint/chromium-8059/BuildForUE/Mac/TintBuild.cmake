# Included after Dawn's top-level project() through CMAKE_PROJECT_INCLUDE (BuildForMac.sh).
# Dawn sets CMAKE_RUNTIME_OUTPUT_DIRECTORY to its build tree after project(), so BuildCMakeLib's bin path does not reach the
# tint executable, which would be deleted with Intermediate; point the target at UE_TINT_BIN.
# The UE toolchain file sets CMAKE_C_FLAGS/CMAKE_CXX_FLAGS in the cache with FORCE, so CMAKE_<LANG>_FLAGS_INIT never reaches
# the compile line; the prefix map that keeps machine paths out of __FILE__ (Tint's ICE messages quote it) is added here.
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL set_target_properties tint_cmd_tint_cmd PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${UE_TINT_BIN})
add_compile_options(-ffile-prefix-map=${UE_PREFIX_MAP}/=)
# The toolchain compiles with -g, so ld64 writes a debug map (N_SO/N_OSO stabs) naming the build tree's objects and
# directories: absolute machine paths that strings(1) does not show, and that point at files deleted with Intermediate.
# -S leaves the debug map out; the code and the exported symbols are unchanged.
add_link_options(-Wl,-S)
# UE 5.9: PGO and ThinLTO for ue_tint (BuildForMac.sh library), as -D switches (BuildCMakeLib passes no CFLAGS/LDFLAGS from
# the environment), on every target, so the archives the partial link of libue_tint.a reads are bitcode and that link runs
# the LTO code generator (dawn-tint-0024). UE_TINT_PGO_PROFILE=<.profdata> builds with that profile and ThinLTO;
# -Wprofile-instr-out-of-date stays a warning (not an error where a library compiles with -Werror) and BuildForMac.sh counts
# it. UE_TINT_PGO_GENERATE=ON builds the instrumented tint that writes a training profile.
if(UE_TINT_PGO_GENERATE)
	add_compile_options(-fprofile-instr-generate)
	add_link_options(-fprofile-instr-generate)
elseif(UE_TINT_PGO_PROFILE)
	add_compile_options(-fprofile-instr-use=${UE_TINT_PGO_PROFILE} -Wno-profile-instr-unprofiled -Wno-error=profile-instr-out-of-date -flto=thin)
	add_link_options(-fprofile-instr-use=${UE_TINT_PGO_PROFILE} -flto=thin)
endif()
