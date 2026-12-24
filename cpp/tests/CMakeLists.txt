add_executable(${PROJECT_NAME}_test_filesys filesys.cpp)
add_test(NAME ${PROJECT_NAME}_test_filesys COMMAND ${PROJECT_NAME}_test_filesys)
set_target_properties(${PROJECT_NAME}_test_filesys PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_link_libraries(${PROJECT_NAME}_test_filesys sprintboard_aux)

add_executable(
    ${PROJECT_NAME}_test_image_index_parallel
    image_index_parallel.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_image_index_parallel COMMAND ${PROJECT_NAME}_test_image_index_parallel)
set_target_properties(${PROJECT_NAME}_test_image_index_parallel PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(${PROJECT_NAME}_test_image_index_parallel PRIVATE ../src/server/src)
target_link_libraries(
    ${PROJECT_NAME}_test_image_index_parallel
    httplib::httplib OpenSSL::Crypto sprintboard_img TBB::tbb unofficial::sqlite3::sqlite3
)

add_executable(
    ${PROJECT_NAME}_test_image_index_date
    image_index_date.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_image_index_date COMMAND ${PROJECT_NAME}_test_image_index_date)
set_target_properties(${PROJECT_NAME}_test_image_index_date PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(${PROJECT_NAME}_test_image_index_date PRIVATE ../src/server/src)
target_link_libraries(
    ${PROJECT_NAME}_test_image_index_date
    httplib::httplib OpenSSL::Crypto sprintboard_img TBB::tbb unofficial::sqlite3::sqlite3
)

add_executable(
    ${PROJECT_NAME}_test_image_index_idle
    image_index_idle.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_image_index_idle COMMAND ${PROJECT_NAME}_test_image_index_idle)
set_target_properties(${PROJECT_NAME}_test_image_index_idle PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(${PROJECT_NAME}_test_image_index_idle PRIVATE ../src/server/src)
target_link_libraries(
    ${PROJECT_NAME}_test_image_index_idle
    httplib::httplib OpenSSL::Crypto sprintboard_img TBB::tbb unofficial::sqlite3::sqlite3
)

add_executable(${PROJECT_NAME}_test_log log.cpp)
add_test(NAME ${PROJECT_NAME}_test_log COMMAND ${PROJECT_NAME}_test_log)
set_target_properties(${PROJECT_NAME}_test_log PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_link_libraries(${PROJECT_NAME}_test_log sprintboard_aux)

add_executable(${PROJECT_NAME}_test_server_configs server_configs.cpp)
add_test(NAME ${PROJECT_NAME}_test_server_configs COMMAND ${PROJECT_NAME}_test_server_configs)
set_target_properties(${PROJECT_NAME}_test_server_configs PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_link_libraries(${PROJECT_NAME}_test_server_configs sprintboard_aux)

add_executable(
    ${PROJECT_NAME}_test_source_image
    source_image.cpp
    ../src/server/src/source_image.cpp
)
add_test(
    NAME ${PROJECT_NAME}_test_source_image
    COMMAND ${PROJECT_NAME}_test_source_image
)
set_target_properties(
    ${PROJECT_NAME}_test_source_image PROPERTIES FOLDER "${PROJECT_NAME}/test"
)
target_include_directories(
    ${PROJECT_NAME}_test_source_image PRIVATE ../src/server/src
)
target_link_libraries(${PROJECT_NAME}_test_source_image sprintboard_img)

add_executable(${PROJECT_NAME}_test_png png.cpp)
add_test(NAME ${PROJECT_NAME}_test_png COMMAND ${PROJECT_NAME}_test_png WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(${PROJECT_NAME}_test_png PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_link_libraries(${PROJECT_NAME}_test_png sprintboard_img)

add_executable(${PROJECT_NAME}_test_avif avif.cpp)
add_test(NAME ${PROJECT_NAME}_test_avif COMMAND ${PROJECT_NAME}_test_avif WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(${PROJECT_NAME}_test_avif PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_link_libraries(${PROJECT_NAME}_test_avif sprintboard_img)

add_executable(${PROJECT_NAME}_test_xmp xmp.cpp)
add_test(NAME ${PROJECT_NAME}_test_xmp COMMAND ${PROJECT_NAME}_test_xmp)
set_target_properties(${PROJECT_NAME}_test_xmp PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_link_libraries(${PROJECT_NAME}_test_xmp sprintboard_img)

add_executable(
    ${PROJECT_NAME}_test_img_list
    img_list.cpp
    ../src/server/src/response/img_list.cpp
)
add_test(NAME ${PROJECT_NAME}_test_img_list COMMAND ${PROJECT_NAME}_test_img_list)
set_target_properties(${PROJECT_NAME}_test_img_list PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(
    ${PROJECT_NAME}_test_img_list PRIVATE ../src/server/src
)
target_link_libraries(${PROJECT_NAME}_test_img_list sprintboard_img)

add_executable(
    ${PROJECT_NAME}_test_tagger_client
    tagger_client.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(
    NAME ${PROJECT_NAME}_test_tagger_client
    COMMAND ${PROJECT_NAME}_test_tagger_client
)
set_target_properties(
    ${PROJECT_NAME}_test_tagger_client PROPERTIES FOLDER "${PROJECT_NAME}/test"
)
target_include_directories(
    ${PROJECT_NAME}_test_tagger_client PRIVATE ../src/server/src
)
target_link_libraries(
    ${PROJECT_NAME}_test_tagger_client httplib::httplib sprintboard_aux
)

add_executable(
    ${PROJECT_NAME}_test_image_index
    image_index.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_image_index COMMAND ${PROJECT_NAME}_test_image_index)
set_target_properties(${PROJECT_NAME}_test_image_index PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(
    ${PROJECT_NAME}_test_image_index PRIVATE ../src/server/src
)
target_link_libraries(
    ${PROJECT_NAME}_test_image_index
    httplib::httplib
    OpenSSL::Crypto
    sprintboard_img
    TBB::tbb
    unofficial::sqlite3::sqlite3
)

add_executable(
    ${PROJECT_NAME}_test_root_cache
    root_cache.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_root_cache COMMAND ${PROJECT_NAME}_test_root_cache)
set_target_properties(${PROJECT_NAME}_test_root_cache PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(
    ${PROJECT_NAME}_test_root_cache PRIVATE ../src/server/src
)
target_link_libraries(
    ${PROJECT_NAME}_test_root_cache
    httplib::httplib
    OpenSSL::Crypto
    sprintboard_img
    TBB::tbb
    unofficial::sqlite3::sqlite3
)

add_executable(
    ${PROJECT_NAME}_test_tag_storage
    tag_storage.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_tag_storage COMMAND ${PROJECT_NAME}_test_tag_storage)
set_target_properties(${PROJECT_NAME}_test_tag_storage PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(
    ${PROJECT_NAME}_test_tag_storage PRIVATE ../src/server/src
)
target_link_libraries(
    ${PROJECT_NAME}_test_tag_storage
    httplib::httplib
    OpenSSL::Crypto
    sprintboard_img
    TBB::tbb
    unofficial::sqlite3::sqlite3
)

add_executable(
    ${PROJECT_NAME}_test_img_walker
    img_walker.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
    ../src/server/src/task/img_walker.cpp
    ../src/server/src/util/wake.cpp
)
add_test(
    NAME ${PROJECT_NAME}_test_img_walker
    COMMAND ${PROJECT_NAME}_test_img_walker
)
set_target_properties(
    ${PROJECT_NAME}_test_img_walker PROPERTIES FOLDER "${PROJECT_NAME}/test"
)
target_include_directories(
    ${PROJECT_NAME}_test_img_walker PRIVATE ../src/server/src
)
target_link_libraries(
    ${PROJECT_NAME}_test_img_walker
    httplib::httplib
    OpenSSL::Crypto
    sprintboard_img
    TBB::tbb
    unofficial::sqlite3::sqlite3
)
if (APPLE)
    target_link_libraries(
        ${PROJECT_NAME}_test_img_walker
        "-framework CoreFoundation"
        "-framework IOKit"
    )
endif()

add_executable(${PROJECT_NAME}_test_gallery_snapshot gallery_snapshot.cpp)
add_test(NAME ${PROJECT_NAME}_test_gallery_snapshot COMMAND ${PROJECT_NAME}_test_gallery_snapshot)
target_include_directories(${PROJECT_NAME}_test_gallery_snapshot PRIVATE ../src/server/src)
target_link_libraries(${PROJECT_NAME}_test_gallery_snapshot sprintboard_img)

add_executable(${PROJECT_NAME}_test_proxy_queue proxy_queue.cpp)
add_test(NAME ${PROJECT_NAME}_test_proxy_queue COMMAND ${PROJECT_NAME}_test_proxy_queue)
target_include_directories(${PROJECT_NAME}_test_proxy_queue PRIVATE ../src/server/src)
target_link_libraries(${PROJECT_NAME}_test_proxy_queue sprintboard_aux)

add_executable(${PROJECT_NAME}_test_tag_queue tag_queue.cpp)
add_test(NAME ${PROJECT_NAME}_test_tag_queue COMMAND ${PROJECT_NAME}_test_tag_queue)
target_include_directories(${PROJECT_NAME}_test_tag_queue PRIVATE ../src/server/src)
target_link_libraries(${PROJECT_NAME}_test_tag_queue sprintboard_aux)

add_executable(
    ${PROJECT_NAME}_test_image_index_startup
    image_index_startup.cpp
    ../src/server/src/index/image_index.cpp
    ../src/server/src/response/img_list.cpp
    ../src/server/src/tag_analysis.cpp
    ../src/server/src/tagger_client.cpp
)
add_test(NAME ${PROJECT_NAME}_test_image_index_startup COMMAND ${PROJECT_NAME}_test_image_index_startup)
set_target_properties(${PROJECT_NAME}_test_image_index_startup PROPERTIES FOLDER "${PROJECT_NAME}/test")
target_include_directories(
    ${PROJECT_NAME}_test_image_index_startup PRIVATE ../src/server/src
)
target_link_libraries(
    ${PROJECT_NAME}_test_image_index_startup
    httplib::httplib
    OpenSSL::Crypto
    sprintboard_img
    TBB::tbb
    unofficial::sqlite3::sqlite3
)

add_executable(
    ${PROJECT_NAME}_test_img_details
    img_details.cpp
    ../src/server/src/response/img_details.cpp
)
add_test(NAME ${PROJECT_NAME}_test_img_details COMMAND ${PROJECT_NAME}_test_img_details)
target_include_directories(${PROJECT_NAME}_test_img_details PRIVATE ../src/server/src)
target_link_libraries(${PROJECT_NAME}_test_img_details sprintboard_img Exiv2::exiv2lib)

add_executable(${PROJECT_NAME}_test_generation_info generation_info.cpp)
add_test(NAME ${PROJECT_NAME}_test_generation_info COMMAND ${PROJECT_NAME}_test_generation_info)
target_link_libraries(${PROJECT_NAME}_test_generation_info sprintboard_aux)
