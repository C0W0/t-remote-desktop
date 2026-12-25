add_executable(receiver)

target_sources(receiver
    PRIVATE
        src/main.cpp
        src/FileTransferConnection.cpp
)

target_link_libraries(receiver
    PRIVATE
        network
)