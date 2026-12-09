# No IO, UI, platform services or preview dependencies.
add_library(rummage_source src/lexer.cpp)
add_library(rummage::source ALIAS rummage_source)
target_include_directories(rummage_source PUBLIC include)
target_link_libraries(rummage_source PRIVATE rummage::warnings)
