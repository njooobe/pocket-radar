idf_component_register(SRCS "hold.c" PRIV_REQUIRES hal soc)

# The bootloader's hooks are weak symbols: without this the linker would leave
# the file out.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u bootloader_hooks_include")
