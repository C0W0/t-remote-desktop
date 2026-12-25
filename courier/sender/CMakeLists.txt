add_executable(sender)

target_sources(sender
    PRIVATE
        src/main.cpp
)

target_link_libraries(sender
    PRIVATE
        network
)