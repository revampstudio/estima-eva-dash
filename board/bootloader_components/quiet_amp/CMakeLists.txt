# Runs at the very start of the second-stage bootloader: see quiet_amp.c
idf_component_register(SRCS "quiet_amp.c"
                       PRIV_INCLUDE_DIRS "../../main"
                       PRIV_REQUIRES hal soc esp_rom)
# The hooks are weak symbols in the bootloader; this makes the linker take ours.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u bootloader_hooks_include")
