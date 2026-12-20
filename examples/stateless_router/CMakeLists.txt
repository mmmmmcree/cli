set(stateless_router_target ${lib_example_target_prefix}_stateless_router)
add_executable(${stateless_router_target} ${lib_example_exclude_from_all} stateless_router_main.cpp)
lcf_executable_target(${stateless_router_target})
