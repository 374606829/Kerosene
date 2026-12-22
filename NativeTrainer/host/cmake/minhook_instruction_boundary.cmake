# MinHook 1.3.4 decodes one extra instruction after the complete instructions
# covering its five-byte jump. Both short title health setters have a VEX
# instruction at that boundary. It stays in the title and needs no relocation.
set(trampoline_source "${minhook_SOURCE_DIR}/src/trampoline.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${trampoline_source}")
file(READ "${trampoline_source}" trampoline)
set(original_decode [=[        copySize = HDE_DISASM((LPVOID)pOldInst, &hs);
        if (hs.flags & F_ERROR)
            return FALSE;]=])
set(bounded_decode [=[        copySize = 0;
        hs.len = 0;
        if (oldPos < sizeof(JMP_REL))
        {
            copySize = HDE_DISASM((LPVOID)pOldInst, &hs);
            if (hs.flags & F_ERROR)
                return FALSE;
        }]=])
string(FIND "${trampoline}" "${original_decode}" decode_offset)
if(decode_offset EQUAL -1)
    message(FATAL_ERROR "MinHook trampoline decoder changed; review the instruction boundary fix")
endif()
string(REPLACE "${original_decode}" "${bounded_decode}" trampoline "${trampoline}")
set(bounded_source "${CMAKE_CURRENT_BINARY_DIR}/minhook-boundary/trampoline.c")
file(CONFIGURE OUTPUT "${bounded_source}" CONTENT "${trampoline}" @ONLY)
get_target_property(minhook_sources minhook SOURCES)
list(REMOVE_ITEM minhook_sources src/trampoline.c)
set_property(TARGET minhook PROPERTY SOURCES ${minhook_sources} "${bounded_source}")
